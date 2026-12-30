#version 460
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_samplerless_texture_functions : require
#include "RayScene.glsl"
#include "RayMotion.glsl"

// Mixes the picture with the ones before.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 4) uniform texture2D picture;
layout(set = 2, binding = 5) uniform texture2D lastPicture;

// Part of the new picture
const float NEW_PART = 0.1;

// Brightness and two color differences, colors that belong together are closer there.
vec3 ToYCoCg(vec3 c)
{
	return vec3(dot(c, vec3(0.25, 0.5, 0.25)), dot(c, vec3(0.5, 0.0, -0.5)), dot(c, vec3(-0.25, 0.5, -0.25)));
}

vec3 FromYCoCg(vec3 c)
{
	return vec3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z);
}

/** Catmull-Rom filter, a linear one would blur the picture more with every movement. */
vec3 ReadLast(vec2 pixel)
{
	vec2 p = pixel - 0.5;
	ivec2 base = ivec2(floor(p));
	vec2 f = p - vec2(base);
	vec2 w[4];
	w[0] = f * (-0.5 + f * (1.0 - 0.5 * f));
	w[1] = 1.0 + f * f * (-2.5 + 1.5 * f);
	w[2] = f * (0.5 + f * (2.0 - 1.5 * f));
	w[3] = f * f * (-0.5 + 0.5 * f);
	ivec2 end = textureSize(lastPicture, 0) - 1;
	vec3 sum = vec3(0.0);
	for(int y = 0; y < 4; ++y)
		for(int x = 0; x < 4; ++x)
			sum += texelFetch(lastPicture, clamp(base + ivec2(x, y) - 1, ivec2(0), end), 0).rgb * (w[x].x * w[y].y);
	return sum;
}

void main()
{
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	vec3 color = texelFetch(picture, pixel, 0).rgb;
	outColor = vec4(color, 1.0);
	if(jitter.z == 0.0) return;

	vec2 motion;
	float depth;
	if(!FindMotion(gl_FragCoord.xy, motion, depth)) return;
	vec2 lastPixel = gl_FragCoord.xy + motion;
	if(any(lessThan(lastPixel, vec2(0.0))) || any(greaterThan(lastPixel, view.zw))) return;

	////////////////////////////////
	// Colors that are not around the pixel any more have to go, for example behind
	// something that has moved.
	ivec2 end = textureSize(picture, 0) - 1;
	vec3 sum = vec3(0.0), squares = vec3(0.0);
	for(int y = -1; y <= 1; ++y)
	{
		for(int x = -1; x <= 1; ++x)
		{
			vec3 c = ToYCoCg(texelFetch(picture, clamp(pixel + ivec2(x, y), ivec2(0), end), 0).rgb);
			sum += c;
			squares += c * c;
		}
	}
	vec3 mean = sum / 9.0;
	vec3 range = sqrt(max(squares / 9.0 - mean * mean, vec3(0.0))) * 1.25 + 0.002;
	vec3 offset = ToYCoCg(ReadLast(lastPixel)) - mean;
	vec3 outside = abs(offset / range);
	offset /= max(max(outside.x, max(outside.y, outside.z)), 1.0);

	outColor.rgb = mix(FromYCoCg(mean + offset), color, NEW_PART);
}
