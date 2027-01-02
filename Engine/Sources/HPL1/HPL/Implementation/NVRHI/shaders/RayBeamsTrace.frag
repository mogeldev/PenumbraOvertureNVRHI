#version 460
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_samplerless_texture_functions : require
#include "RayScene.glsl"
#include "RayLights.glsl"

// Light that dust in the air sends to the camera, so the beams of lamps can be
// seen. A few points on the way of every pixel ask if a lamp shines on them, the
// pictures before take out the noise.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outLight;
layout(location = 1) out vec4 outDepth;

// rgb is the light, a is the number of pictures in it
layout(set = 2, binding = 4) uniform texture2D lastLight;
// x: depth of the surface behind the air, y: depth that most of the light comes from
layout(set = 2, binding = 5) uniform texture2D lastDepth;
// The surfaces of the indirect light, w is the depth or 0 for surfaces without light
layout(set = 2, binding = 6) uniform texture2D surfaces;

// Per light
const int SAMPLES = 4;
// Fewer than for the indirect light, the flashlight moves all the time.
const float MAX_PICTURES = 12.0;
// Point lights shine in all directions. With as much dust as the beams of spotlights they would fill
// whole rooms with haze.
const float POINT_PART = 0.12;
// The same for lamps in the hands of the player, the camera looks along their whole beam.
const float HAND_PART = 0.03;

/** The part of the ray that a light can reach, in meters. \param direction normalized */
bool FindPart(Light light, vec3 origin, vec3 direction, inout float start, inout float end)
{
	vec3 way = origin - light.position;
	float along = dot(way, direction), square = dot(way, way);
	float inside = light.range * light.range - (square - along * along);
	if(inside <= 0.0) return false;
	start = max(start, -along - sqrt(inside));
	end = min(end, -along + sqrt(inside));
	if(start >= end) return false;
	if((light.flags & LIGHT_SPOT) == 0) return true;

	// The cone around the projection map: a*t*t + 2*b*t + c >= 0, but only in front of the light
	float cos2 = light.cosMaxAngle * light.cosMaxAngle;
	float forward = dot(direction, light.direction), ahead = dot(way, light.direction);
	float a = forward * forward - cos2;
	float b = ahead * forward - cos2 * along;
	float c = ahead * ahead - cos2 * square;
	if(abs(a) < 1e-5) a = a < 0.0 ? -1e-5 : 1e-5;
	float root = b * b - a * c;
	if(a < 0.0)
	{
		// Through the cone from one side to the other
		if(root <= 0.0) return false;
		root = sqrt(root);
		float enter = (-b + root) / a, leave = (-b - root) / a;
		if(ahead + forward * 0.5 * (enter + leave) <= 0.0) return false;
		start = max(start, enter);
		end = min(end, leave);
	}
	else
	{
		root = sqrt(max(root, 0.0));
		if(forward > 0.0) start = max(start, (-b + root) / a);
		else end = min(end, (-b - root) / a);
	}
	return start < end;
}

/** Dust sends most of the light on in about the same direction. 1 is the average of all directions. */
float Phase(float cosAngle)
{
	const float g = 0.45;
	return (1.0 - g * g) / pow(1.0 + g * g - 2.0 * g * cosAngle, 1.5);
}

/** The light of the last pictures. \return the number of pictures in it */
float FindLast(vec3 position, vec3 surface, out vec3 light)
{
	light = vec3(0.0);
	if(beams.z == 0.0) return 0.0;
	vec3 way = position - lastCamera.position.xyz;
	float depth = -dot(way, lastCamera.back.xyz);
	if(depth <= 0.0) return 0.0;
	float surfaceDepth = -dot(surface - lastCamera.position.xyz, lastCamera.back.xyz);

	vec2 p = vec2(dot(way, lastCamera.right.xyz), dot(way, lastCamera.up.xyz)) / depth;
	p = ((p * lastCamera.projection.xy - lastCamera.projection.zw) * 0.5 + 0.5) * vec2(indirectSize.xy) - 0.5;
	ivec2 base = ivec2(floor(p));
	vec2 f = p - vec2(base);
	vec4 sum = vec4(0.0);
	float weight = 0.0;
	for(int k = 0; k < 4; ++k)
	{
		ivec2 o = ivec2(k & 1, k >> 1), pixel = base + o;
		if(any(lessThan(pixel, ivec2(0))) || any(greaterThanEqual(pixel, ivec2(indirectSize.xy)))) continue;
		// Behind something that has moved there is more or less air.
		if(abs(texelFetch(lastDepth, pixel, 0).x - surfaceDepth) > 0.2 * surfaceDepth) continue;
		vec2 b = mix(1.0 - f, f, vec2(o));
		sum += texelFetch(lastLight, pixel, 0) * (b.x * b.y);
		weight += b.x * b.y;
	}
	if(weight <= 0.01) return 0.0;
	light = sum.rgb / weight;
	return sum.a / weight;
}

