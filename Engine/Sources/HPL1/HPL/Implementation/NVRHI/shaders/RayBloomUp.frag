#version 460
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_samplerless_texture_functions : require
#include "RayBloom.glsl"

// Adds the wider light of the smaller pictures to one of the bloom.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outLight;

layout(set = 2, binding = 4) uniform texture2D light;
layout(set = 2, binding = 5) uniform texture2D smaller;

// Part of the smaller pictures, more of it spreads the light further.
const float WIDE = 0.65;

void main()
{
	outLight = vec4(mix(texelFetch(light, ivec2(gl_FragCoord.xy), 0).rgb, ReadSmaller(smaller, gl_FragCoord.xy), WIDE), 1.0);
}
