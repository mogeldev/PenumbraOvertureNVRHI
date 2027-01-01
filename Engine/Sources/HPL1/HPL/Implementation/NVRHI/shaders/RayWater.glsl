// What the two passes for water have in common. Needs RayScene.glsl.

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

/** The water that is drawn. \return false if it is not in this pixel */
bool FindWater(vec3 ray, out Hit water, out Instance i, out uvec3 tri, out vec3 position)
{
	// Pixels without water can run on after the discard, so they need values that are safe to use.
	i = instances[counts.y];
	tri = uvec3(0);
	position = camera.position.xyz;
	water.instance = counts.y;
	water.triangle = 0;
	water.barycentrics = vec2(0.0);
	water.dist = 0.0;
	water.front = true;
	water.objectToWorld = water.worldToObject = mat4x3(1.0);

	Hit solid, hit;
	float end = TraceVisible(camera.position.xyz, ray, view.x, view.y, solid) ? solid.dist : view.y;
	// The alpha channel of water is no hole.
	if(!TraceObject(gl_RayFlagsOpaqueEXT, MASK_WATER, camera.position.xyz, ray, view.x, end, hit)) return false;
	// Every surface is drawn on its own, right after the normal renderer has drawn it.
	if(hit.instance != counts.y) return false;

	water = hit;
	tri = LoadTriangle(i, water.triangle);
	vec3 a = water.objectToWorld * vec4(LoadPosition(i, tri.x), 1.0);
	vec3 normal = normalize(cross(water.objectToWorld * vec4(LoadPosition(i, tri.y), 1.0) - a,
									water.objectToWorld * vec4(LoadPosition(i, tri.z), 1.0) - a));
	// Waterfalls and drops do not reflect anything.
	if(abs(normal.y) < 0.9) return false;

	position = camera.position.xyz + ray * water.dist;
	return true;
}
