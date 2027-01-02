#version 460
#extension GL_GOOGLE_include_directive : enable
#include "RayScene.glsl"
#include "RayLights.glsl"
#include "RayIndirect.glsl"
#include "RayToneMapping.glsl"

// Water, right after the normal renderer has drawn it. The better water takes its place: what is
// behind the surface, bent by the waves and darker with the depth. Without it this only blends
// the reflections over the water of the normal renderer.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

/** The indirect light of the current picture */
float KnownLight(vec3 position, vec3 normal, out vec3 light)
{
	light = vec3(0.0);
	return effects.y == 0 ? 0.0 : FindLight(indirectLight, indirectSurface, camera, position, normal, light);
}

#include "RayBounce.glsl"
#include "RayWater.glsl"

/**
 * The lamps in the reflection. They are only points, so no ray ever finds them.
 * \param part How much of the surface shows them, 0 to 1
 */
vec3 LampReflection(Instance i, vec3 position, vec3 direction, out float part)
{
	// Waves too small for the normal make the lamps wider, in radians.
	const float BLUR = 0.02;
	// A lamp is brighter than the surfaces that it shines on.
	const float STRENGTH = 4.0;
	vec3 light = vec3(0.0);
	part = 0.0;
	uint count = lightLists[i.lightList];
	for(uint n = 0; n < count; ++n)
	{
		Light l = lights[lightLists[i.lightList + 1 + n]];
		// The others only brighten a room, there is no lamp.
		if((l.flags & LIGHT_SHADOWS) == 0) continue;
		vec3 way = l.position - position;
		float dist = length(way), width = l.size / dist + BLUR;
		float glint = exp(-2.0 * (1.0 - dot(direction, way) / dist) / (width * width));
		LightSample s;
		if(glint < 0.01 || !SampleLight(l, position, s) || TraceHoleShadow(position, l.position)) continue;
		vec3 c = look.x != 0.0 ? ToLinear(s.diffuse) * (LAMP_STRENGTH * STRENGTH) : s.diffuse;
		light += c * glint;
		// Weak lamps must not darken the water.
		part = max(part, glint * min(max(c.r, max(c.g, c.b)), 1.0));
	}
	return light;
}

/** What the surface reflects. rgb are display values, a is how much of it there is. */
vec4 Reflection(Instance i, vec3 position, vec3 ray, float above, bool onlyMirror, float exposure, float clear)
{
	vec3 normal = WaterNormal(position, 1.0) * above;
	vec3 direction = reflect(ray, normal);
	// Flat views would go through the waves.
	if(direction.y * above < 0.01) direction.y = 0.01 * above;
	direction = normalize(direction);

	float dist, lamps;
	vec3 start = position + vec3(0.0, 0.005 * above, 0.0);
	vec3 light = BouncedLight(start, direction, true, dist);
	light += LampReflection(i, start, direction, lamps);
	vec3 color = look.x != 0.0 ? ToDisplay(light, exposure) : min(light, vec3(1.0));
	// The fog between the camera and the water
	color = mix(ExposedColor(fog.rgb, exposure), color, clear);
	// Real water only reflects 2 to 4 percent from above, in the dark that would be nothing.
	float part = mix(0.2, 0.9, pow(1.0 - clamp(dot(-ray, normal), 0.0, 1.0), 3.0));
	return vec4(color, onlyMirror ? 1.0 : mix(part, 1.0, lamps * 0.8));
}

void main()
{
	vec3 ray = CameraRay(camera, (gl_FragCoord.xy - jitter.xy) / view.zw), position;
	float dist;
	Instance i;
	if(!FindWater(ray, dist, i, position)) { discard; return; }
	ray = normalize(ray);

	const bool better = particles.y != 0u, reflections = mirror.x != 0.0;
	float exposure = look.x != 0.0 ? texelFetch(otherLight, ivec2(0), 0).r : NEUTRAL_EXPOSURE;
	float clear = fog.w != 0.0 ? FogPart(0.0, dist) : 1.0;
	float above = ray.y < 0.0 ? 1.0 : -1.0;
	// Seen from below, flat views only show a mirror.
	vec3 bent = better ? refract(ray, WaterNormal(position, BEND) * above, above > 0.0 ? 1.0 / 1.33 : 1.33) : ray;
	bool onlyMirror = bent == vec3(0.0);

	outColor = vec4(0.0);
	if(better && !(onlyMirror && reflections))
	{
		vec3 light = LightBehind(i, position, bent, above, exposure, clear);
		if(any(isnan(light)) || any(isinf(light))) light = vec3(0.0);
		outColor = vec4(mix(ExposedColor(fog.rgb, exposure), ToDisplay(light, exposure), clear), 1.0);
	}
	if(reflections)
	{
		vec4 reflection = Reflection(i, position, ray, above, onlyMirror, exposure, clear);
		outColor = better ? vec4(mix(outColor.rgb, reflection.rgb, reflection.a), 1.0) : reflection;
	}
}
