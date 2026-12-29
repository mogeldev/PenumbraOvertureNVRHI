// Interface shared by all fragment stages of the NVRHI backend.

layout(location = 0) out vec4 hplOutColor;

// Must match cFragmentStateNVRHI.
layout(std140, set = 0, binding = 259) uniform hplFragmentState
{
	// Texture environment per unit, indexed by eTextureParam
	ivec4 textureEnv[16];
	vec4 textureEnvColor[4];
	// 0: off, 1: 2D, 2: 1D, 3: rectangle, 4: cube map, 5: 3D
	ivec4 unitType;
	// x: eAlphaTestFunc
	ivec4 alphaFunc;
	// x: alpha test reference
	vec4 alphaRef;
} hplState;

// Specialized, so that passes without alpha test keep the early depth test.
layout(constant_id = 0) const bool hplAlphaTest = false;

vec4 hplFragColor = vec4(0.0);

// 1D and rectangle textures are plain 2D textures in Vulkan.
#define hplTexture1D(s, x)		texture(s, vec2(x, 0.5))
#define hplTexture2D(s, uv)		texture(s, uv)
#define hplTexture2DProj(s, uv)		textureProj(s, uv)
#define hplTexture2DRect(s, uv)		texture(s, (uv) / vec2(textureSize(s, 0)))
#define hplTextureCube(s, dir)		texture(s, dir)

void hplFinishFragment()
{
	if(hplAlphaTest)
	{
		float a = clamp(hplFragColor.a, 0.0, 1.0);
		float r = hplState.alphaRef.x;
		bool pass = true;
		switch(hplState.alphaFunc.x)
		{
		case 0: pass = false; break;
		case 1: pass = a < r; break;
		case 2: pass = a <= r; break;
		case 3: pass = a > r; break;
		case 4: pass = a >= r; break;
		case 5: pass = a == r; break;
		case 6: pass = a != r; break;
		}
		if(!pass) discard;
	}
	hplOutColor = hplFragColor;
}
