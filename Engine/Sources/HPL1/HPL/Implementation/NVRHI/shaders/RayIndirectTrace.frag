#version 460
#extension GL_GOOGLE_include_directive : enable
#include "RayScene.glsl"
#include "RayLights.glsl"
#include "RayIndirect.glsl"

// Light that reaches a surface from the other surfaces around it, with one
// bounce. A few rays per picture are not enough, so the pictures are added up
// for as long as the surface stays in view.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outLight;
layout(location = 1) out vec4 outSurface;

const int RAYS = 4;
// Slow enough against noise and fast enough for a moving flashlight
const float MAX_PICTURES = 20.0;

uint seed;
float Random()
{
	seed = seed * 747796405u + 2891336453u;
	uint x = ((seed >> ((seed >> 28u) + 4u)) ^ seed) * 277803737u;
	return float((x >> 22u) ^ x) / 4294967296.0;
}

/** The light that a surface in this direction sends back */
vec3 BouncedLight(vec3 origin, vec3 direction)
{
	Hit hit;
	// Seeing a back face means that the ray is behind a wall.
	if(!TraceObject(gl_RayFlagsNoneEXT, origin, direction, 0.0, view.y, hit) || !hit.front) return vec3(0.0);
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
	for(uint l = 0; l < counts.x; ++l)
	{
		LightSample s;
		if(!ReachesObject(lights[l], i) || !SampleLight(lights[l], position, s)) continue;
		float angle = dot(normalize(s.toLight), normal);
		if(angle <= 0.0) continue;
		if((lights[l].flags & LIGHT_SHADOWS) != 0 && TraceShadow(position, lights[l].position)) continue;
		light += clamp(s.diffuse * angle, 0.0, 1.0);
	}
	if(light == vec3(0.0)) return light;

	// The details of the texture would only be noise.
	float level = max(float(textureQueryLevels(TEXTURE(i.diffuseMap))) - 5.0, 0.0);
	return light * textureLod(TEXTURE(i.diffuseMap), LoadTexCoord(i, tri, hit.barycentrics), level).rgb;
}

void main()
{
	outLight = vec4(0.0);
	outSurface = vec4(0.0);

	vec3 ray = CameraRay(camera, gl_FragCoord.xy / vec2(indirectSize.xy));
	Hit hit;
	if(!TraceVisible(camera.position.xyz, ray, view.x, view.y, hit)) return;
	Instance i = instances[hit.instance];
	if((i.flags & INSTANCE_LIT) == 0) return;

	uvec3 tri = LoadTriangle(i, hit.triangle);
	vec3 weights = vec3(1.0 - hit.barycentrics.x - hit.barycentrics.y, hit.barycentrics);
	vec3 a = hit.objectToWorld * vec4(LoadPosition(i, tri.x), 1.0);
	vec3 ab = hit.objectToWorld * vec4(LoadPosition(i, tri.y), 1.0) - a;
	vec3 ac = hit.objectToWorld * vec4(LoadPosition(i, tri.z), 1.0) - a;
	vec3 position = a + ab * weights.y + ac * weights.z;
	vec3 faceNormal = normalize(cross(ab, ac));
	if(dot(faceNormal, ray) > 0.0) faceNormal = -faceNormal;
	vec3 normal = normalize((LoadVec3(i.normals, tri.x) * weights.x + LoadVec3(i.normals, tri.y) * weights.y +
							LoadVec3(i.normals, tri.z) * weights.z) * mat3(hit.worldToObject));

	////////////////////////////////
	// New light
	uvec2 pixel = uvec2(gl_FragCoord.xy);
	seed = (pixel.x * 1973u + pixel.y * 9277u + effects.z * 26699u) | 1u;
	Random();
	vec3 start = position + faceNormal * 0.002;
	vec3 u = normalize(cross(normal, abs(normal.y) < 0.9 ? vec3(0,1,0) : vec3(1,0,0)));
	vec3 v = cross(normal, u);
	vec3 light = vec3(0.0);
	for(int r = 0; r < RAYS; ++r)
	{
		// More rays along the normal, like the light that a surface takes in
		float radius = (float(r) + Random()) / float(RAYS), angle = Random() * 6.2831853;
		vec3 direction = (u * cos(angle) + v * sin(angle)) * sqrt(radius) + normal * sqrt(1.0 - radius);
		// The smooth normal can point rays into the surface.
		float side = dot(direction, faceNormal);
		if(side < 0.0) direction -= faceNormal * (2.0 * side);
		light += BouncedLight(start, direction);
	}
	light /= float(RAYS);

	////////////////////////////////
	// Light of the pictures before, at the place where the surface was
	float pictures = 0.0;
	vec3 way = position - lastCamera.position.xyz;
	float depth = -dot(way, lastCamera.back.xyz);
	if(effects.w != 0 && depth > 0.0)
	{
		vec2 last = vec2(dot(way, lastCamera.right.xyz), dot(way, lastCamera.up.xyz)) / depth;
		last = ((last * lastCamera.projection.xy - lastCamera.projection.zw) * 0.5 + 0.5) * vec2(indirectSize.xy) - 0.5;
		ivec2 base = ivec2(floor(last));
		vec2 f = last - vec2(base);
		vec4 sum = vec4(0.0);
		float weight = 0.0;
		for(int k = 0; k < 4; ++k)
		{
			ivec2 o = ivec2(k & 1, k >> 1);
			vec2 b = mix(1.0 - f, f, vec2(o));
			if(SurfaceWeight(lastCamera, base + o, position, normal) < 0.3) continue;
			sum += texelFetch(indirectLight, base + o, 0) * (b.x * b.y);
			weight += b.x * b.y;
		}
		if(weight > 0.01)
		{
			sum /= weight;
			pictures = min(sum.a, MAX_PICTURES - 1.0);
			light = mix(sum.rgb, light, 1.0 / (pictures + 1.0));
		}
	}
	// One broken value would stay forever.
	if(any(isnan(light)) || any(isinf(light))) light = vec3(0.0);

	outLight = vec4(light, pictures + 1.0);
	outSurface = vec4(normal, hit.dist);
}