/** PictureLimit for the whole way, the light of a lamp that is off now can come from any part of it. */
float WayLimit(vec3 origin, vec3 direction, float end, vec3 position)
{
	float limit = PictureLimit(position);
	for(uint n = 0; n < counts.x; ++n)
	{
		vec3 light = changedLights[n].xyz;
		vec3 nearest = origin + direction * clamp(dot(light - origin, direction), 0.0, end);
		if(distance(nearest, light) < changedLights[n].w) limit = min(limit, PictureLimit(nearest));
	}
	return limit;
}

void main()
{
	vec3 origin = camera.position.xyz;
	vec3 ray = CameraRay(camera, gl_FragCoord.xy / vec2(indirectSize.xy));
	float surface = texelFetch(surfaces, ivec2(gl_FragCoord.xy), 0).w;
	if(surface <= 0.0)
	{
		Hit hit;
		surface = TraceVisible(origin, ray, view.x, view.y, hit) ? hit.dist : view.y;
	}

	// Meters for one unit of depth
	float scale = length(ray);
	vec3 direction = ray / scale;
	// Neighbour pixels and pictures use different points.
	float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
	noise = fract(noise + float(effects.z % 64u) * 0.618034);

	vec3 light = vec3(0.0);
	float depths = 0.0, weights = 0.0;
	// Only lights with shadows that reach something the camera sees, see CollectBeamLights.
	uint count = lightLists[particles.w];
	for(uint k = 0; k < count; ++k)
	{
		uint n = lightLists[particles.w + 1 + k];
		Light l = lights[n];
		float start = 0.0, end = surface * scale;
		if(!FindPart(l, origin, direction, start, end)) continue;

		float strength = (l.flags & LIGHT_SPOT) != 0 ? 1.0 : POINT_PART;
		strength *= mix(HAND_PART, 1.0, smoothstep(1.0, 3.0, distance(l.position, origin)));
		float size = (end - start) / float(SAMPLES), offset = fract(noise + float(n) * 0.381966);
		for(int p = 0; p < SAMPLES; ++p)
		{
			float dist = start + (float(p) + offset) * size;
			vec3 position = origin + direction * dist;
			LightSample s;
			if(!SampleLight(l, position, s)) continue;
			float part = fog.w != 0.0 ? FogPart(0.0, dist / scale) : 1.0;
			vec3 c = ToLinear(s.diffuse) * (Phase(-dot(normalize(s.toLight), direction)) * size * part * strength);
			float brightness = dot(c, vec3(0.2126, 0.7152, 0.0722));
			if(brightness < 0.0001 || TraceHoleShadow(position, l.position)) continue;
			light += c;
			depths += brightness * dist / scale;
			weights += brightness;
		}
	}
	light *= LAMP_STRENGTH * beams.x;

	float depth = weights > 0.0 ? depths / weights : surface;
	vec3 position = origin + ray * depth;
	vec3 last;
	float pictures = min(min(FindLast(position, origin + ray * surface, last), MAX_PICTURES - 1.0),
							WayLimit(origin, direction, surface * scale, position));
	if(pictures > 0.0) light = mix(last, light, 1.0 / (pictures + 1.0));
	// One broken value would stay forever.
	if(any(isnan(light)) || any(isinf(light))) light = vec3(0.0);

	outLight = vec4(light, pictures + 1.0);
	outDepth = vec4(surface, depth, 0.0, 0.0);
}
