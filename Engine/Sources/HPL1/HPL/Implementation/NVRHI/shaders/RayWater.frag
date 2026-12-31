#version 460
#extension GL_GOOGLE_include_directive : enable
#include "RayScene.glsl"
#include "RayLights.glsl"
#include "RayIndirect.glsl"
#include "RayToneMapping.glsl"

// Reflections on water. The normal renderer has drawn the water already, this is
// blended over it.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

/** The indirect light of the current picture */
float KnownLight(vec3 position, vec3 normal, out vec3 light)
{
	light = vec3(0.0);
	return effects.y == 0 ? 0.0 : FindLight(indirectLight, indirectSurface, camera, position, normal, light);
}

#include "RayBounce.glsl"

/** Slope of small waves that move in different directions */
vec2 Waves(vec2 p)
{
	const vec4 waves[5] = vec4[](	vec4(3.1, 1.7, 1.1, 0.012), vec4(-2.3, 4.9, 1.6, 0.010), vec4(7.7, -3.3, 2.3, 0.008),
									vec4(-9.1, -8.3, 3.1, 0.006), vec4(5.9, 14.3, 3.9, 0.004));
	vec2 slope = vec2(0.0);
	for(int k = 0; k < 5; ++k)
		slope += normalize(waves[k].xy) * cos(dot(p, waves[k].xy) + mirror.z * waves[k].z) * waves[k].w;
	return slope;
}

void main()
{
	vec3 ray = CameraRay(camera, (gl_FragCoord.xy - jitter.xy) / view.zw);
	Hit solid, water;
	float end = TraceVisible(camera.position.xyz, ray, view.x, view.y, solid) ? solid.dist : view.y;
	// The alpha channel of water is no hole.
	if(!TraceObject(gl_RayFlagsOpaqueEXT, MASK_WATER, camera.position.xyz, ray, view.x, end, water)) discard;
	// Every surface is drawn on its own, right after the normal renderer has drawn it.
	if(water.instance != counts.y) discard;

	Instance i = instances[water.instance];
	uvec3 tri = LoadTriangle(i, water.triangle);
	vec3 a = water.objectToWorld * vec4(LoadPosition(i, tri.x), 1.0);
	vec3 normal = normalize(cross(water.objectToWorld * vec4(LoadPosition(i, tri.y), 1.0) - a,
									water.objectToWorld * vec4(LoadPosition(i, tri.z), 1.0) - a));
	// Waterfalls and drops do not reflect anything.
	if(abs(normal.y) < 0.9) discard;

	vec3 position = camera.position.xyz + ray * water.dist;
	float above = ray.y < 0.0 ? 1.0 : -1.0;
	vec2 slope = Waves(position.xz);
	normal = normalize(vec3(-slope.x, 1.0, -slope.y)) * above;
	vec3 direction = reflect(normalize(ray), normal);
	// Flat views would go through the waves.
	if(direction.y * above < 0.01) direction.y = 0.01 * above;

	float dist;
	vec3 light = BouncedLight(position + vec3(0.0, 0.005 * above, 0.0), normalize(direction), true, dist);
	// The fog between the camera and the water
	if(fog.w != 0.0) light = mix(DisplayToLight(fog.rgb), light, FogPart(0.0, water.dist));
	vec3 color = look.x != 0.0 ? ToDisplay(light, texelFetch(otherLight, ivec2(0), 0).r) : min(light, vec3(1.0));
	// Real water only reflects 2 to 4 percent from above, in the dark that would be nothing.
	float part = mix(0.2, 0.9, pow(1.0 - clamp(dot(-normalize(ray), normal), 0.0, 1.0), 3.0));
	outColor = vec4(color, part);
}
