// The pictures with indirect light and reflections. They are smaller than the real
// one, so every pixel also has the surface that it belongs to.

#extension GL_EXT_samplerless_texture_functions : require

// What a pass reads. rgb is the light, a is the number of pictures in it.
layout(set = 2, binding = 4) uniform texture2D indirectLight;
// xyz is the normal, w is the depth or 0 if there is no surface
layout(set = 2, binding = 5) uniform texture2D indirectSurface;
// The same for a second kind of light, not every pass has it
layout(set = 2, binding = 6) uniform texture2D otherLight;
layout(set = 2, binding = 7) uniform texture2D otherSurface;

vec3 IndirectPosition(Camera c, ivec2 pixel, float depth)
{
	return c.position.xyz + CameraRay(c, (vec2(pixel) + 0.5) / vec2(indirectSize.xy)) * depth;
}

/** How well a pixel fits to a surface, 0 to 1 */
float SurfaceWeight(texture2D surfaces, Camera c, ivec2 pixel, vec3 position, vec3 normal)
{
	if(any(lessThan(pixel, ivec2(0))) || any(greaterThanEqual(pixel, ivec2(indirectSize.xy)))) return 0.0;
	vec4 surface = texelFetch(surfaces, pixel, 0);
	if(surface.w <= 0.0) return 0.0;
	float offset = abs(dot(normal, IndirectPosition(c, pixel, surface.w) - position));
	return pow(max(dot(normal, surface.xyz), 0.0), 16.0) * exp(-offset / (0.01 + 0.01 * surface.w));
}

/** How many pictures are put together. Few rays find a light in dark places, so those need more of them. */
float MaxPictures(vec3 last, float normal, float dark)
{
	return mix(dark, normal, smoothstep(0.002, 0.02, dot(last, vec3(0.2126, 0.7152, 0.0722))));
}

/** The light for a pixel of the real picture */
vec3 ReadLight(texture2D light, texture2D surfaces, vec2 uv, vec3 position, vec3 normal)
{
	vec2 p = uv * vec2(indirectSize.xy) - 0.5;
	ivec2 base = ivec2(floor(p));
	vec2 f = p - vec2(base);
	vec4 sum = vec4(0.0), around = vec4(0.0);
	for(int i = 0; i < 4; ++i)
	{
		ivec2 o = ivec2(i & 1, i >> 1);
		vec2 b = mix(1.0 - f, f, vec2(o));
		float w = b.x * b.y + 0.001;
		vec4 c = vec4(texelFetch(light, clamp(base + o, ivec2(0), ivec2(indirectSize.xy) - 1), 0).rgb, 1.0) * w;
		around += c;
		sum += c * SurfaceWeight(surfaces, camera, base + o, position, normal);
	}
	// Thin things can be missing in the small picture, they get the light around them.
	return sum.a > 0.0001 ? sum.rgb / sum.a : around.rgb / around.a;
}

/** The light at any point. \return the number of pictures in it, 0 if the camera does not see the point */
float FindLight(texture2D light, texture2D surfaces, Camera c, vec3 position, vec3 normal, out vec3 result)
{
	result = vec3(0.0);
	vec3 way = position - c.position.xyz;
	float depth = -dot(way, c.back.xyz);
	if(depth <= 0.0) return 0.0;

	vec2 p = vec2(dot(way, c.right.xyz), dot(way, c.up.xyz)) / depth;
	p = ((p * c.projection.xy - c.projection.zw) * 0.5 + 0.5) * vec2(indirectSize.xy) - 0.5;
	ivec2 base = ivec2(floor(p));
	vec2 f = p - vec2(base);
	vec4 sum = vec4(0.0);
	float weight = 0.0;
	for(int k = 0; k < 4; ++k)
	{
		ivec2 o = ivec2(k & 1, k >> 1);
		vec2 b = mix(1.0 - f, f, vec2(o));
		if(SurfaceWeight(surfaces, c, base + o, position, normal) < 0.3) continue;
		sum += texelFetch(light, base + o, 0) * (b.x * b.y);
		weight += b.x * b.y;
	}
	if(weight <= 0.01) return 0.0;
	result = sum.rgb / weight;
	return sum.a / weight;
}
