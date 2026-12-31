#version 460
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_samplerless_texture_functions : require
#include "RayScene.glsl"

// Takes the rest of the noise out of the light in the air.

layout(location = 0) in vec2 uv;
// rgb is the light with the exposure, a is the depth of the surface behind it
layout(location = 0) out vec4 outLight;

layout(set = 2, binding = 4) uniform texture2D light;
layout(set = 2, binding = 5) uniform texture2D depths;
layout(set = 2, binding = 6) uniform texture2D exposure;

void main()
{
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	float depth = texelFetch(depths, pixel, 0).x;

	const float kernel[3] = float[](6.0, 4.0, 1.0);
	vec4 sum = vec4(0.0);
	for(int y = -2; y <= 2; ++y)
	{
		for(int x = -2; x <= 2; ++x)
		{
			ivec2 p = pixel + ivec2(x, y);
			if(any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, ivec2(indirectSize.xy)))) continue;
			float w = kernel[abs(x)] * kernel[abs(y)] * exp(-abs(texelFetch(depths, p, 0).x - depth) / (0.1 * depth));
			sum += vec4(texelFetch(light, p, 0).rgb, 1.0) * w;
		}
	}
	outLight = vec4(sum.rgb / sum.a * texelFetch(exposure, ivec2(0), 0).r, depth);
}
