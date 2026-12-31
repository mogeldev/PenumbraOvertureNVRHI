#version 460
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_samplerless_texture_functions : require
#include "RayBloom.glsl"

// Makes the light of the bloom half as big.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outLight;

layout(set = 2, binding = 4) uniform texture2D bigger;

void main()
{
	ivec2 base = ivec2(gl_FragCoord.xy) * 2 - 1, last = textureSize(bigger, 0) - 1;
	vec3 sum = vec3(0.0);
	for(int y = 0; y < 4; ++y)
		for(int x = 0; x < 4; ++x)
			sum += texelFetch(bigger, clamp(base + ivec2(x, y), ivec2(0), last), 0).rgb * (BLOOM_KERNEL[x] * BLOOM_KERNEL[y]);
	outLight = vec4(sum, 1.0);
}
