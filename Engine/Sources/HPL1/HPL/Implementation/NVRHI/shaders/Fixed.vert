#version 450
#extension GL_GOOGLE_include_directive : enable
#include "VertexCommon.glsl"

// Vertex part of the OpenGL fixed function pipeline. Also used when a fragment
// program is active on its own.

out float gl_ClipDistance[6];

void main()
{
	gl_Position = hplState.modelViewProj * hplVertex;

	vec4 eyePos = hplState.modelView * hplVertex;
	for(int i = 0; i < 6; ++i)
		gl_ClipDistance[i] = ((hplState.masks.y >> i) & 1) != 0 ? dot(hplState.clipPlane[i], eyePos) : 1.0;

	hplFrontColor = hplColor;
	hplColor0 = hplColor;

	hplTexCoord0 = hplMultiTexCoord0;
	hplTexCoord1 = hplMultiTexCoord1;
	hplTexCoord2 = hplMultiTexCoord2;
	hplTexCoord3 = hplMultiTexCoord3;
	hplTex0 = hplMultiTexCoord0;
	hplTex1 = hplMultiTexCoord1;

	hplFixedTexCoord[0] = hplState.textureMatrix[0] * hplMultiTexCoord0;
	hplFixedTexCoord[1] = hplState.textureMatrix[1] * hplMultiTexCoord1;
	hplFixedTexCoord[2] = hplState.textureMatrix[2] * hplMultiTexCoord2;
	hplFixedTexCoord[3] = hplState.textureMatrix[3] * hplMultiTexCoord3;

	hplFinishVertex();
}
