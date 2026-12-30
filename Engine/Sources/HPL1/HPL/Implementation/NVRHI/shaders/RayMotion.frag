#version 460
#extension GL_GOOGLE_include_directive : enable
#include "RayScene.glsl"
#include "RayMotion.glsl"

// Depth and movement of all pixels for DLSS.

layout(location = 0) in vec2 uv;
layout(location = 0) out float outDepth;
layout(location = 1) out vec2 outMotion;

void main()
{
	float depth;
	FindMotion(gl_FragCoord.xy, outMotion, depth);
	// Like in a depth buffer, 0 at the near plane and 1 at the far plane
	outDepth = clamp(view.y / (view.y - view.x) * (1.0 - view.x / depth), 0.0, 1.0);
}
