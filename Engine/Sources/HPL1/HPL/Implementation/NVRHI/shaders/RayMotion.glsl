// Where things were in the last picture. Needs RayScene.glsl.

float HardwareDepth(float depth)
{
	return clamp(view.y / (view.y - view.x) * (1.0 - view.x / depth), 0.0, 1.0);
}

vec3 PreviousPosition(Instance i, Hit hit, vec3 position)
{
	vec4 local = vec4(hit.worldToObject * vec4(position, 1.0), 1.0);
	if(i.lastPositions != uvec2(0))
	{
		// Animated models: the same point of the triangle before it was deformed
		uvec3 tri = LoadTriangle(i, hit.triangle);
		local.xyz = LoadVec4(i.lastPositions, tri.x).xyz * (1.0 - hit.barycentrics.x - hit.barycentrics.y) +
					LoadVec4(i.lastPositions, tri.y).xyz * hit.barycentrics.x +
					LoadVec4(i.lastPositions, tri.z).xyz * hit.barycentrics.y;
	}
	return vec3(dot(i.lastTransform[0], local), dot(i.lastTransform[1], local), dot(i.lastTransform[2], local));
}

bool ProjectMotion(vec3 way, vec2 now, out vec2 motion)
{
	motion = vec2(0.0);
	float lastDepth = -dot(way, lastCamera.back.xyz);
	if(lastDepth <= 0.0) return false;
	vec2 last = vec2(dot(way, lastCamera.right.xyz), dot(way, lastCamera.up.xyz)) / lastDepth;
	last = (last * lastCamera.projection.xy - lastCamera.projection.zw) * 0.5 + 0.5;
	motion = (last - now) * view.zw;
	return true;
}

/**
 * A ray finds out what a pixel shows.
 * \param motion From the pixel to its place in the last picture, in pixels and without the jitter
 * \param depth Distance from the camera plane
 * \return false if it was behind the camera
 */
bool FindMotion(vec2 pixel, out vec2 motion, out float depth)
{
	vec2 now = (pixel - jitter.xy) / view.zw;
	vec3 ray = CameraRay(camera, now);
	vec3 way = ray * view.y;
	depth = view.y;
	motion = vec2(0.0);
	Hit hit;
	if(TraceVisible(camera.position.xyz, ray, view.x, view.y, hit))
	{
		depth = hit.dist;
		way = PreviousPosition(instances[hit.instance], hit, camera.position.xyz + ray * hit.dist) - lastCamera.position.xyz;
	}
	return ProjectMotion(way, now, motion);
}
