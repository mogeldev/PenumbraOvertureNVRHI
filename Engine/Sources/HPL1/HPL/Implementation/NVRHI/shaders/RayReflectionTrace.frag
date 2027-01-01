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
#include "RayReflection.glsl"

vec3 PixelRay(vec2 pixel)
{
	return CameraRay(camera, pixel / vec2(indirectSize.xy));
}

// How much brighter than its surroundings a new sample may be
const float FIREFLY_LIMIT = 3.0;

float Brightness(vec3 c)
{
	return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

/** The brightest reflection of the same surface around the point in the last picture, 0 if there is none */
float LastMaximum(vec3 position, vec3 normal)
{
	vec3 way = position - lastCamera.position.xyz;
	float depth = -dot(way, lastCamera.back.xyz);
	if(depth <= 0.0) return 0.0;
	vec2 p = vec2(dot(way, lastCamera.right.xyz), dot(way, lastCamera.up.xyz)) / depth;
	ivec2 base = ivec2(floor(((p * lastCamera.projection.xy - lastCamera.projection.zw) * 0.5 + 0.5) * vec2(indirectSize.xy)));
	float result = 0.0;
	for(int y = -1; y <= 1; ++y)
	{
		for(int x = -1; x <= 1; ++x)
		{
			ivec2 q = base + ivec2(x, y);
			if(SurfaceWeight(indirectSurface, lastCamera, q, position, normal) < 0.3) continue;
			result = max(result, Brightness(texelFetch(indirectLight, q, 0).rgb));
		}
	}
	return result;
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

	float dist;
	vec2 samplePoint = ReflectionSample();
	vec3 light = TraceReflection(s, roughness, samplePoint, dist);
	if((i.flags & INSTANCE_METAL) != 0)
		light = 0.5 * (light + TraceReflection(s, roughness, fract(samplePoint + 0.5), dist));

	vec3 last;
	float pictures = mirror.y == 0.0 ? 0.0 :
			min(FindLight(indirectLight, indirectSurface, lastCamera, s.position, s.smoothNormal, last), MAX_PICTURES - 1.0);
	pictures = min(pictures, PictureLimit(s.position));
	if(pictures > 0.0)
	{
		// A rare ray that finds a lamp or a lit wall can be hundreds of times brighter
		// than the rest of the lobe. It would stay as a spot for many pictures. Light
		// that is really there shows up in the pixels around it, too.
		vec3 around = effects.y == 0 ? vec3(0.0) : texelFetch(otherLight, ivec2(gl_FragCoord.xy), 0).rgb;
		float limit = FIREFLY_LIMIT * max(LastMaximum(s.position, s.smoothNormal), max(Brightness(around), 1e-4));
		float brightness = Brightness(light);
		if(brightness > limit) light *= limit / brightness;
		light = mix(last, light, 1.0 / (pictures + 1.0));
	}
	// One broken value would stay forever.
	if(any(isnan(light)) || any(isinf(light))) light = vec3(0.0);

	outLight = vec4(light, pictures + 1.0);
	outSurface = vec4(s.smoothNormal, hit.dist);
}
