// The picture with the indirect light. It is smaller than the real one, so every
// pixel also has the surface that it belongs to.

#extension GL_EXT_samplerless_texture_functions : require

// rgb is the light, a is the number of pictures in it
layout(set = 2, binding = 4) uniform texture2D indirectLight;
// xyz is the normal, w is the depth or 0 if there is no lit object
layout(set = 2, binding = 5) uniform texture2D indirectSurface;

vec3 IndirectPosition(Camera c, ivec2 pixel, float depth)
{
	return c.position.xyz + CameraRay(c, (vec2(pixel) + 0.5) / vec2(indirectSize.xy)) * depth;
}

/** How well a pixel fits to a surface, 0 to 1 */
float SurfaceWeight(Camera c, ivec2 pixel, vec3 position, vec3 normal)
{
	if(any(lessThan(pixel, ivec2(0))) || any(greaterThanEqual(pixel, ivec2(indirectSize.xy)))) return 0.0;
	vec4 surface = texelFetch(indirectSurface, pixel, 0);
	if(surface.w <= 0.0) return 0.0;
	float offset = abs(dot(normal, IndirectPosition(c, pixel, surface.w) - position));
	return pow(max(dot(normal, surface.xyz), 0.0), 16.0) * exp(-offset / (0.01 + 0.01 * surface.w));
}

/** The light for a pixel of the real picture */
vec3 ReadIndirectLight(vec2 uv, vec3 position, vec3 normal)
{
	vec2 p = uv * vec2(indirectSize.xy) - 0.5;
	ivec2 base = ivec2(floor(p));
	vec2 f = p - vec2(base);
	vec3 sum = vec3(0.0);
	float weights = 0.0;
	for(int i = 0; i < 4; ++i)
	{
		ivec2 o = ivec2(i & 1, i >> 1);
		vec2 b = mix(1.0 - f, f, vec2(o));
		float w = (b.x * b.y + 0.001) * SurfaceWeight(camera, base + o, position, normal);
		if(w <= 0.0) continue;
		sum += texelFetch(indirectLight, base + o, 0).rgb * w;
		weights += w;
	}
	return weights > 0.0 ? sum / weights : vec3(0.0);
}
