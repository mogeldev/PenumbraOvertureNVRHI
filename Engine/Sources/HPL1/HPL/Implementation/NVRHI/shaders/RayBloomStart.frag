#version 460
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_samplerless_texture_functions : require
#include "RayToneMapping.glsl"
#include "RayBloom.glsl"

// Takes the light of everything bright out of the finished world. That has display
// values, but they still say how bright the light was, up to WHITE.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outLight;

layout(set = 2, binding = 4) uniform texture2D picture;

// Only light above this spreads, or there would be haze in dark rooms.
const float BRIGHT = 1.0;

void main()
{
	ivec2 base = ivec2(gl_FragCoord.xy) * 2 - 1, last = textureSize(picture, 0) - 1;
	vec3 sum = vec3(0.0);
	for(int y = 0; y < 4; ++y)
	{
		for(int x = 0; x < 4; ++x)
		{
			vec3 light = FromDisplay(texelFetch(picture, clamp(base + ivec2(x, y), ivec2(0), last), 0).rgb);
			float brightest = max(max(light.r, light.g), light.b);
			sum += light * (max(brightest - BRIGHT, 0.0) / max(brightest, 0.001) * BLOOM_KERNEL[x] * BLOOM_KERNEL[y]);
		}
	}
	outLight = vec4(sum, 1.0);
}
