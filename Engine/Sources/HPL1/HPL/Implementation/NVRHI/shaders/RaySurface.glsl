// Everything about the surface that a ray has hit

struct Surface
{
	vec3 position;
	vec3 toEye;
	// Of the triangle, towards the eye
	vec3 faceNormal;
	vec3 smoothNormal;
	// With the normal map
	vec3 normal;
	vec3 diffuse;
	vec3 specularColor;
};

/** Barycentrics of the point where a ray hits the plane of a triangle */
vec2 PlaneBarycentrics(vec3 a, vec3 ab, vec3 ac, vec3 origin, vec3 direction)
{
	vec3 p = cross(direction, ac);
	float invDet = 1.0 / dot(ab, p);
	vec3 t = origin - a;
	return vec2(dot(t, p), dot(direction, cross(t, ab))) * invDet;
}

/** \param rayRight, rayUp The rays of the neighbour pixels */
Surface LoadSurface(Hit hit, Instance i, vec3 ray, vec3 rayRight, vec3 rayUp)
{
	Surface s;
	uvec3 tri = LoadTriangle(i, hit.triangle);
	vec3 weights = vec3(1.0 - hit.barycentrics.x - hit.barycentrics.y, hit.barycentrics);
	vec3 a = hit.objectToWorld * vec4(LoadPosition(i, tri.x), 1.0);
	vec3 ab = hit.objectToWorld * vec4(LoadPosition(i, tri.y), 1.0) - a;
	vec3 ac = hit.objectToWorld * vec4(LoadPosition(i, tri.z), 1.0) - a;
	s.position = a + ab * weights.y + ac * weights.z;
	s.toEye = normalize(-ray);
	s.faceNormal = normalize(cross(ab, ac));
	if(dot(s.faceNormal, s.toEye) < 0.0) s.faceNormal = -s.faceNormal;

	// The neighbour pixels on the same triangle, for the filter of the textures
	vec2 texCoord = LoadTexCoord(i, tri, hit.barycentrics);
	vec2 dx = LoadTexCoord(i, tri, PlaneBarycentrics(a, ab, ac, camera.position.xyz, rayRight)) - texCoord;
	vec2 dy = LoadTexCoord(i, tri, PlaneBarycentrics(a, ab, ac, camera.position.xyz, rayUp)) - texCoord;

	// A sharp mip bias on a metal normal map moves the reflected ray between
	// unrelated highlights as subpixel detail crosses the sampling grid.
	float detail = jitter.w != 0.0 ? jitter.w : 1.0;
	float glossDetail = (i.flags & INSTANCE_METAL) != 0 ? 1.0 : detail;

	s.diffuse = textureGrad(TEXTURE(i.diffuseMap), texCoord, dx * detail, dy * detail).rgb;

	vec3 objectNormal = LoadVec3(i.normals, tri.x) * weights.x + LoadVec3(i.normals, tri.y) * weights.y +
						LoadVec3(i.normals, tri.z) * weights.z;
	s.normal = normalize(objectNormal * mat3(hit.worldToObject));
	s.smoothNormal = s.normal;
	s.specularColor = vec3(1.0);
	if((i.flags & INSTANCE_NORMAL_MAP) != 0)
	{
		vec4 objectTangent = LoadVec4(i.tangents, tri.x) * weights.x + LoadVec4(i.tangents, tri.y) * weights.y +
							LoadVec4(i.tangents, tri.z) * weights.z;
		vec3 tangent = mat3(hit.objectToWorld) * objectTangent.xyz;
		vec3 binormal = mat3(hit.objectToWorld) * cross(objectNormal, objectTangent.xyz) * objectTangent.w;
		vec4 bump = textureGrad(TEXTURE(i.normalMap), texCoord, dx * glossDetail, dy * glossDetail);
		bump.xyz = bump.xyz * 2.0 - 1.0;
		// Without a map for it, the strength of the highlights is in the normal map.
		s.specularColor = vec3(bump.w);
		s.normal = normalize(tangent) * bump.x + normalize(binormal) * bump.y + s.normal * bump.z;
	}
	if((i.flags & INSTANCE_SPECULAR) == 0)			s.specularColor = vec3(0.0);
	else if((i.flags & INSTANCE_SPECULAR_MAP) != 0)	s.specularColor = textureGrad(TEXTURE(i.specularMap), texCoord, dx * glossDetail, dy * glossDetail).rgb;
	return s;
}

/** 0 for a mirror, 1 for no reflections at all */
float GetRoughness(Instance i)
{
	return float((i.flags >> INSTANCE_ROUGHNESS_SHIFT) & 0xFFu) / 255.0;
}

/** Part of the light that a surface reflects like a mirror. All values are linear. */
vec3 ReflectedPart(Surface s, Instance i)
{
	float gloss = dot(s.specularColor, vec3(1.0 / 3.0));
	bool metal = (i.flags & INSTANCE_METAL) != 0;
	// Metal colors what it reflects. Everything else only does it a little from above.
	vec3 color = pow(max(s.diffuse, vec3(0.0)), vec3(2.2));
	color /= max(max(color.r, max(color.g, color.b)), 0.01);
	float smoothness = 1.0 - GetRoughness(i);
	vec3 straight = metal ? color * gloss * 0.4 : vec3(0.25 * gloss * smoothness);
	float side = pow(1.0 - clamp(dot(s.normal, s.toEye), 0.0, 1.0), 5.0);
	return mix(straight, vec3(1.0), side * gloss * smoothness);
}
