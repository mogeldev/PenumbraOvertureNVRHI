#version 450
#extension GL_GOOGLE_include_directive : enable
#include "FragmentCommon.glsl"

// Texture environment of the OpenGL fixed function pipeline (GL_COMBINE).
// The numbers are the values of eTextureFunc, eTextureSource and eTextureOp.

layout(location = 7) in vec4 hplFrontColorIn;
layout(location = 8) in vec4 hplFixedTexCoord[4];

layout(set = 0, binding = 0) uniform texture2D hplTex2D_0;
layout(set = 0, binding = 1) uniform texture2D hplTex2D_1;
layout(set = 0, binding = 2) uniform texture2D hplTex2D_2;
layout(set = 0, binding = 3) uniform texture2D hplTex2D_3;
layout(set = 0, binding = 8) uniform textureCube hplTexCube_0;
layout(set = 0, binding = 9) uniform textureCube hplTexCube_1;
layout(set = 0, binding = 10) uniform textureCube hplTexCube_2;
layout(set = 0, binding = 11) uniform textureCube hplTexCube_3;
layout(set = 0, binding = 16) uniform texture3D hplTex3D_0;
layout(set = 0, binding = 17) uniform texture3D hplTex3D_1;
layout(set = 0, binding = 18) uniform texture3D hplTex3D_2;
layout(set = 0, binding = 19) uniform texture3D hplTex3D_3;
layout(set = 0, binding = 128) uniform sampler hplSampler0;
layout(set = 0, binding = 129) uniform sampler hplSampler1;
layout(set = 0, binding = 130) uniform sampler hplSampler2;
layout(set = 0, binding = 131) uniform sampler hplSampler3;

#define SAMPLE_UNIT(result, unit, flat2D, cube, volume, samp) \
{ \
	int type = hplState.unitType[unit]; \
	vec3 tc = hplFixedTexCoord[unit].xyz / hplFixedTexCoord[unit].w; \
	if(type == 1) result = texture(sampler2D(flat2D, samp), tc.xy); \
	else if(type == 2) result = texture(sampler2D(flat2D, samp), vec2(tc.x, 0.5)); \
	else if(type == 3) result = texture(sampler2D(flat2D, samp), tc.xy / vec2(textureSize(sampler2D(flat2D, samp), 0))); \
	else if(type == 4) result = texture(samplerCube(cube, samp), tc); \
	else if(type == 5) result = texture(sampler3D(volume, samp), tc); \
}

int Env(int unit, int param) { return hplState.textureEnv[unit * 4 + param / 4][param % 4]; }

vec4 Source(int unit, int source, vec4 tex, vec4 previous)
{
	switch(source)
	{
	case 0: return tex;
	case 1: return hplState.textureEnvColor[unit];
	case 2: return hplFrontColorIn;
	}
	return previous;
}

vec3 ColorArg(int unit, int arg, vec4 tex, vec4 previous)
{
	vec4 c = Source(unit, Env(unit, 2 + arg), tex, previous);
	switch(Env(unit, 8 + arg))
	{
	case 0: return c.rgb;
	case 1: return 1.0 - c.rgb;
	case 2: return c.aaa;
	}
	return 1.0 - c.aaa;
}

float AlphaArg(int unit, int arg, vec4 tex, vec4 previous)
{
	float a = Source(unit, Env(unit, 5 + arg), tex, previous).a;
	int op = Env(unit, 11 + arg);
	return (op == 1 || op == 3) ? 1.0 - a : a;
}

vec4 Combine(int unit, vec4 tex, vec4 previous)
{
	vec4 result;

	vec3 c0 = ColorArg(unit, 0, tex, previous);
	vec3 c1 = ColorArg(unit, 1, tex, previous);
	int colorFunc = Env(unit, 0);
	float dot3 = 4.0 * dot(c0 - 0.5, c1 - 0.5);
	switch(colorFunc)
	{
	case 0: result.rgb = c0 * c1; break;
	case 1: result.rgb = c0; break;
	case 2: result.rgb = c0 + c1; break;
	case 3: result.rgb = c0 - c1; break;
	case 4: result.rgb = c0 + c1 - 0.5; break;
	case 5: result.rgb = mix(c1, c0, ColorArg(unit, 2, tex, previous)); break;
	default: result.rgb = vec3(dot3); break;
	}
	result.rgb *= float(Env(unit, 14));

	if(colorFunc == 7)
	{
		// GL_DOT3_RGBA replaces the alpha combiner.
		result.a = dot3 * float(Env(unit, 14));
	}
	else
	{
		float a0 = AlphaArg(unit, 0, tex, previous);
		float a1 = AlphaArg(unit, 1, tex, previous);
		switch(Env(unit, 1))
		{
		case 1: result.a = a0; break;
		case 2: result.a = a0 + a1; break;
		case 3: result.a = a0 - a1; break;
		case 4: result.a = a0 + a1 - 0.5; break;
		case 5: result.a = mix(a1, a0, AlphaArg(unit, 2, tex, previous)); break;
		default: result.a = a0 * a1; break;
		}
		result.a *= float(Env(unit, 15));
	}
	return clamp(result, 0.0, 1.0);
}

void main()
{
	vec4 color = hplFrontColorIn;
	vec4 tex = vec4(0.0);

	if(hplState.unitType[0] != 0) { SAMPLE_UNIT(tex, 0, hplTex2D_0, hplTexCube_0, hplTex3D_0, hplSampler0) color = Combine(0, tex, color); }
	if(hplState.unitType[1] != 0) { SAMPLE_UNIT(tex, 1, hplTex2D_1, hplTexCube_1, hplTex3D_1, hplSampler1) color = Combine(1, tex, color); }
	if(hplState.unitType[2] != 0) { SAMPLE_UNIT(tex, 2, hplTex2D_2, hplTexCube_2, hplTex3D_2, hplSampler2) color = Combine(2, tex, color); }
	if(hplState.unitType[3] != 0) { SAMPLE_UNIT(tex, 3, hplTex2D_3, hplTexCube_3, hplTex3D_3, hplSampler3) color = Combine(3, tex, color); }

	hplFragColor = color;
	hplFinishFragment();
}
