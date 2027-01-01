#version 460
#extension GL_GOOGLE_include_directive : enable
#include "RayScene.glsl"
#include "RayLights.glsl"
#include "RayIndirect.glsl"
#include "RayToneMapping.glsl"
#include "RayWater.glsl"

// The better water: what is behind the surface, bent by the waves and darker with the
// depth. It takes the place of the water of the normal renderer, and RayWater.frag
// blends the reflections over it.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

/** The indirect light of the current picture */
float KnownLight(vec3 position, vec3 normal, out vec3 light)
{
	light = vec3(0.0);
	return effects.y == 0 ? 0.0 : FindLight(indirectLight, indirectSurface, camera, position, normal, light);
}

/** What one meter of water does */
struct Water
{
	// How fast light gets lost
	vec3 loss;
	// The color that it sends back
	vec3 color;
	// Lines on the surface
	vec3 pattern;
	// Meters of water that are added everywhere, or flat puddles would have no color
	float film;
};

Water GetWater(Instance i, vec3 position)
{
	// The smallest picture is the average.
	float last = float(textureQueryLevels(TEXTURE(i.diffuseMap)) - 1);
	vec4 average = textureLod(TEXTURE(i.diffuseMap), vec2(0.5), last);
	vec3 c = ToLinear(average.rgb);
	uint blend = (i.flags >> INSTANCE_BLEND_SHIFT) & 7u;

	// Clear water
	Water w;
	w.loss = vec3(0.45, 0.16, 0.11);
	w.color = vec3(0.02, 0.07, 0.09);
	w.pattern = vec3(0.0);
	w.film = 0.0;
	if(blend == BLEND_MUL || blend == BLEND_MUL_X2)
	{
		// Acid and dirty puddles
		w.loss = -log(clamp(c, 0.01, 0.95));
		w.color = c * 0.25;
		w.film = 0.7;
	}
	else if(blend == BLEND_ALPHA)
	{
		// Dark water
		w.loss = vec3(-log(max(1.0 - average.a, 0.05)) * 1.1);
		w.color = c * 0.4 + 0.004;
	}
	// As often as in the ice cave
	else w.pattern = textureLod(TEXTURE(i.diffuseMap), position.xz * 0.375, 0.0).rgb * 0.15;
	return w;
}

/** The light of the lamps at a point in the water */
vec3 LampLight(Instance i, vec3 position)
{
	vec3 light = vec3(0.0);
	uint count = lightLists[i.lightList];
	for(uint n = 0; n < count; ++n)
	{
		Light l = lights[lightLists[i.lightList + 1 + n]];
		LightSample s;
		if(!SampleLight(l, position, s)) continue;
		vec3 c = ToLinear(s.diffuse) * LAMP_STRENGTH;
		if(all(lessThan(c, vec3(0.0001)))) continue;
		if((l.flags & LIGHT_SHADOWS) != 0 && TraceShadow(position, l.position)) continue;
		light += c;
	}
	return light;
}

/** The picture without the water at any place. \param pixel With the jitter */
vec3 Background(vec2 pixel)
{
	vec2 p = pixel - 0.5;
	ivec2 base = ivec2(floor(p)), last = ivec2(view.zw) - 1;
	vec2 f = p - vec2(base);
	vec3 c[4];
	for(int k = 0; k < 4; ++k) c[k] = texelFetch(otherSurface, clamp(base + ivec2(k & 1, k >> 1), ivec2(0), last), 0).rgb;
	return mix(mix(c[0], c[1], f.x), mix(c[2], c[3], f.x), f.y);
}

/** The light in the picture without the water. \param clear Part of it that the fog in front of the water lets through */
vec3 BackgroundLight(vec2 pixel, float exposure, float clear)
{
	vec3 c = Background(pixel);
	if(fog.w != 0.0) c = max(c - fog.rgb * (1.0 - clear), 0.0) / max(clear, 0.05);
	return FromDisplay(c) / max(exposure, 0.0001);
}

/** The light from behind the surface. \param end The place where it comes from */
vec3 BentLight(vec3 position, vec3 direction, float exposure, float clear, out vec3 end)
{
	Hit hit;
	float dist = TraceVisible(position, direction, 0.0, view.y, hit) ? hit.dist : view.y;
	end = position + direction * dist;

	float known = 0.0;
	vec2 pixel = gl_FragCoord.xy;
	vec3 way = end - camera.position.xyz;
	float depth = -dot(way, camera.back.xyz);
	if(dist < view.y && depth > view.x)
	{
		vec2 p = vec2(dot(way, camera.right.xyz), dot(way, camera.up.xyz)) / depth;
		p = (p * camera.projection.xy - camera.projection.zw) * 0.5 + 0.5;
		vec2 border = min(p, 1.0 - p);
		known = smoothstep(0.0, 0.04, min(border.x, border.y));
		Hit other;
		if(known > 0.0 && TraceVisible(camera.position.xyz, way, 0.0, 0.995, other)) known = 0.0;
		pixel = p * view.zw + jitter.xy;
	}
	// Places that the camera does not see are replaced with what is straight behind the water.
	vec3 light = known < 1.0 ? BackgroundLight(gl_FragCoord.xy, exposure, clear) : vec3(0.0);
	return known > 0.0 ? mix(light, BackgroundLight(pixel, exposure, clear), known) : light;
}

void main()
{
	vec3 ray = CameraRay(camera, (gl_FragCoord.xy - jitter.xy) / view.zw), position;
	Hit water;
	Instance i;
	uvec3 tri;
	if(!FindWater(ray, water, i, tri, position)) discard;
	ray = normalize(ray);

	float exposure = texelFetch(otherLight, ivec2(0), 0).r;
	float clear = fog.w != 0.0 ? FogPart(0.0, water.dist) : 1.0;
	// Behind the surface is water if the camera is above it, and air if it is below.
	float above = ray.y < 0.0 ? 1.0 : -1.0;
	vec3 light = vec3(0.0), bent = refract(ray, WaterNormal(position, BEND) * above, above > 0.0 ? 1.0 / 1.33 : 1.33);
	// Seen from below, flat views only show a mirror.
	if(bent != vec3(0.0))
	{
		vec3 start = position - vec3(0.0, 0.005 * above, 0.0), end;
		light = BentLight(start, bent, exposure, clear, end);
		if(above > 0.0)
		{
			Water w = GetWater(i, position);
			float dist = distance(start, end);
			// The light of the lamps has to get down there too.
			light *= exp(-w.loss * (dist + max(start.y - end.y, 0.0) + w.film));

			vec3 around;
			if(KnownLight(end, vec3(0.0, 1.0, 0.0), around) <= 0.0) around = ToLinear(i.ambient.rgb) * 0.5;
			vec3 lamps = LampLight(i, start + bent * min(dist * 0.5, 0.3)) * 0.5 + around;
			light += lamps * (w.color * (1.0 - exp(-w.loss * (dist * 2.0 + w.film))) + w.pattern);
		}
	}
	if(any(isnan(light)) || any(isinf(light))) light = vec3(0.0);
	outColor = vec4(mix(fog.rgb, ToDisplay(light, exposure), clear), 1.0);
}
