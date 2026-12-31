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
	const vec3 brightness = vec3(0.2126, 0.7152, 0.0722);
	vec3 position = IndirectPosition(camera, pixel, surface.w);
	vec3 light[25];
	float tapWeights[25];
	float weights = 0.0, brightest = -1.0;
	int brightestTap = 0;
	for(int n = 0; n < 25; ++n)
	{
		ivec2 o = ivec2(n % 5 - 2, n / 5 - 2);
		ivec2 p = pixel + o * int(indirectSize.z);
		float w = kernel[abs(o.x)] * kernel[abs(o.y)] * SurfaceWeight(indirectSurface, camera, p, position, surface.xyz);
		tapWeights[n] = w;
		light[n] = w > 0.0 ? texelFetch(indirectLight, p, 0).rgb : vec3(0.0);
		float b = dot(light[n], brightness);
		weights += w;
		if(w > 0.0 && b > brightest) { brightest = b; brightestTap = n; }
	}
	if(weights <= 0.0) return;

	// Reflections: single pixels far brighter than the others would become blobs.
	// Compare with the average without the brightest one, which is likely such a pixel.
	float limit = 1e30;
	if(indirectSize.w != 0u)
	{
		// Taking the brightest one out of a finished sum can leave less than 0 on small surfaces.
		float others = 0.0, otherWeights = 0.0;
		for(int n = 0; n < 25; ++n)
		{
			if(n == brightestTap) continue;
			others += dot(light[n], brightness) * tapWeights[n];
			otherWeights += tapWeights[n];
		}
		if(otherWeights > 0.0001) limit = 4.0 * others / otherWeights + 1e-5;
	}

	vec3 sum = vec3(0.0);
	for(int n = 0; n < 25; ++n)
	{
		float b = dot(light[n], brightness);
		sum += light[n] * (tapWeights[n] * (b > limit ? limit / b : 1.0));
	}
	outLight.rgb = sum / weights;
}
