#version 460
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_samplerless_texture_functions : require
#include "RayToneMapping.glsl"
#include "RayBloom.glsl"

// Adds the bloom to the finished world, as light and not as display values.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 4) uniform texture2D picture;
layout(set = 2, binding = 5) uniform texture2D bloom;

const float STRENGTH = 1.2;

void main()
{
	vec3 light = ReadSmaller(bloom, gl_FragCoord.xy) * STRENGTH;
	if(all(lessThan(light, vec3(0.00001)))) discard;

	vec3 color = ToDisplay(FromDisplay(texelFetch(picture, ivec2(gl_FragCoord.xy), 0).rgb) + light, 1.0);
	// Same noise as in RayToneMapping.frag, but from other pixels
	float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy + 31.0, vec2(0.06711056, 0.00583715))));
	outColor = vec4(color + (noise - 0.5) / 255.0, 1.0);
}
