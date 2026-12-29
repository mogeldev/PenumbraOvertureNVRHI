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
	mat4 worldToProjection;
};

// Must match eRayLightFlag.
const uint LIGHT_SPOT = 1;
const uint LIGHT_SHADOWS = 2;
const uint LIGHT_ONLY_IN_SECTOR = 4;

layout(std430, set = 0, binding = 2) readonly buffer Lights { Light lights[]; };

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

bool ReachesObject(Light light, Instance i)
{
	return (light.flags & LIGHT_ONLY_IN_SECTOR) == 0 ||
			((sectorBits[i.sectorWord + light.sector / 32] >> (light.sector % 32)) & 1) != 0;
}
