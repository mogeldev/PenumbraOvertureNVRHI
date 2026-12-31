#version 460
#extension GL_GOOGLE_include_directive : enable
#include "RayScene.glsl"
#include "RayLights.glsl"
#include "RayIndirect.glsl"
#include "RaySurface.glsl"

// The solid objects with ambient light, all lights and shadows. Pixels without
// a lit object keep what the normal renderer has drawn.

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

vec3 PixelRay(vec2 pixel)
{
	return CameraRay(camera, (pixel - jitter.xy) / view.zw);
}

void main()
{
	vec3 ray = PixelRay(gl_FragCoord.xy);
	Hit hit;
	if(!TraceVisible(camera.position.xyz, ray, view.x, view.y, hit)) discard;
	Instance i = instances[hit.instance];
	if((i.flags & INSTANCE_LIT) == 0) discard;

	Surface surface = LoadSurface(hit, i, ray, PixelRay(gl_FragCoord.xy + vec2(1,0)), PixelRay(gl_FragCoord.xy + vec2(0,1)));
	vec3 position = surface.position, toEye = surface.toEye, normal = surface.normal;
	vec3 diffuse = surface.diffuse, specularColor = surface.specularColor;

	////////////////////////////////
	// Light
	const bool modern = look.x != 0.0;
	// The modern light has the ambient light in the indirect light.
	vec3 color = modern ? vec3(0.0) : diffuse * i.ambient.rgb;
	if(modern) diffuse = ToLinear(diffuse);
	vec2 pictureUv = (gl_FragCoord.xy - jitter.xy) / view.zw;
	if(effects.y != 0) color += diffuse * ReadLight(indirectLight, indirectSurface, pictureUv, position, surface.smoothNormal);
	if(mirror.x != 0.0 && GetRoughness(i) < 1.0)
		color += ReflectedPart(surface, i) * ReadLight(otherLight, otherSurface, pictureUv, position, surface.smoothNormal);

	vec3 shadowStart = position + surface.faceNormal * 0.002;
	// Interleaved gradient noise, the same in every picture so that nothing flickers
	float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
	// With anti aliasing every picture has a different pattern, together they are smooth.
	if(jitter.w != 0.0) noise = fract(noise + float(effects.z % 64u) * 0.618034);
	uint count = lightLists[i.lightList];
	for(uint n = 0; n < count; ++n)
	{
		Light light = lights[lightLists[i.lightList + 1 + n]];
		LightSample s;
		if(!SampleLight(light, position, s)) continue;

		vec3 toLight = normalize(s.toLight);
		float highlight = pow(clamp(dot(normalize(toLight + toEye), normal), 0.0, 1.0), 16.0);
		vec3 result;
		if(modern) result = (diffuse * ToLinear(s.diffuse) + ToLinear(specularColor * s.specular) * (highlight * 0.5)) *
							(max(dot(toLight, normal), 0.0) * LAMP_STRENGTH);
		else result = diffuse * s.diffuse * dot(toLight, normal) + specularColor * s.specular * highlight;
		if(all(lessThanEqual(result, vec3(0.0)))) continue;
		float visibility = LightVisibility(light, shadowStart, noise);
		if(visibility == 0.0) continue;

		// The normal renderer adds the lights in the picture, which has values from 0 to 1.
		color += (modern ? result : clamp(result, 0.0, 1.0)) * visibility;
	}
	outColor = vec4(color, 1.0);
}
