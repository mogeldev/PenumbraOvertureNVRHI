#version 460
#extension GL_GOOGLE_include_directive : enable
#include "RayScene.glsl"
#include "RayLights.glsl"
#include "RayIndirect.glsl"

// The solid objects with ambient light, all lights and shadows. Pixels without
// a lit object keep what the normal renderer has drawn.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

vec3 PixelRay(vec2 pixel)
{
	return CameraRay(camera, (pixel - jitter.xy) / view.zw);
}

/** Barycentrics of the point where a ray hits the plane of a triangle */
vec2 PlaneBarycentrics(vec3 a, vec3 ab, vec3 ac, vec3 origin, vec3 direction)
{
	vec3 p = cross(direction, ac);
	float invDet = 1.0 / dot(ab, p);
	vec3 t = origin - a;
	return vec2(dot(t, p), dot(direction, cross(t, ab))) * invDet;
}

void main()
{
	vec3 ray = PixelRay(gl_FragCoord.xy);
	Hit hit;
	if(!TraceVisible(camera.position.xyz, ray, view.x, view.y, hit)) discard;
	Instance i = instances[hit.instance];
	if((i.flags & INSTANCE_LIT) == 0) discard;

	////////////////////////////////
	// Surface
	uvec3 tri = LoadTriangle(i, hit.triangle);
	vec3 weights = vec3(1.0 - hit.barycentrics.x - hit.barycentrics.y, hit.barycentrics);
	vec3 a = hit.objectToWorld * vec4(LoadPosition(i, tri.x), 1.0);
	vec3 ab = hit.objectToWorld * vec4(LoadPosition(i, tri.y), 1.0) - a;
	vec3 ac = hit.objectToWorld * vec4(LoadPosition(i, tri.z), 1.0) - a;
	vec3 position = a + ab * weights.y + ac * weights.z;
	vec3 toEye = normalize(-ray);
	vec3 faceNormal = normalize(cross(ab, ac));
	if(dot(faceNormal, toEye) < 0.0) faceNormal = -faceNormal;

	// The neighbour pixels on the same triangle, for the filter of the textures
	vec2 texCoord = LoadTexCoord(i, tri, hit.barycentrics);
	vec2 dx = LoadTexCoord(i, tri, PlaneBarycentrics(a, ab, ac, camera.position.xyz, PixelRay(gl_FragCoord.xy + vec2(1,0)))) - texCoord;
	vec2 dy = LoadTexCoord(i, tri, PlaneBarycentrics(a, ab, ac, camera.position.xyz, PixelRay(gl_FragCoord.xy + vec2(0,1)))) - texCoord;

	// The pictures that are put together have more details than one of them.
	if(jitter.w != 0.0) { dx *= 0.7; dy *= 0.7; }

	vec3 diffuse = textureGrad(TEXTURE(i.diffuseMap), texCoord, dx, dy).rgb;

	vec3 objectNormal = LoadVec3(i.normals, tri.x) * weights.x + LoadVec3(i.normals, tri.y) * weights.y +
						LoadVec3(i.normals, tri.z) * weights.z;
	vec3 normal = normalize(objectNormal * mat3(hit.worldToObject));
	vec3 smoothNormal = normal;
	vec3 specularColor = vec3(1.0);
	if((i.flags & INSTANCE_NORMAL_MAP) != 0)
	{
		vec4 objectTangent = LoadVec4(i.tangents, tri.x) * weights.x + LoadVec4(i.tangents, tri.y) * weights.y +
							LoadVec4(i.tangents, tri.z) * weights.z;
		vec3 tangent = mat3(hit.objectToWorld) * objectTangent.xyz;
		vec3 binormal = mat3(hit.objectToWorld) * cross(objectNormal, objectTangent.xyz) * objectTangent.w;
		vec4 bump = textureGrad(TEXTURE(i.normalMap), texCoord, dx, dy);
		bump.xyz = bump.xyz * 2.0 - 1.0;
		// Without a map for it, the strength of the highlights is in the normal map.
		specularColor = vec3(bump.w);
		normal = normalize(tangent) * bump.x + normalize(binormal) * bump.y + normal * bump.z;
	}
	if((i.flags & INSTANCE_SPECULAR) == 0)			specularColor = vec3(0.0);
	else if((i.flags & INSTANCE_SPECULAR_MAP) != 0)	specularColor = textureGrad(TEXTURE(i.specularMap), texCoord, dx, dy).rgb;

	////////////////////////////////
	// Light
	const bool modern = look.x != 0.0;
	// The modern light has the ambient light in the indirect light.
	vec3 color = modern ? vec3(0.0) : diffuse * i.ambient.rgb;
	if(modern) diffuse = ToLinear(diffuse);
	if(effects.y != 0) color += diffuse * ReadIndirectLight((gl_FragCoord.xy - jitter.xy) / view.zw, position, smoothNormal);

	vec3 shadowStart = position + faceNormal * 0.002;
	// Interleaved gradient noise, the same in every picture so that nothing flickers
	float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
	// With anti aliasing every picture has a different pattern, together they are smooth.
	if(jitter.w != 0.0) noise = fract(noise + float(effects.z % 64u) * 0.618034);
	for(uint l = 0; l < counts.x; ++l)
	{
		Light light = lights[l];
		if(!ReachesObject(light, i)) continue;
		LightSample s;
		if(!SampleLight(light, position, s)) continue;

		vec3 toLight = normalize(s.toLight);
		float highlight = pow(clamp(dot(normalize(toLight + toEye), normal), 0.0, 1.0), 16.0);
		vec3 result;
		if(modern) result = (diffuse * ToLinear(s.diffuse) + ToLinear(specularColor * s.specular) * (highlight * 0.5)) *
							(max(dot(toLight, normal), 0.0) * LAMP_STRENGTH);
		else result = diffuse * s.diffuse * dot(toLight, normal) + specularColor * s.specular * highlight;
		if(all(lessThanEqual(result, vec3(0.0)))) continue;
		float visibility = LightVisibility(light, shadowStart, noise);
		if(visibility == 0.0) continue;

		// The normal renderer adds the lights in the picture, which has values from 0 to 1.
		color += (modern ? result : clamp(result, 0.0, 1.0)) * visibility;
	}
	outColor = vec4(color, 1.0);
}
