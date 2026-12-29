#version 460
#extension GL_EXT_samplerless_texture_functions : require

// Brings the smooth picture back and makes up for the small blur of the mixing.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 5) uniform texture2D smoothPicture;

void main()
{
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	ivec2 end = textureSize(smoothPicture, 0) - 1;
	vec3 c = texelFetch(smoothPicture, pixel, 0).rgb;
	vec3 low = c, high = c, sum = vec3(0.0);
	const ivec2 around[4] = ivec2[](ivec2(1,0), ivec2(-1,0), ivec2(0,1), ivec2(0,-1));
	for(int i = 0; i < 4; ++i)
	{
		vec3 n = texelFetch(smoothPicture, clamp(pixel + around[i], ivec2(0), end), 0).rgb;
		low = min(low, n);
		high = max(high, n);
		sum += n;
	}
	outColor = vec4(clamp(c + (c - sum * 0.25) * 0.3, low, high), 1.0);
}
