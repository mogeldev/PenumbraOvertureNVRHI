// The lights of the game for shaders that trace rays. This is the same light as
// in core/programs, docs/RayTracing.md describes it.

// Must match cRayLight and cLightDefinition.
struct Light
{
	vec3 position;
	float range;
	vec3 color;
	float specular;
	// Spotlights only
	vec3 direction;
	float cosMaxAngle;
	uint flags;
	uint falloffMap;
	uint projectionMap;
	uint sector;
	// Radius of the part that shines, for soft shadows
	float size;
	// Linear, of the color without the falloff
	float brightness;
	float padding0;
	float padding1;
	mat4 worldToProjection;
};

// Must match eRayLightFlag.
const uint LIGHT_SPOT = 1;
const uint LIGHT_SHADOWS = 2;

layout(std430, set = 0, binding = 2) readonly buffer Lights { Light lights[]; };

// The modern light has linear values without a limit. The colors of the game are
// display values, this is how much brighter than them a lamp is.
const float LAMP_STRENGTH = 5.0;

vec3 ToLinear(vec3 color)
{
	return pow(max(color, vec3(0.0)), vec3(2.2));
}

/** What arrives at a point if nothing is in the way */
struct LightSample
{
	vec3 toLight;
	// The surface color and the angle still have to be applied
	vec3 diffuse;
	float specular;
};

bool SampleLight(Light light, vec3 position, out LightSample result)
{
	vec3 toLight = light.position - position;
	float relative = dot(toLight, toLight) / (light.range * light.range);
	if(relative >= 1.0) return false;

	result.toLight = toLight;
	// The coordinate is the square of the distance.
	float falloff = textureLod(TEXTURE(light.falloffMap), vec2(relative, 0.5), 0.0).x;
	result.diffuse = light.color * falloff;
	result.specular = light.specular * falloff;

	if((light.flags & LIGHT_SPOT) != 0)
	{
		vec3 uv = (light.worldToProjection * vec4(position, 1.0)).xyz;
		if(uv.z <= 0.0) return false;
		vec4 projection = textureLod(TEXTURE(light.projectionMap), uv.xy / uv.z, 0.0);
		result.diffuse *= projection.rgb;
		result.specular *= projection.a;
	}
	return result.specular > 0.0 || any(greaterThan(result.diffuse, vec3(0.0)));
}

/** Rough part of a light that gets to a point, also over other surfaces, so it goes further than the light */
float LightReach(vec3 lightPosition, float range, vec3 position)
{
	float reach = max(1.0 - distance(lightPosition, position) / (2.0 * range), 0.0);
	return reach * reach;
}

/**
 * How many of the last pictures still fit after lights got brighter or darker. If the only
 * lamp goes out it is 0, and slow changes have no limit that matters.
 */
float PictureLimit(vec3 position)
{
	if(counts.x == 0) return 1e6;
	float change = 0.0, all = 0.0;
	for(uint n = 0; n < counts.x; ++n)
	{
		float amount = lightChanges[n].x * LightReach(changedLights[n].xyz, changedLights[n].w, position);
		change += abs(amount);
		// The light that is gone counts too.
		all += max(-amount, 0.0);
	}
	if(change <= 0.0) return 1e6;
	// Not only the lights that shine on the object: the others reach it over other surfaces, like the changed ones.
	for(uint n = 0; n < counts.w; ++n)
		all += lights[n].brightness * LightReach(lights[n].position, lights[n].range, position);
	return max(all, change) / change - 1.0;
}

/**
 * How much of a light can be seen from a point, 0 to 1.
 * \param noise 0 to 1, different for neighbour pixels
 * \param count, first Points on the light, and how many of them find out if there is a half shadow
 */
float LightVisibility(Light light, vec3 from, float noise, int count, int first)
{
	if((light.flags & LIGHT_SHADOWS) == 0) return 1.0;
	if(effects.x == 0) return TraceHoleShadow(from, light.position) ? 0.0 : 1.0;

	// Points on a disc that faces the surface. The ones at the edge come first,
	// most pixels are not in a half shadow and the first ones show that.
	// The cages around many lamps are so close to the light that their shadows would
	// dissolve. So no half shadow is wider than this part of the distance: the rays
	// go to the disc at first, and from the turning point on to the center.
	const float maxWidth = 0.03;
	float limit = maxWidth * distance(light.position, from);
	float turn = limit / (limit + light.size);
	vec3 w = normalize(light.position - from);
	vec3 u = normalize(cross(w, abs(w.y) < 0.9 ? vec3(0,1,0) : vec3(1,0,0)));
	vec3 v = cross(w, u);
	int open = 0;
	for(int i = 0; i < count; ++i)
	{
		float angle = float(i) * 2.3999632 + noise * 6.2831853;
		float radius = light.size * sqrt((float(count - i) - 0.5) / float(count));
		vec3 target = light.position + (u * cos(angle) + v * sin(angle)) * radius;
		vec3 middle = mix(from, target, turn);
		if(!TraceHoleShadow(from, middle) && !TraceHoleShadow(middle, light.position)) ++open;
		if(i == first - 1 && (open == 0 || open == first)) return open == 0 ? 0.0 : 1.0;
	}
	return float(open) / float(count);
}
