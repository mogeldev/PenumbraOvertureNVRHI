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
const float MAX_DARK_PICTURES = 64.0;
// In meters
const float AMBIENT_DISTANCE = 4.0;

/** The light of the last pictures */
float KnownLight(vec3 position, vec3 normal, out vec3 light)
{
	light = vec3(0.0);
	return effects.w == 0 ? 0.0 : FindLight(indirectLight, indirectSurface, lastCamera, position, normal, light);
}

#define BOUNCE_ONE_LAMP
#include "RayBounce.glsl"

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
		float dist;
		light += BouncedLight(start, direction, false, dist);
		// The ambient light of the level only comes from where there is room for it.
		if(look.x != 0.0) light += ToLinear(i.ambient.rgb) * smoothstep(0.0, AMBIENT_DISTANCE, dist);
	}
	light /= float(RAYS);

	////////////////////////////////
	// Light of the pictures before, at the place where the surface was
	vec3 last;
	float pictures = KnownLight(position, normal, last);
	pictures = min(min(pictures, MaxPictures(last, MAX_PICTURES, MAX_DARK_PICTURES) - 1.0), PictureLimit(position));
	if(pictures > 0.0) light = mix(last, light, 1.0 / (pictures + 1.0));
	// One broken value would stay forever.
	if(any(isnan(light)) || any(isinf(light))) light = vec3(0.0);

	outLight = vec4(light, pictures + 1.0);
	outSurface = vec4(normal, hit.dist);
}
