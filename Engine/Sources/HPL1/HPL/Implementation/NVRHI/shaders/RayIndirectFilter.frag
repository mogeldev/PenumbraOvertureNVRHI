#version 460
#extension GL_GOOGLE_include_directive : enable
#include "RayScene.glsl"
#include "RayIndirect.glsl"

// Takes the noise out of indirect light and reflections without mixing different surfaces.
// Runs several times with growing distances between the pixels.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outLight;

void main()
{
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	vec4 surface = texelFetch(indirectSurface, pixel, 0);
	outLight = texelFetch(indirectLight, pixel, 0);
	if(surface.w <= 0.0) return;

	const float kernel[3] = float[](6.0, 4.0, 1.0);
	vec3 position = IndirectPosition(camera, pixel, surface.w);
	vec3 sum = vec3(0.0);
	float weights = 0.0;
	for(int y = -2; y <= 2; ++y)
	{
		for(int x = -2; x <= 2; ++x)
		{
			ivec2 p = pixel + ivec2(x, y) * int(indirectSize.z);
			float w = kernel[abs(x)] * kernel[abs(y)] * SurfaceWeight(indirectSurface, camera, p, position, surface.xyz);
			if(w <= 0.0) continue;
			sum += texelFetch(indirectLight, p, 0).rgb * w;
			weights += w;
		}
	}
	if(weights > 0.0) outLight.rgb = sum / weights;
}
