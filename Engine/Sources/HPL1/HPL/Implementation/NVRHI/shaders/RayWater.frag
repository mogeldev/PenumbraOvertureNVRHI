#version 460
#extension GL_GOOGLE_include_directive : enable
#include "RayScene.glsl"
#include "RayLights.glsl"
#include "RayIndirect.glsl"
#include "RayToneMapping.glsl"
#include "RayWater.glsl"

// Reflections on water. The normal renderer has drawn the water already, this is
// blended over it. With the better water RayWaterBelow.frag comes before this.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

/** The indirect light of the current picture */
float KnownLight(vec3 position, vec3 normal, out vec3 light)
{
	light = vec3(0.0);
	return effects.y == 0 ? 0.0 : FindLight(indirectLight, indirectSurface, camera, position, normal, light);
}

#include "RayBounce.glsl"

void main()
{
	vec3 ray = CameraRay(camera, (gl_FragCoord.xy - jitter.xy) / view.zw), position;
	Hit water;
	Instance i;
	uvec3 tri;
	if(!FindWater(ray, water, i, tri, position)) discard;

	float above = ray.y < 0.0 ? 1.0 : -1.0;
	vec3 normal = WaterNormal(position, 1.0) * above;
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
	// Seen from below, flat views only show a mirror.
	if(particles.y != 0u && above < 0.0 && refract(normalize(ray), WaterNormal(position, BEND) * above, 1.33) == vec3(0.0)) part = 1.0;
	outColor = vec4(color, part);
}
