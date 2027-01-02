#version 460
#extension GL_GOOGLE_include_directive : enable
#include "RayScene.glsl"
#include "RayLights.glsl"
#include "RayIndirect.glsl"

// The light that smoke, dust and other particles get. Every pixel is one corner of a
// particle. The normal renderer and the reflections color the particles with it.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outLight;

// Surfaces that face a lamp get all of its light. Smoke sends it in all directions.
const float LAMP_PART = 0.5;
// Thick smoke without any light would be a black wall in front of the player.
const float MIN_LIGHT = 0.012;
// In meters, like in RayIndirectTrace.frag
const float AMBIENT_DISTANCE = 4.0;

/** The indirect light of the current picture */
float KnownLight(vec3 position, vec3 normal, out vec3 light)
{
	light = vec3(0.0);
	return effects.y == 0 ? 0.0 : FindLight(indirectLight, indirectSurface, camera, position, normal, light);
}

#include "RayBounce.glsl"

vec3 Corner(Instance i, uint vertex)
{
	vec4 p = vec4(LoadPosition(i, vertex), 1.0);
	return vec3(dot(i.lastTransform[0], p), dot(i.lastTransform[1], p), dot(i.lastTransform[2], p));
}

void main()
{
	outLight = vec4(0.0);
	uvec2 pixel = uvec2(gl_FragCoord.xy);
	// The GPU draws blocks of 2x2 pixels, so this also runs for the row after an odd last one.
	// There is no entry for it, and what is there instead would lead to undefined addresses.
	if(pixel.y >= particles.z) return;
	// Instance, its first row and the number of its vertices
	uint entry = particles.x + pixel.y * 3u;
	uint vertex = (pixel.y - lightLists[entry + 1u]) * uint(textureSize(particleLight, 0).x) + pixel.x;
	if(vertex >= lightLists[entry + 2u]) return;
	Instance i = instances[lightLists[entry]];

	uint first = vertex & ~3u;
	vec3 center = (Corner(i, first) + Corner(i, first + 2u)) * 0.5;
	vec3 corner = Corner(i, vertex);
	// Smoke flies through walls. No lamp shines on a center in there, but a part of the particle can
	// still be seen. That part gets the light in front of the wall.
	vec3 way = center - camera.position.xyz;
	Hit wall;
	if(TraceVisible(camera.position.xyz, way, 0.0, 1.0, wall))
	{
		vec3 back = way * (wall.dist - 1.0) - normalize(way) * 0.05;
		// Further away it is only something between the camera and the particle.
		if(length(back) < distance(corner, center))
		{
			center += back;
			corner += back;
		}
	}
	// The corners are transparent, and the ones of big particles are often in a wall.
	vec3 position = mix(center, corner, 0.5);
	if(TraceShadow(center, position)) position = center;

	vec3 light = vec3(0.0);
	uint count = lightLists[i.lightList];
	for(uint n = 0; n < count; ++n)
	{
		Light l = lights[lightLists[i.lightList + 1 + n]];
		LightSample s;
		if(!SampleLight(l, position, s)) continue;
		vec3 c = ToLinear(s.diffuse) * (LAMP_STRENGTH * LAMP_PART);
		// Always the same noise, or the particles would flicker.
		if(any(greaterThan(c, vec3(0.0001)))) light += c * LightVisibility(l, position, 0.5, 16, 4);
	}

	// The same few directions for all particles, for the same reason
	const vec3 directions[6] = vec3[](	vec3(0.89,0.36,0.27), vec3(-0.89,-0.27,0.36), vec3(0.27,0.89,-0.36),
										vec3(-0.36,-0.89,-0.27), vec3(-0.27,0.36,0.89), vec3(0.36,-0.27,-0.89));
	vec3 around = vec3(0.0);
	for(int n = 0; n < 6; ++n)
	{
		float dist;
		around += BouncedLight(position, normalize(directions[n]), false, dist);
		around += ToLinear(i.ambient.rgb) * smoothstep(0.0, AMBIENT_DISTANCE, dist);
	}
	light += around / 6.0;
	if(any(isnan(light)) || any(isinf(light))) light = vec3(0.0);
	outLight = vec4(light + MIN_LIGHT, 1.0);
}
