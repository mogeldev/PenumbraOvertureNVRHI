// The surface of water and what is below it. Needs RayScene.glsl, RayLights.glsl, RayIndirect.glsl,
// RayToneMapping.glsl and the function KnownLight from RayBounce.glsl.

/** Slope of small waves that move in different directions */
vec2 Waves(vec2 p)
{
	const vec4 waves[5] = vec4[](	vec4(3.1, 1.7, 1.1, 0.012), vec4(-2.3, 4.9, 1.6, 0.010), vec4(7.7, -3.3, 2.3, 0.008),
									vec4(-9.1, -8.3, 3.1, 0.006), vec4(5.9, 14.3, 3.9, 0.004));
	vec2 slope = vec2(0.0);
	for(int k = 0; k < 5; ++k)
		slope += normalize(waves[k].xy) * cos(dot(p, waves[k].xy) + mirror.z * waves[k].z) * waves[k].w;
	return slope;
}

// How strong the waves bend the view. The ones of the reflections alone could hardly be seen.
const float BEND = 2.5;

/** Upwards. \param strength Of the waves */
vec3 WaterNormal(vec3 position, float strength)
{
	vec2 slope = Waves(position.xz) * strength;
	return normalize(vec3(-slope.x, 1.0, -slope.y));
}

/**
 * The water that is drawn. The shader has to return if it is not there: after a discard alone
 * the GPU runs on, and then pixels without water are as slow as the ones with it.
 * \param dist The way to it along the ray
 * \return false if it is not in this pixel
 */
bool FindWater(vec3 ray, out float dist, out Instance i, out vec3 position)
{
	dist = 0.0;
	position = camera.position.xyz;
	i = instances[counts.y];

	Hit water;
	// Only few objects are water, so this is much faster than looking for the solid ones first.
	// The alpha channel of water is no hole.
	if(!TraceObject(gl_RayFlagsOpaqueEXT, MASK_WATER, camera.position.xyz, ray, view.x, view.y, water)) return false;
	// Every surface is drawn on its own, right after the normal renderer has drawn it.
	if(water.instance != counts.y) return false;

	uvec3 tri = LoadTriangle(i, water.triangle);
	vec3 a = water.objectToWorld * vec4(LoadPosition(i, tri.x), 1.0);
	vec3 normal = normalize(cross(water.objectToWorld * vec4(LoadPosition(i, tri.y), 1.0) - a,
									water.objectToWorld * vec4(LoadPosition(i, tri.z), 1.0) - a));
	// Waterfalls and drops do not reflect anything.
	if(abs(normal.y) < 0.9) return false;
	if(TraceHidden(camera.position.xyz, ray, view.x, water.dist)) return false;

	dist = water.dist;
	position = camera.position.xyz + ray * water.dist;
	return true;
}

//-----------------------------------------------------------------------

/** What one meter of water does */
struct Water
{
	// How fast light gets lost
	vec3 loss;
	// The color that it sends back
	vec3 color;
	// Lines on the surface
	vec3 pattern;
	// Meters of water that are added everywhere, or flat puddles would have no color
	float film;
};

Water GetWater(Instance i, vec3 position)
{
	// The smallest picture is the average.
	float last = float(textureQueryLevels(TEXTURE(i.diffuseMap)) - 1);
	vec4 average = textureLod(TEXTURE(i.diffuseMap), vec2(0.5), last);
	uint blend = (i.flags >> INSTANCE_BLEND_SHIFT) & 7u;
	// This one doubles the picture, so gray is clear.
	vec3 c = ToLinear(blend == BLEND_MUL_X2 ? min(average.rgb * 2.0, vec3(1.0)) : average.rgb);

	// Clear water
	Water w;
	w.loss = vec3(0.45, 0.16, 0.11);
	w.color = vec3(0.02, 0.07, 0.09);
	w.pattern = vec3(0.0);
	w.film = 0.0;
	if(blend == BLEND_MUL || blend == BLEND_MUL_X2)
	{
		// Acid and dirty puddles
		w.loss = -log(clamp(c, 0.01, 0.95));
		w.color = c * 0.25;
		w.film = 0.7;
	}
	else if(blend == BLEND_ALPHA)
	{
		// Dark water
		w.loss = vec3(-log(max(1.0 - average.a, 0.05)) * 1.1);
		w.color = c * 0.4 + 0.004;
	}
	// As often as in the ice cave
	else w.pattern = textureLod(TEXTURE(i.diffuseMap), position.xz * 0.375, 0.0).rgb * 0.15;
	return w;
}

