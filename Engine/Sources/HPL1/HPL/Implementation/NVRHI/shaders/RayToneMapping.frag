#version 460
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_samplerless_texture_functions : require
#include "RayScene.glsl"
#include "RayToneMapping.glsl"

// Brings the modern light into the picture of the normal renderer, which has
// display values from 0 to 1.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 4) uniform texture2D hdrLight;
layout(set = 2, binding = 5) uniform texture2D exposure;

void main()
{
	vec4 light = texelFetch(hdrLight, ivec2(gl_FragCoord.xy), 0);
	if(light.a == 0.0) discard;

	outColor = vec4(ToDisplay(light.rgb, texelFetch(exposure, ivec2(0), 0).r), 1.0);
}
