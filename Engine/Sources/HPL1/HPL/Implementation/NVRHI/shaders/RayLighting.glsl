#include "RayScene.glsl"
#include "RayLights.glsl"
#include "RayIndirect.glsl"
#include "RaySurface.glsl"

vec3 PixelRay(vec2 pixel)
{
	return CameraRay(camera, (pixel - jitter.xy) / view.zw);
}

vec3 ShadeSurface(Surface surface, Instance i, vec3 reflection)
{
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
	color += reflection;

	vec3 shadowStart = position + surface.faceNormal * 0.002;
	// Interleaved gradient noise, the same in every picture so that nothing flickers
	float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
	int points = 16, firstPoints = 4;
	// With anti aliasing every picture has a different pattern. Together they are smooth, so each of them
	// needs fewer rays.
	if(jitter.w != 0.0)
	{
		noise = fract(noise + float(effects.z % 64u) * 0.618034);
		points = 8;
		firstPoints = 2;
	}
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
		float visibility = LightVisibility(light, shadowStart, noise, points, firstPoints);
		if(visibility == 0.0) continue;

		// The normal renderer adds the lights in the picture, which has values from 0 to 1.
		color += (modern ? result : clamp(result, 0.0, 1.0)) * visibility;
	}
	return color;
}