/** The light of the lamps at a point in the water */
vec3 LampLight(Instance i, vec3 position)
{
	vec3 light = vec3(0.0);
	uint count = lightLists[i.lightList];
	for(uint n = 0; n < count; ++n)
	{
		Light l = lights[lightLists[i.lightList + 1 + n]];
		LightSample s;
		if(!SampleLight(l, position, s)) continue;
		vec3 c = ToLinear(s.diffuse) * LAMP_STRENGTH;
		if(all(lessThan(c, vec3(0.0001)))) continue;
		if((l.flags & LIGHT_SHADOWS) != 0 && TraceShadow(position, l.position)) continue;
		light += c;
	}
	return light;
}

/** The picture without the water at any place. \param pixel With the jitter */
vec3 Background(vec2 pixel)
{
	vec2 p = pixel - 0.5;
	ivec2 base = ivec2(floor(p)), first = ivec2(waterPart.xy), last = ivec2(waterPart.zw) - 1;
	vec2 f = p - vec2(base);
	vec3 c[4];
	for(int k = 0; k < 4; ++k) c[k] = texelFetch(otherSurface, clamp(base + ivec2(k & 1, k >> 1), first, last), 0).rgb;
	return mix(mix(c[0], c[1], f.x), mix(c[2], c[3], f.x), f.y);
}

/** The light in the picture without the water. \param clear Part of it that the fog in front of the water lets through */
vec3 BackgroundLight(vec2 pixel, float exposure, float clear)
{
	vec3 c = Background(pixel);
	if(fog.w != 0.0) c = max(c - ExposedColor(fog.rgb, exposure) * (1.0 - clear), 0.0) / max(clear, 0.05);
	return FromDisplay(c) / max(exposure, 0.0001);
}

/** The light from behind the surface. \param end The place where it comes from, \param normal The one of the surface there */
vec3 BentLight(vec3 position, vec3 direction, float exposure, float clear, out vec3 end, out vec3 normal)
{
	Hit hit;
	float dist = view.y;
	normal = vec3(0.0, 1.0, 0.0);
	if(TraceVisible(position, direction, 0.0, view.y, hit))
	{
		dist = hit.dist;
		Instance i = instances[hit.instance];
		uvec3 tri = LoadTriangle(i, hit.triangle);
		vec3 a = hit.objectToWorld * vec4(LoadPosition(i, tri.x), 1.0);
		normal = normalize(cross(hit.objectToWorld * vec4(LoadPosition(i, tri.y), 1.0) - a,
								hit.objectToWorld * vec4(LoadPosition(i, tri.z), 1.0) - a));
		if(dot(normal, direction) > 0.0) normal = -normal;
	}
	end = position + direction * dist;

	float known = 0.0;
	vec2 pixel = gl_FragCoord.xy;
	vec3 way = end - camera.position.xyz;
	float depth = -dot(way, camera.back.xyz);
	if(dist < view.y && depth > view.x)
	{
		vec2 p = vec2(dot(way, camera.right.xyz), dot(way, camera.up.xyz)) / depth;
		pixel = ((p * camera.projection.xy - camera.projection.zw) * 0.5 + 0.5) * view.zw + jitter.xy;
		// Only a part of the picture was copied for this water.
		vec2 border = min(pixel - waterPart.xy, waterPart.zw - pixel) / view.zw;
		known = smoothstep(0.0, 0.04, min(border.x, border.y));
		if(known > 0.0 && TraceHidden(camera.position.xyz, way, 0.0, 0.995)) known = 0.0;
	}
	// Places that the camera does not see are replaced with what is straight behind the water.
	vec3 light = known < 1.0 ? BackgroundLight(gl_FragCoord.xy, exposure, clear) : vec3(0.0);
	return known > 0.0 ? mix(light, BackgroundLight(pixel, exposure, clear), known) : light;
}

/**
 * The light from below the surface, or from above it if the camera is in the water.
 * \param direction Of the view behind the surface, 0 if the surface is only a mirror there
 */
vec3 LightBehind(Instance i, vec3 position, vec3 direction, float above, float exposure, float clear)
{
	// Without reflections there is nothing else to show in the mirror.
	if(direction == vec3(0.0)) return BackgroundLight(gl_FragCoord.xy, exposure, clear);

	vec3 start = position - vec3(0.0, 0.005 * above, 0.0), end, normal;
	vec3 light = BentLight(start, direction, exposure, clear, end, normal);
	// Behind the surface is water if the camera is above it, and air if it is below.
	if(above < 0.0) return light;

	Water w = GetWater(i, position);
	float dist = distance(start, end);
	// The light of the lamps has to get down there too.
	light *= exp(-w.loss * (dist + max(start.y - end.y, 0.0) + w.film));

	vec3 around;
	if(KnownLight(end, normal, around) <= 0.0) around = ToLinear(i.ambient.rgb) * 0.5;
	vec3 lamps = LampLight(i, start + direction * min(dist * 0.5, 0.3)) * 0.5 + around;
	return light + lamps * (w.color * (1.0 - exp(-w.loss * (dist * 2.0 + w.film))) + w.pattern);
}
