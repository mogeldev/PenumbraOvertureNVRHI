#version 460
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_samplerless_texture_functions : require
#include "RayScene.glsl"
#include "RayToneMapping.glsl"

// Adds the light in the air to the finished world. That has display values, so
// they become linear for it and go back again.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

// rgb is the light with the exposure, a is the depth of the surface behind it
layout(set = 2, binding = 4) uniform texture2D beamLight;
layout(set = 2, binding = 5) uniform texture2D picture;
// a is the depth, 0 where the normal renderer has drawn
layout(set = 2, binding = 6) uniform texture2D hdrLight;

void main()
{
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	vec2 place = (gl_FragCoord.xy - jitter.xy) / view.zw;
	float depth = beams.y != 0.0 ? texelFetch(hdrLight, pixel, 0).a : 0.0;
	if(depth <= 0.0)
	{
		Hit hit;
		depth = TraceVisible(camera.position.xyz, CameraRay(camera, place), view.x, view.y, hit) ? hit.dist : view.y;
	}

	vec2 p = place * vec2(indirectSize.xy) - 0.5;
	ivec2 base = ivec2(floor(p));
	vec2 f = p - vec2(base);
	vec4 sum = vec4(0.0);
	for(int i = 0; i < 4; ++i)
	{
		ivec2 o = ivec2(i & 1, i >> 1);
		vec2 b = mix(1.0 - f, f, vec2(o));
		vec4 c = texelFetch(beamLight, clamp(base + o, ivec2(0), ivec2(indirectSize.xy) - 1), 0);
		// Thin things can be missing in the small picture, they get the light around them.
		sum += vec4(c.rgb, 1.0) * (b.x * b.y * exp(-abs(c.a - depth) / (0.1 * depth)) + 0.0001);
	}
	vec3 light = sum.rgb / sum.a;
	if(all(lessThan(light, vec3(0.00001)))) discard;

	vec3 color = ToDisplay(FromDisplay(texelFetch(picture, pixel, 0).rgb) + light, 1.0);
	// Same noise as in RayToneMapping.frag, but from other pixels
	float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy + 17.0, vec2(0.06711056, 0.00583715))));
	outColor = vec4(color + (noise - 0.5) / 255.0, 1.0);
}
