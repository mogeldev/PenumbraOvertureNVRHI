#version 460
#extension GL_GOOGLE_include_directive : enable
#include "RayScene.glsl"
#include "RayLights.glsl"

// The solid objects with ambient light, all lights and shadows. Pixels without
// a lit object keep what the normal renderer has drawn.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

vec3 CameraRay(vec2 pixel)
{
	// Row 0 is at the bottom.
	vec2 p = (pixel / view.zw * 2.0 - 1.0 + projection.zw) / projection.xy;
	// One unit along the ray is one unit of depth.
	return cameraRight.xyz * p.x + cameraUp.xyz * p.y - cameraBack.xyz;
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
	vec3 ray = CameraRay(gl_FragCoord.xy);
	Hit hit;
	if(!TraceVisible(cameraPosition.xyz, ray, view.x, view.y, hit)) discard;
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
	vec2 dx = LoadTexCoord(i, tri, PlaneBarycentrics(a, ab, ac, cameraPosition.xyz, CameraRay(gl_FragCoord.xy + vec2(1,0)))) - texCoord;
	vec2 dy = LoadTexCoord(i, tri, PlaneBarycentrics(a, ab, ac, cameraPosition.xyz, CameraRay(gl_FragCoord.xy + vec2(0,1)))) - texCoord;

	vec3 diffuse = textureGrad(TEXTURE(i.diffuseMap), texCoord, dx, dy).rgb;

	vec3 objectNormal = LoadVec3(i.normals, tri.x) * weights.x + LoadVec3(i.normals, tri.y) * weights.y +
						LoadVec3(i.normals, tri.z) * weights.z;
	vec3 normal = normalize(objectNormal * mat3(hit.worldToObject));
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
	vec3 color = diffuse * i.ambient.rgb;
	vec3 shadowStart = position + faceNormal * 0.002;
	for(uint l = 0; l < counts.x; ++l)
	{
		Light light = lights[l];
		if(!ReachesObject(light, i)) continue;
		LightSample s;
		if(!SampleLight(light, position, s)) continue;

		vec3 toLight = normalize(s.toLight);
		float highlight = pow(clamp(dot(normalize(toLight + toEye), normal), 0.0, 1.0), 16.0);
		vec3 result = diffuse * s.diffuse * dot(toLight, normal) + specularColor * s.specular * highlight;
		if(all(lessThanEqual(result, vec3(0.0)))) continue;
		if((light.flags & LIGHT_SHADOWS) != 0 && TraceShadow(shadowStart, light.position)) continue;

		// The normal renderer adds the lights in the picture, which has values from 0 to 1.
		color += clamp(result, 0.0, 1.0);
	}
	outColor = vec4(color, 1.0);
}
