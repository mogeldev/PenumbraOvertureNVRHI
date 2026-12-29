#version 460
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_samplerless_texture_functions : require
#include "RayScene.glsl"

// Finds the exposure for the modern light, a picture with one pixel. It follows
// the brightness of the picture slowly and only in part, so dark rooms stay dark.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outExposure;

layout(set = 2, binding = 4) uniform texture2D hdrLight;
layout(set = 2, binding = 5) uniform texture2D lastExposure;

void main()
{
	const ivec2 steps = ivec2(48, 27);
	vec2 size = vec2(textureSize(hdrLight, 0));
	float sum = 0.0, weights = 0.0;
	for(int y = 0; y < steps.y; ++y)
	{
		for(int x = 0; x < steps.x; ++x)
		{
			vec2 p = (vec2(x, y) + 0.5) / vec2(steps);
			vec4 light = texelFetch(hdrLight, ivec2(p * size), 0);
			if(light.a == 0.0) continue;
			// The middle of the picture counts more.
			float w = 1.0 - 0.7 * smoothstep(0.1, 0.6, distance(p, vec2(0.5)));
			sum += log2(max(dot(light.rgb, vec3(0.2126, 0.7152, 0.0722)), 0.0001)) * w;
			weights += w;
		}
	}
	float last = texelFetch(lastExposure, ivec2(0), 0).r;
	float exposure = last;
	if(weights > 0.0) exposure = clamp(0.27 * pow(0.3 / exp2(sum / weights), 0.35), 0.4, 3.0);
	else if(look.y >= 1.0) exposure = 1.0;
	outExposure = vec4(look.y >= 1.0 ? exposure : mix(last, exposure, look.y));
}
