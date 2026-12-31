#version 460
#extension GL_GOOGLE_include_directive : enable
#include "RayLighting.glsl"
#include "RayMotion.glsl"

// Generate all guides from the same jittered hit as the HDR color. Keep the
// specular sample unfiltered: its distance belongs to this ray alone.
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;
layout(location = 1) out float outDepth;
layout(location = 2) out vec2 outMotion;
layout(location = 3) out vec4 outNormalRoughness;
layout(location = 4) out vec4 outDiffuse;
layout(location = 5) out vec4 outSpecular;
layout(location = 6) out float outHitDistance;

float KnownLight(vec3 position, vec3 normal, out vec3 light)
{
	return FindLight(indirectLight, indirectSurface, camera, position, normal, light);
}

#include "RayBounce.glsl"
#include "RayReflection.glsl"

void main()
{
	vec3 ray = PixelRay(gl_FragCoord.xy);
	vec2 now = (gl_FragCoord.xy - jitter.xy) / view.zw;
	outColor = outDiffuse = outSpecular = vec4(0.0);
	outDepth = 1.0;
	outNormalRoughness = vec4(0,0,1,1);
	outHitDistance = 0.0;
	Hit hit;
	if(!TraceVisible(camera.position.xyz, ray, view.x, view.y, hit))
	{
		ProjectMotion(ray * view.y, now, outMotion);
		return;
	}
	Instance i = instances[hit.instance];
	outDepth = HardwareDepth(hit.dist);
	vec3 position = camera.position.xyz + ray * hit.dist;
	ProjectMotion(PreviousPosition(i, hit, position) - lastCamera.position.xyz, now, outMotion);
	if((i.flags & INSTANCE_LIT) == 0) return;

	Surface s = LoadSurface(hit, i, ray, PixelRay(gl_FragCoord.xy + vec2(1,0)), PixelRay(gl_FragCoord.xy + vec2(0,1)));
	float roughness = GetRoughness(i);
	outNormalRoughness = vec4(normalize(s.normal), roughness);
	outDiffuse = vec4(ToLinear(s.diffuse), 1.0);
	vec3 reflection = vec3(0.0);
	if(mirror.x != 0.0 && roughness < 1.0)
	{
		outSpecular = vec4(ReflectedPart(s, i), 1.0);
		reflection = outSpecular.rgb * TraceReflection(s, roughness, ReflectionSample(), outHitDistance);
	}
	outColor = vec4(ShadeSurface(s, i, reflection), 1.0);
}
