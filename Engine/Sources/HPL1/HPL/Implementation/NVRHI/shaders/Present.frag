#version 450

// Copies the finished frame to the window and applies the gamma setting, which
// was a property of the display in the original game. With HDR it also turns the
// display values into the brightness that the screen should have.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform texture2D frameTexture;
layout(set = 0, binding = 128) uniform sampler frameSampler;
layout(std140, set = 0, binding = 256) uniform PresentState
{
	// x: gamma setting, y: 1 / value of white, z: nits of white or 0 without HDR, w: nits of the brightest light
	vec4 gamma;
};

/** Display values to linear light, 1 is white */
vec3 ToLinear(vec3 c)
{
	// Windows shows pictures without HDR with the curve of sRGB, which is brighter in the dark than 2.2.
	vec3 normal = mix(pow((c + 0.055) / 1.055, vec3(2.4)), c / 12.92, lessThanEqual(c, vec3(0.04045)));
	// HdrExpand.frag made everything above white with 2.2.
	return mix(normal, pow(c, vec3(2.2)), greaterThan(c, vec3(1.0)));
}

/** Linear light with the colors of sRGB to the values of HDR10 */
vec3 ToHdr10(vec3 nits)
{
	const mat3 toRec2020 = mat3(0.6274, 0.0691, 0.0164, 0.3293, 0.9195, 0.0880, 0.0433, 0.0114, 0.8956);
	vec3 y = pow(clamp(toRec2020 * nits / 10000.0, 0.0, 1.0), vec3(0.1593017578125));
	return pow((0.8359375 + 18.8515625 * y) / (1.0 + 18.6875 * y), vec3(78.84375));
}

void main()
{
	vec3 c = texture(sampler2D(frameTexture, frameSampler), uv).rgb * gamma.y;
	if(gamma.x <= 0.0) c = vec3(0.0);
	else if(gamma.x < 0.9999 || gamma.x > 1.0001) c = pow(max(c, vec3(0.0)), vec3(1.0 / gamma.x));
	if(gamma.z > 0.0) c = ToHdr10(min(ToLinear(max(c, vec3(0.0))) * gamma.z, vec3(gamma.w)));
	outColor = vec4(c, 1.0);
}
