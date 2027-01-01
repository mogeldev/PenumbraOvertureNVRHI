#version 460
#extension GL_GOOGLE_include_directive : enable
#include "RayLighting.glsl"

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

void main()
{
	vec3 ray = PixelRay(gl_FragCoord.xy);
	Hit hit;
	// The GPU can run on after a discard, and without a hit it would read from undefined addresses.
	if(!TraceVisible(camera.position.xyz, ray, view.x, view.y, hit)) { discard; return; }
	Instance i = instances[hit.instance];
	if((i.flags & INSTANCE_LIT) == 0) { discard; return; }

	Surface s = LoadSurface(hit, i, ray, PixelRay(gl_FragCoord.xy + vec2(1,0)), PixelRay(gl_FragCoord.xy + vec2(0,1)));
	vec3 reflection = vec3(0.0);
	if(mirror.x != 0.0 && GetRoughness(i) < 1.0)
		reflection = ReflectedPart(s, i) * ReadLight(otherLight, otherSurface, (gl_FragCoord.xy - jitter.xy) / view.zw, s.position, s.smoothNormal);
	// The normal picture keeps its own alpha, and RayBeams.frag needs the depth.
	outColor = vec4(ShadeSurface(s, i, reflection), hit.dist);
}
