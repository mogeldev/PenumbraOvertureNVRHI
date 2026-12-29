/*
 * Copyright (C) 2006-2010 - Frictional Games
 *
 * This file is part of HPL1 Engine.
 *
 * HPL1 Engine is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * HPL1 Engine is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with HPL1 Engine.  If not, see <http://www.gnu.org/licenses/>.
 */
#include "Graphics/Material_Fallback01_BaseLight.h"
#include "Graphics/Renderer2D.h"
#include "Scene/Light.h"
#include "Scene/Camera.h"
#include "Resources/GpuProgramManager.h"
#include "Resources/TextureManager.h"
#include "Graphics/GPUProgram.h"
#include "Math/Math.h"
#include "System/String.h"
#include "Scene/Light3DSpot.h"

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// FRAGMENT PROGRAMS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cGLState_Diffuse::cGLState_Diffuse()
		: iGLStateProgram("Internal_Diffuse")
	{
	}

	void cGLState_Diffuse::Bind()
	{
		mpLowGfx->SetActiveTextureUnit(0);
		mpLowGfx->SetTextureEnv(eTextureParam_ColorFunc,eTextureFunc_Dot3RGBA);
		mpLowGfx->SetTextureEnv(eTextureParam_ColorSource1,eTextureSource_Constant);
		mpLowGfx->SetTextureConstantColor(cColor(0.5f,0.5f,1,0));
	}

	void cGLState_Diffuse::UnBind()
	{
		mpLowGfx->SetActiveTextureUnit(0);
		mpLowGfx->SetTextureEnv(eTextureParam_ColorFunc,eTextureFunc_Modulate);
		mpLowGfx->SetTextureEnv(eTextureParam_ColorSource1,eTextureSource_Previous);
	}

	//-----------------------------------------------------------------------

	cGLState_Bump::cGLState_Bump()
		: iGLStateProgram("Internal_Bump")
	{
	}

	void cGLState_Bump::Bind()
	{
		mpLowGfx->SetActiveTextureUnit(0);
		mpLowGfx->SetTextureEnv(eTextureParam_ColorFunc,eTextureFunc_Replace);
		mpLowGfx->SetActiveTextureUnit(1);
		mpLowGfx->SetTextureEnv(eTextureParam_ColorFunc,eTextureFunc_Dot3RGBA);
		mpLowGfx->SetActiveTextureUnit(2);
		mpLowGfx->SetTextureEnv(eTextureParam_AlphaFunc,eTextureFunc_Modulate);
	}

	void cGLState_Bump::UnBind()
	{
		mpLowGfx->SetActiveTextureUnit(0);
		mpLowGfx->SetTextureEnv(eTextureParam_ColorFunc,eTextureFunc_Modulate);
		mpLowGfx->SetActiveTextureUnit(1);
		mpLowGfx->SetTextureEnv(eTextureParam_ColorFunc,eTextureFunc_Modulate);
		mpLowGfx->SetActiveTextureUnit(2);
		mpLowGfx->SetTextureEnv(eTextureParam_AlphaFunc,eTextureFunc_Modulate);
	}

	//-----------------------------------------------------------------------

	cGLState_Spot::cGLState_Spot()
		: iGLStateProgram("Internal_Spot")
	{
	}

	void cGLState_Spot::Bind()
	{
	}

	void cGLState_Spot::UnBind()
	{
	}

	//-----------------------------------------------------------------------

	static cGLState_Diffuse gDiffuseGLState;
	static cGLState_Bump gBumpGLState;
	static cGLState_Spot gSpotGLState;

	//-----------------------------------------------------------------------

	iMaterial_Fallback01_BaseLight::iMaterial_Fallback01_BaseLight(
		bool abNormalMap, bool abSpecular,
		const tString& asName,iLowLevelGraphics* apLowLevelGraphics,
		cImageManager* apImageManager, cTextureManager *apTextureManager,
		cRenderer2D* apRenderer, cGpuProgramManager* apProgramManager,
		eMaterialPicture aPicture, cRenderer3D *apRenderer3D)
		: iMaterial(asName,apLowLevelGraphics,apImageManager,apTextureManager,apRenderer,apProgramManager,
					aPicture,apRenderer3D)
	{
		gDiffuseGLState.SetUp(mpLowLevelGraphics);
		gBumpGLState.SetUp(mpLowLevelGraphics);
		gSpotGLState.SetUp(mpLowLevelGraphics);

		mbUseNormalMap = abNormalMap;
		mbUseSpecular = abSpecular;

		mbIsTransperant = false;
		mbIsGlowing= false;
		mbUsesLights = true;

		tString asLightVertexProgram1 = "Fallback01_Diffuse_Light_p1_vp.cg";
		tString asLightVertexProgram2 = "Fallback01_Diffuse_Light_p2_vp.cg";

		tString asLightSpotVertexProgram1 = "Fallback01_Diffuse_Light_p1_vp.cg";
		tString asLightSpotVertexProgram2 = "Fallback01_Diffuse_Light_Spot_p2_vp.cg";

		for(int i=0; i<eBaseLightProgram_LastEnum; i++) {
			mvVtxPrograms[i] =NULL;
			mvFragPrograms[i] =NULL;
		}

		///////////////////////////////////////////
		//Load the light pass vertex program
		//Point
		mvVtxPrograms[eBaseLightProgram_Point1] = mpProgramManager->CreateProgram(asLightVertexProgram1,
													"main", eGpuProgramType_Vertex);
		mvVtxPrograms[eBaseLightProgram_Point2] = mpProgramManager->CreateProgram(asLightVertexProgram2,
													"main", eGpuProgramType_Vertex);
		mvVtxPrograms[eBaseLightProgram_Spot1] = mpProgramManager->CreateProgram(asLightSpotVertexProgram1,
													"main", eGpuProgramType_Vertex);
		mvVtxPrograms[eBaseLightProgram_Spot2] = mpProgramManager->CreateProgram(asLightSpotVertexProgram2,
													"main", eGpuProgramType_Vertex);

		///////////////////////////////////////////
		//Load the light pass fragment program
		//Point
		//mvFragPrograms[eBaseLightProgram_Point1] = mpProgramManager->CreateProgram("_Test_Diffuse_Light_fp.cg",
		//											"main",	eGpuProgramType_Fragment);
		if(mbUseNormalMap)
		{
			iGpuProgram *pBuiltinProgram = mpLowLevelGraphics->GetBuiltinFragmentProgram(eBuiltinFragmentProgram_Bump);
			if(pBuiltinProgram)
			{
				mvFragPrograms[eBaseLightProgram_Point1] = pBuiltinProgram;
				mvFragPrograms[eBaseLightProgram_Spot1] =  pBuiltinProgram;

				mvFragPrograms[eBaseLightProgram_Spot2] =  mpLowLevelGraphics->GetBuiltinFragmentProgram(eBuiltinFragmentProgram_Spot);
			}
			else
			{
				mvFragPrograms[eBaseLightProgram_Point1] = &gBumpGLState;
				mvFragPrograms[eBaseLightProgram_Spot1] =  &gBumpGLState;

				mvFragPrograms[eBaseLightProgram_Spot2] =  NULL;//hplNew( cGLState_Spot,(mpLowLevelGraphics) );
			}

			//mvFragPrograms[eBaseLightProgram_Spot2] =  hplNew( cGLState_Spot,(mpLowLevelGraphics) );
			//mvFragPrograms[eBaseLightProgram_Spot2] = mpProgramManager->CreateProgram(
			//											"_Test_Diffuse_Light_fp.cg",
			//											"main", eGpuProgramType_Fragment);
		}
		else
		{
			iGpuProgram *pBuiltinProgram = mpLowLevelGraphics->GetBuiltinFragmentProgram(eBuiltinFragmentProgram_Diffuse);
			if(pBuiltinProgram)
			{
				mvFragPrograms[eBaseLightProgram_Point1] = pBuiltinProgram;
				mvFragPrograms[eBaseLightProgram_Spot1] =  pBuiltinProgram;

				mvFragPrograms[eBaseLightProgram_Spot2] =  mpLowLevelGraphics->GetBuiltinFragmentProgram(eBuiltinFragmentProgram_Spot);
			}
			else
			{
				mvFragPrograms[eBaseLightProgram_Point1] = &gDiffuseGLState;
				mvFragPrograms[eBaseLightProgram_Spot1] =  &gDiffuseGLState;

				mvFragPrograms[eBaseLightProgram_Spot2] =  NULL;//hplNew( cGLState_Spot, (mpLowLevelGraphics) );
			}

			//mvFragPrograms[eBaseLightProgram_Spot2] = mpProgramManager->CreateProgram(
			//											"_Test_Diffuse_Light_fp.cg",
			//											"main", eGpuProgramType_Fragment);
		}

		///////////////////////////////////////////
		//Load the Z pass vertex program
		iGpuProgram *pVtxProg = mpProgramManager->CreateProgram("Diffuse_Color_vp.cg","main",eGpuProgramType_Vertex);
		SetProgram(pVtxProg,eGpuProgramType_Vertex,1);

		mpNormalizationMap = mpTextureManager->CreateCubeMap("Normalization", false);
		mpNormalizationMap->SetWrapS(eTextureWrap_ClampToEdge);
		mpNormalizationMap->SetWrapT(eTextureWrap_ClampToEdge);

		mpSpotNegativeRejectMap = mpTextureManager->Create1D("core_spot_negative_reject",false);
		if(mpSpotNegativeRejectMap)
		{
			mpSpotNegativeRejectMap->SetWrapS(eTextureWrap_ClampToEdge);
			mpSpotNegativeRejectMap->SetWrapT(eTextureWrap_ClampToEdge);
		}
	}

	//-----------------------------------------------------------------------

	iMaterial_Fallback01_BaseLight::~iMaterial_Fallback01_BaseLight()
	{
		if(mpNormalizationMap) mpTextureManager->Destroy(mpNormalizationMap);
		if(mpSpotNegativeRejectMap) mpTextureManager->Destroy(mpSpotNegativeRejectMap);

		for(int i=0; i<eBaseLightProgram_LastEnum; i++)
		{
			if(mvVtxPrograms[i])	mpProgramManager->Destroy(mvVtxPrograms[i]);
			//if(mvFragPrograms[i])	mpProgramManager->Destroy(mvFragPrograms[i]);
		}
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	iGpuProgram* iMaterial_Fallback01_BaseLight::GetVertexProgram(eMaterialRenderType aType, int alPass, iLight3D *apLight)
	{
		eBaseLightProgram program;
		if(apLight)
		{
			if(apLight->GetLightType()==eLight3DType_Point)		program = eBaseLightProgram_Point1;
			else if(apLight->GetLightType()==eLight3DType_Spot)	program = eBaseLightProgram_Spot1;
		}

		if(aType == eMaterialRenderType_Light)
		{
			return mvVtxPrograms[program + alPass];

		}
		if(aType == eMaterialRenderType_Z) return mpProgram[eGpuProgramType_Vertex][1];
		if(aType == eMaterialRenderType_Diffuse) return mpProgram[eGpuProgramType_Vertex][1];

		return NULL;
	}

	//------------------------------------------------------------------------------------

	bool iMaterial_Fallback01_BaseLight::VertexProgramUsesLight(eMaterialRenderType aType, int alPass, iLight3D *apLight)
	{
		if(aType == eMaterialRenderType_Light)
		{
			return true;
		}
		return false;
	}

	//------------------------------------------------------------------------------------

	bool iMaterial_Fallback01_BaseLight::VertexProgramUsesEye(eMaterialRenderType aType, int alPass, iLight3D *apLight)
	{
		if(aType == eMaterialRenderType_Light && mbUseSpecular) return true;
		return false;
	}

	//------------------------------------------------------------------------------------

	iGpuProgram* iMaterial_Fallback01_BaseLight::GetFragmentProgram(eMaterialRenderType aType, int alPass, iLight3D *apLight)
	{
		if(aType == eMaterialRenderType_Light)
		{
			eBaseLightProgram program = eBaseLightProgram_Point1;

			if(apLight->GetLightType()==eLight3DType_Point)		program = eBaseLightProgram_Point1;
			else if(apLight->GetLightType()==eLight3DType_Spot)	program = eBaseLightProgram_Spot1;

			return mvFragPrograms[program+alPass];

		}
		return NULL;
	}

	//------------------------------------------------------------------------------------

	eMaterialAlphaMode iMaterial_Fallback01_BaseLight::GetAlphaMode(eMaterialRenderType aType, int alPass, iLight3D *apLight)
	{
		if(aType == eMaterialRenderType_Z && mbHasAlpha) return eMaterialAlphaMode_Trans;

		return eMaterialAlphaMode_Solid;
	}

	//------------------------------------------------------------------------------------

	eMaterialBlendMode iMaterial_Fallback01_BaseLight::GetBlendMode(eMaterialRenderType aType, int alPass, iLight3D *apLight)
	{
		//////////////////////////////
		// Light
		if(aType == eMaterialRenderType_Light)
		{
			if(alPass == 0)			return eMaterialBlendMode_Replace;
			else if(alPass == 1)	return eMaterialBlendMode_DestAlphaAdd;
		}
		//////////////////////////////
		// Z
		else if(aType == eMaterialRenderType_Z) return eMaterialBlendMode_Replace;

		//////////////////////////////
		// Other
		return eMaterialBlendMode_Add;
	}

	//------------------------------------------------------------------------------------

	eMaterialChannelMode iMaterial_Fallback01_BaseLight::GetChannelMode(eMaterialRenderType aType, int alPass, iLight3D *apLight)
	{
		////////////////////////////
		// Spot two pass:
		if(aType == eMaterialRenderType_Light )
		{
			if(alPass == 0)	return eMaterialChannelMode_A;
		}
		//////////////////////////////
		// Other
		else if(aType == eMaterialRenderType_Z)
		{
			//return eMaterialChannelMode_Z;
			return eMaterialChannelMode_RGBA;
		}

		return eMaterialChannelMode_RGBA;
	}

	//-----------------------------------------------------------------------

	iTexture* iMaterial_Fallback01_BaseLight::GetTexture(int alUnit,eMaterialRenderType aType, int alPass, iLight3D *apLight)
	{
		////////////////////////////////////////
		// Z
		if(aType == eMaterialRenderType_Z)
		{
			//if(alUnit==0 && mbHasAlpha) return mvTexture[eMaterialTexture_Diffuse];
			if(alUnit==0) return mvTexture[eMaterialTexture_Diffuse];
			return NULL;
		}
		////////////////////////////////////////
		// Diffuse
		else if(aType == eMaterialRenderType_Diffuse)
		{
			if(alUnit==0) return mvTexture[eMaterialTexture_Illumination];
			return NULL;
		}
		////////////////////////////////////////
		// Light
		else if(aType == eMaterialRenderType_Light)
		{
			if(alPass ==0)
			{
				switch(alUnit)
				{
					case 0: return mpNormalizationMap;
					case 1: if(mbUseNormalMap) return mvTexture[eMaterialTexture_NMap];
							break;
					case 2:
					{
						if(apLight->GetTempTexture(0)==NULL)
						{
							iTexture *pTex = apLight->GetFalloffMap();
							apLight->SetTempTexture(0,mpTextureManager->CreateAttenuation(pTex->GetName()));
						}
						return apLight->GetTempTexture(0);
					}
				}
			}
			else
			{
				switch(alUnit)
				{
					case 0: return mvTexture[eMaterialTexture_Diffuse];
					case 1: if(apLight->GetLightType() == eLight3DType_Spot)
							{
								cLight3DSpot *pSpotLight = static_cast<cLight3DSpot*>(apLight);
								return pSpotLight->GetTexture();
							};
							break;
					case 2: if(apLight->GetLightType() == eLight3DType_Spot)
							{
							   return mpSpotNegativeRejectMap;
							}
							break;
				}
			}
		}
		return NULL;
	}

	//-----------------------------------------------------------------------

	eMaterialBlendMode iMaterial_Fallback01_BaseLight::GetTextureBlend(int alUnit,eMaterialRenderType aType, int alPass, iLight3D *apLight)
	{
		return eMaterialBlendMode_None;
	}

	//-----------------------------------------------------------------------

	int iMaterial_Fallback01_BaseLight::GetNumOfPasses(eMaterialRenderType aType, iLight3D *apLight)
	{
		if(aType == eMaterialRenderType_Light) return 2;

		return 1;
	}

	//-----------------------------------------------------------------------

	bool iMaterial_Fallback01_BaseLight::UsesType(eMaterialRenderType aType)
	{
		if(aType == eMaterialRenderType_Diffuse)
		{
			if(mvTexture[eMaterialTexture_Illumination])
				return true;
			else
				return false;
		}
		return true;
	}

	//-----------------------------------------------------------------------

	tTextureTypeList iMaterial_Fallback01_BaseLight::GetTextureTypes()
	{
		tTextureTypeList vTypes;
		vTypes.push_back(cTextureType("",eMaterialTexture_Diffuse));
		if(mbUseNormalMap)
		{
			vTypes.push_back(cTextureType("_bump",eMaterialTexture_NMap));
		}

		vTypes.push_back(cTextureType("_illum",eMaterialTexture_Illumination));

		return vTypes;
	}

	//-----------------------------------------------------------------------
}
