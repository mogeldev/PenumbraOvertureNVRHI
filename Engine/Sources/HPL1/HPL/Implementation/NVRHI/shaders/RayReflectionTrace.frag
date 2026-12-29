#version 460
#extension GL_GOOGLE_include_directive : enable
#include "RayScene.glsl"
#include "RayLights.glsl"
#include "RayIndirect.glsl"
#include "RaySurface.glsl"

// What shiny surfaces reflect. Rough ones spread the rays, so the pictures are
// added up like the indirect light.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outLight;
layout(location = 1) out vec4 outSurface;

const float MAX_PICTURES = 16.0;

/** The indirect light of the current picture */
float KnownLight(vec3 position, vec3 normal, out vec3 light)
{
	light = vec3(0.0);
	return effects.y == 0 ? 0.0 : FindLight(otherLight, otherSurface, camera, position, normal, light);
}

#include "RayBounce.glsl"

vec3 PixelRay(vec2 pixel)
{
	return CameraRay(camera, pixel / vec2(indirectSize.xy));
}

void main()
{
	outLight = vec4(0.0);
	outSurface = vec4(0.0);

	vec3 ray = PixelRay(gl_FragCoord.xy);
	Hit hit;
	if(!TraceVisible(camera.position.xyz, ray, view.x, view.y, hit)) return;
	Instance i = instances[hit.instance];
	float roughness = GetRoughness(i);
	if((i.flags & INSTANCE_LIT) == 0 || roughness >= 1.0) return;
	Surface s = LoadSurface(hit, i, ray, PixelRay(gl_FragCoord.xy + vec2(1,0)), PixelRay(gl_FragCoord.xy + vec2(0,1)));

	uvec2 pixel = uvec2(gl_FragCoord.xy);
	seed = (pixel.x * 1973u + pixel.y * 9277u + effects.z * 26699u) | 1u;
	Random();

	////////////////////////////////
	// Small mirrors in the surface that point in different directions
	vec3 u = normalize(cross(s.normal, abs(s.normal.y) < 0.9 ? vec3(0,1,0) : vec3(1,0,0)));
	vec3 v = cross(normalize(s.normal), u);
	float a = roughness * roughness, r = Random(), angle = Random() * 6.2831853;
	float up = sqrt((1.0 - r) / (1.0 + (a * a - 1.0) * r)), side = sqrt(max(1.0 - up * up, 0.0));
	vec3 small = (u * cos(angle) + v * sin(angle)) * side + normalize(s.normal) * up;
	vec3 direction = reflect(normalize(ray), small);
	float under = dot(direction, s.faceNormal);
	if(under < 0.0) direction -= s.faceNormal * (2.0 * under);

	float dist;
	vec3 light = BouncedLight(s.position + s.faceNormal * 0.002, direction, true, dist);

	vec3 last;
	float pictures = mirror.y == 0.0 ? 0.0 :
			min(FindLight(indirectLight, indirectSurface, lastCamera, s.position, s.smoothNormal, last), MAX_PICTURES - 1.0);
	if(pictures > 0.0) light = mix(last, light, 1.0 / (pictures + 1.0));
	// One broken value would stay forever.
	if(any(isnan(light)) || any(isinf(light))) light = vec3(0.0);

	outLight = vec4(light, pictures + 1.0);
	outSurface = vec4(s.smoothNormal, hit.dist);
}
