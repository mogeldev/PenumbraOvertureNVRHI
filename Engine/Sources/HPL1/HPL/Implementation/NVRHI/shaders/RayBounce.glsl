// What a ray sees, with the light of all lamps. Needs RayScene.glsl and RayLights.glsl
// and this function, which returns 0 if the light at the point is not known:
//   float KnownLight(vec3 position, vec3 normal, out vec3 light)

#include "RayTransparent.glsl"

uint seed;
float Random()
{
	seed = seed * 747796405u + 2891336453u;
	uint x = ((seed >> ((seed >> 28u) + 4u)) ^ seed) * 277803737u;
	return float((x >> 22u) ^ x) / 4294967296.0;
}

/**
 * The light that a solid surface in this direction sends back.
 * \param sharp For reflections, with the details and the things that glow
 * \param dist The way to it, 0 behind a wall
 */
vec3 SolidLight(vec3 origin, vec3 direction, bool sharp, out float dist)
{
	Hit hit;
	dist = view.y;
	if(!TraceObject(gl_RayFlagsNoneEXT, MASK_VISIBLE, origin, direction, 0.0, view.y, hit)) return vec3(0.0);
	dist = hit.front ? hit.dist : 0.0;
	if(!hit.front) return vec3(0.0);
	Instance i = instances[hit.instance];
	if((i.flags & INSTANCE_LIT) == 0) return vec3(0.0);

	uvec3 tri = LoadTriangle(i, hit.triangle);
	vec3 a = hit.objectToWorld * vec4(LoadPosition(i, tri.x), 1.0);
	vec3 ab = hit.objectToWorld * vec4(LoadPosition(i, tri.y), 1.0) - a;
	vec3 ac = hit.objectToWorld * vec4(LoadPosition(i, tri.z), 1.0) - a;
	vec3 normal = normalize(cross(ab, ac));
	if(dot(normal, direction) > 0.0) normal = -normal;
	vec3 position = origin + direction * hit.dist + normal * 0.002;

	vec3 light = vec3(0.0);
	uint count = lightLists[i.lightList];
	for(uint n = 0; n < count; ++n)
	{
		uint l = lightLists[i.lightList + 1 + n];
		LightSample s;
		if(!SampleLight(lights[l], position, s)) continue;
		float angle = dot(normalize(s.toLight), normal);
		if(angle <= 0.0) continue;
		if((lights[l].flags & LIGHT_SHADOWS) != 0 && TraceShadow(position, lights[l].position)) continue;
		light += look.x != 0.0 ? ToLinear(s.diffuse) * (angle * LAMP_STRENGTH) : clamp(s.diffuse * angle, 0.0, 1.0);
	}
	// Light that has bounced more often, as far as it is in the picture
	vec3 known = vec3(0.0);
	bool isKnown = (look.x != 0.0 || sharp) && KnownLight(position, normal, known) > 0.0;
	light += known;
	if(sharp && look.x == 0.0) light += i.ambient.rgb;
	else if(sharp && !isKnown) light += ToLinear(i.ambient.rgb) * 0.5;

	vec2 texCoord = LoadTexCoord(i, tri, hit.barycentrics);
	vec3 glow = vec3(0.0);
	if(sharp && i.illuminationMap != 0xFFFFFFFFu)
	{
		glow = textureLod(TEXTURE(i.illuminationMap), texCoord, 0.0).rgb;
		if(look.x != 0.0) glow = ToLinear(glow) * LAMP_STRENGTH;
	}
	if(light == vec3(0.0)) return glow;

	// The details of the texture would only be noise.
	float level = max(float(textureQueryLevels(TEXTURE(i.diffuseMap))) - (sharp ? 8.0 : 5.0), 0.0);
	vec3 diffuse = textureLod(TEXTURE(i.diffuseMap), texCoord, level).rgb;
	// Single very bright rays would stay visible as spots.
	return glow + (look.x != 0.0 ? min(light * ToLinear(diffuse), vec3(sharp ? 4.0 : 2.0)) : light * diffuse);
}

/** The light that looks like a display value with an average exposure */
vec3 DisplayToLight(vec3 color)
{
	if(look.x == 0.0) return color;
	vec3 c = min(ToLinear(color), vec3(0.8));
	return c / (1.0 - c) / 0.8;
}

/** Part of the light that gets through the fog, for a way that starts at this depth */
float FogPart(float depth, float dist)
{
	float range = max(look.w - look.z, 0.001);
	float start = clamp((look.w - depth) / range, 0.0, 1.0), end = clamp((look.w - depth - dist) / range, 0.0, 1.0);
	return start > 0.0 ? end / start : 0.0;
}

/** Like SolidLight. With sharp also what is in front of the surface: fog, particles and transparent objects */
vec3 BouncedLight(vec3 origin, vec3 direction, bool sharp, out float dist)
{
	vec3 light = SolidLight(origin, direction, sharp, dist);
	if(!sharp || dist <= 0.0) return light;

	float depth = max(dot(camera.position.xyz - origin, camera.back.xyz), 0.0);
	// The normal renderer has no fog where there is no object.
	if(fog.w != 0.0 && dist < view.y) light = mix(DisplayToLight(fog.rgb), light, FogPart(depth, dist));
	if(mirror.w == 0.0) return light;

	Layer layers[MAX_LAYERS];
	int count = FindLayers(MASK_TRANSPARENT, origin, direction, 0.0, dist, layers);
	for(int n = count - 1; n >= 0; --n)
	{
		vec4 c = layers[n].color;
		float part = fog.w != 0.0 ? FogPart(depth, layers[n].dist) : 1.0;
		switch(layers[n].blend)
		{
		case BLEND_ADD:		light += DisplayToLight(c.rgb * part); break;
		case BLEND_ALPHA:	light = mix(light, DisplayToLight(c.rgb), c.a * part); break;
		case BLEND_MUL:
		case BLEND_MUL_X2:
			c.rgb = mix(vec3(1.0), layers[n].blend == BLEND_MUL ? c.rgb : c.rgb * 2.0, part);
			light *= look.x != 0.0 ? ToLinear(c.rgb) : c.rgb;
			break;
		}
	}
	return light;
}
