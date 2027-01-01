#version 460
#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_samplerless_texture_functions : require
#include "RayScene.glsl"

layout(location = 0) in vec2 presentUV;
layout(location = 0) out vec4 outColor;
layout(set = 2, binding = 4) uniform texture2D reconstructed;
layout(set = 2, binding = 5) uniform texture2D original;

// NGX reconstructs RGB only. Restore the coverage mask for exposure and for
// the unlit materials drawn by the normal renderer at display resolution.
void main()
{
	// Present.vert flips the vertical coordinate for presentation. Both
	// lighting buffers still use the renderer's native scanline order.
	vec2 uv = gl_FragCoord.xy / view.zw;
	ivec2 size = textureSize(original, 0);
	ivec2 base = ivec2(floor(uv * vec2(size) + jitter.xy - 0.5));
	float coverage = 0.0;
	for(int i=0; i<4; ++i)
		coverage += texelFetch(original, clamp(base + ivec2(i & 1, i >> 1), ivec2(0), size - 1), 0).a;
	if(coverage == 0.0) discard;
	if(coverage < 4.0)
	{
		Hit hit;
		if(!TraceVisible(camera.position.xyz, CameraRay(camera, uv), view.x, view.y, hit)) { discard; return; }
		if((instances[hit.instance].flags & INSTANCE_LIT) == 0) discard;
	}
	ivec2 pixel = ivec2(uv * vec2(textureSize(reconstructed, 0)));
	outColor = vec4(max(texelFetch(reconstructed, pixel, 0).rgb, vec3(0.0)), 1.0);
}
