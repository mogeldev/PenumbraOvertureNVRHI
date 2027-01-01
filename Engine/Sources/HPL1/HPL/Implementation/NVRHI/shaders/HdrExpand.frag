#version 450
#extension GL_EXT_samplerless_texture_functions : require

// The world has display values up to white. This makes its bright parts brighter than
// that for screens with HDR. Dark and normal parts stay as they are.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform texture2D picture;
// x: how many times brighter than white the brightest light is
layout(std140, set = 0, binding = 256) uniform ExpandState { vec4 headroom; };

// Higher values leave more of the picture as it is.
const float START = 4.0;

void main()
{
	vec3 c = pow(texelFetch(picture, ivec2(gl_FragCoord.xy), 0).rgb, vec3(2.2));
	// The same factor for all channels keeps the color.
	c *= mix(1.0, headroom.x, pow(max(max(c.r, c.g), c.b), START));
	outColor = vec4(pow(c / headroom.x, vec3(1.0 / 2.2)), 1.0);
}
