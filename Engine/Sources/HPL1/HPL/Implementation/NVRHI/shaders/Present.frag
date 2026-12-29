#version 450

// Copies the finished frame to the window and applies the gamma setting, which
// was a property of the display in the original game.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform texture2D frameTexture;
layout(set = 0, binding = 128) uniform sampler frameSampler;
layout(std140, set = 0, binding = 256) uniform PresentState { vec4 gamma; };

void main()
{
	vec3 c = texture(sampler2D(frameTexture, frameSampler), uv).rgb;
	if(gamma.x <= 0.0) c = vec3(0.0);
	else if(gamma.x < 0.9999 || gamma.x > 1.0001) c = pow(max(c, vec3(0.0)), vec3(1.0 / gamma.x));
	outColor = vec4(c, 1.0);
}
