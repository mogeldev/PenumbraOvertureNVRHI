// Interface shared by all vertex stages of the NVRHI backend.
//
// The engine still feeds the renderer with OpenGL conventions. Everything is
// rendered with row 0 at the bottom, just like an OpenGL framebuffer, so window
// coordinates, scissor rects and screen copies need no conversion. Only the
// final present pass flips the picture.

#extension GL_EXT_samplerless_texture_functions : require

layout(location = 0) in vec4 hplInPosition;
layout(location = 1) in vec4 hplInNormal;
layout(location = 2) in vec4 hplInColor;
layout(location = 3) in vec4 hplInTexCoord0;
layout(location = 4) in vec4 hplInTexCoord1;
layout(location = 5) in vec4 hplInTexCoord2;
layout(location = 6) in vec4 hplInTexCoord3;
layout(location = 7) in vec4 hplInTexCoord4;

layout(location = 0) out vec4 hplColor0;
layout(location = 1) out vec4 hplTex0;
layout(location = 2) out vec4 hplTex1;
layout(location = 3) out vec4 hplTexCoord0;
layout(location = 4) out vec4 hplTexCoord1;
layout(location = 5) out vec4 hplTexCoord2;
layout(location = 6) out vec4 hplTexCoord3;
// Read by the fixed function fragment stage only.
layout(location = 7) out vec4 hplFrontColorOut;
layout(location = 8) out vec4 hplFixedTexCoord[4];
// Light of the rays for particles
layout(location = 12) out vec3 hplLightOut;

// See RayParticles.frag
layout(set = 0, binding = 21) uniform texture2D hplParticleLight;

// Must match cVertexStateNVRHI.
layout(std140, set = 0, binding = 258) uniform hplVertexState
{
	mat4 modelViewProj;
	mat4 modelView;
	mat4 textureMatrix[4];
	vec4 clipPlane[6];
	vec4 currentColor;
	vec4 currentNormal;
	vec4 currentTexCoord[5];
	// x: bit per vertex attribute that has an array, y: bit per active clip plane,
	// z: 1 + first row in hplParticleLight or 0
	ivec4 masks;
} hplState;

#define HPL_ATTRIB(idx, array, current) (((hplState.masks.x >> (idx)) & 1) != 0 ? (array) : (current))

#define hplVertex		hplInPosition
#define hplNormal		HPL_ATTRIB(1, hplInNormal, hplState.currentNormal).xyz
#define hplColor		HPL_ATTRIB(2, hplInColor, hplState.currentColor)
#define hplMultiTexCoord0	HPL_ATTRIB(3, hplInTexCoord0, hplState.currentTexCoord[0])
#define hplMultiTexCoord1	HPL_ATTRIB(4, hplInTexCoord1, hplState.currentTexCoord[1])
#define hplMultiTexCoord2	HPL_ATTRIB(5, hplInTexCoord2, hplState.currentTexCoord[2])
#define hplMultiTexCoord3	HPL_ATTRIB(6, hplInTexCoord3, hplState.currentTexCoord[3])

vec4 hplFrontColor = vec4(1.0);

// Passes with different vertex programs are depth tested against each other.
invariant gl_Position;

void hplFinishVertex()
{
	hplFrontColorOut = clamp(hplFrontColor, 0.0, 1.0);
	hplLightOut = vec3(0.0);
	if(hplState.masks.z != 0)
	{
		int width = textureSize(hplParticleLight, 0).x;
		hplLightOut = texelFetch(hplParticleLight, ivec2(gl_VertexIndex % width, hplState.masks.z - 1 + gl_VertexIndex / width), 0).rgb;
	}

	// Row 0 is the bottom row and depth goes from 0 to w instead of -w to w.
	gl_Position.y = -gl_Position.y;
	gl_Position.z = (gl_Position.z + gl_Position.w) * 0.5;
}
