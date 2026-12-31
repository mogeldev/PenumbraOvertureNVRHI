// RayBloom.glsl
// Pictures of the bloom, every one has half the size of the one before.

/** Four pixels of the source are one of the target. The ones around them count too, or small lights would flicker. */
const float BLOOM_KERNEL[4] = float[](0.125, 0.375, 0.375, 0.125);

/** A picture with half the size of the target, without visible pixels */
vec3 ReadSmaller(texture2D source, vec2 targetPixel)
{
	vec2 p = targetPixel * 0.5;
	ivec2 base = ivec2(floor(p)), last = textureSize(source, 0) - 1;
	vec2 f = p - vec2(base) - 0.5;
	vec2 weights[3] = vec2[](0.5 * (0.5 - f) * (0.5 - f), 0.75 - f * f, 0.5 * (0.5 + f) * (0.5 + f));
	vec3 sum = vec3(0.0);
	for(int y = 0; y < 3; ++y)
		for(int x = 0; x < 3; ++x)
			sum += texelFetch(source, clamp(base + ivec2(x, y) - 1, ivec2(0), last), 0).rgb * (weights[x].x * weights[y].y);
	return sum;
}
