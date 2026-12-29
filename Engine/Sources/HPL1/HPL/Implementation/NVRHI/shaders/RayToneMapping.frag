#version 460
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_samplerless_texture_functions : require
#include "RayScene.glsl"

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

	// Keeps dark colors as they are and lets bright ones fade to white
	const float white = 8.0;
	vec3 c = light.rgb * texelFetch(exposure, ivec2(0), 0).r;
	c = min(c * (1.0 + c / (white * white)) / (1.0 + c), vec3(1.0));
	c = pow(c, vec3(1.0 / 2.2));
	// Dark gradients would have visible steps with 8 bits.
	float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
	outColor = vec4(c + (noise - 0.5) / 255.0, 1.0);
}
