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
// The second half of the render test: a small world that goes through the whole
// engine, with materials, lights, shadows, fog and post effects. The textures
// and materials are made here, so no game data is needed.

#include "Game/Game.h"
#include "Graphics/BillBoard.h"
#include "Graphics/Graphics.h"
#include "Graphics/LowLevelGraphics.h"
#include "Graphics/Material.h"
#include "Graphics/Mesh.h"
#include "Graphics/MeshCreator.h"
#include "Graphics/Renderer3D.h"
#include "Graphics/RendererPostEffects.h"
#include "Implementation/SDLGameSetup.h"
#include "Math/Math.h"
#include "Resources/Resources.h"
#include "Scene/Camera3D.h"
#include "Scene/Light3DPoint.h"
#include "Scene/Light3DSpot.h"
#include "Scene/MeshEntity.h"
#include "Scene/Scene.h"
#include "Scene/World3D.h"
#include "System/LowLevelSystem.h"

#include <SDL3/SDL.h>

#ifdef WIN32
#include <direct.h>
#define chdir _chdir
#else
#include <unistd.h>
#endif

#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>

using namespace hpl;

static std::string gsDataDir;

//-----------------------------------------------------------------------

typedef void (*tPixelFunc)(float u, float v, unsigned char *p);

static void PixelColor(float u, float v, unsigned char *p)
{
	const bool bDark = (((int)(u*8) + (int)(v*8)) & 1) != 0;
	p[0] = (unsigned char)((bDark ? 90 : 200) * (0.6f + 0.4f*u));
	p[1] = (unsigned char)((bDark ? 100 : 180) * (0.6f + 0.4f*v));
	p[2] = bDark ? 120 : 140;
	p[3] = (unsigned char)(255*(0.3f + 0.7f*fabs(sin(u*12.0f))));
}
static void PixelNormal(float u, float v, unsigned char *p)
{
	cVector3f n(0.4f*sin(u*40), 0.4f*cos(v*40), 1);
	n.Normalise();
	p[0] = (unsigned char)((n.x*0.5f+0.5f)*255); p[1] = (unsigned char)((n.y*0.5f+0.5f)*255);
	p[2] = (unsigned char)((n.z*0.5f+0.5f)*255); p[3] = 200;
}
static void PixelSpecular(float u, float v, unsigned char *p)
{
	p[0] = 255; p[1] = (unsigned char)(u*255); p[2] = (unsigned char)(v*255); p[3] = 255;
}
static void PixelGlow(float u, float v, unsigned char *p)
{
	const float f = cMath::Max(0.0f, 1.0f - 2.0f*sqrt((u-0.5f)*(u-0.5f) + (v-0.5f)*(v-0.5f)));
	p[0] = (unsigned char)(f*255); p[1] = (unsigned char)(f*200); p[2] = (unsigned char)(f*120); p[3] = (unsigned char)(f*255);
}
static void PixelIllumination(float u, float v, unsigned char *p)
{
	p[0] = u > 0.4f && u < 0.6f ? 200 : 0; p[1] = v > 0.4f && v < 0.6f ? 160 : 0; p[2] = 0; p[3] = 255;
}
static void PixelFalloff(float u, float v, unsigned char *p)
{
	p[0] = p[1] = p[2] = p[3] = (unsigned char)((1.0f-u)*255);
}
static void PixelReject(float u, float v, unsigned char *p)
{
	p[0] = p[1] = p[2] = p[3] = u < 0.5f ? 0 : 255;
}

static int glCubeSide = 0;
static void PixelNormalization(float u, float v, unsigned char *p)
{
	const float s = 2*u - 1, t = 2*v - 1;
	const cVector3f vDirections[6] = { cVector3f(1,-t,-s), cVector3f(-1,-t,s), cVector3f(s,1,t),
										cVector3f(s,-1,-t), cVector3f(s,-t,1), cVector3f(-s,-t,-1) };
	cVector3f n = vDirections[glCubeSide];
	n.Normalise();
	p[0] = (unsigned char)((n.x*0.5f+0.5f)*255); p[1] = (unsigned char)((n.y*0.5f+0.5f)*255);
	p[2] = (unsigned char)((n.z*0.5f+0.5f)*255); p[3] = 255;
}

static void WriteTexture(const char *apName, int alW, int alH, tPixelFunc apFunc)
{
	SDL_Surface *pSurface = SDL_CreateSurface(alW, alH, SDL_PIXELFORMAT_RGBA32);
	for(int y=0; y<alH; ++y)
		for(int x=0; x<alW; ++x)
			apFunc((x+0.5f)/alW, (y+0.5f)/alH, (unsigned char*)pSurface->pixels + y*pSurface->pitch + x*4);
	SDL_SaveBMP(pSurface, (gsDataDir + "/" + apName + ".bmp").c_str());
	SDL_DestroySurface(pSurface);
}

static void WriteMaterial(const std::string &asName, const char *apType, const std::string &asTextures, const char *apMain="")
{
	std::ofstream file((gsDataDir + "/" + asName + ".mat").c_str());
	file << "<Material>\n <Main Type=\"" << apType << "\" " << apMain << " />\n <TextureUnits>\n" << asTextures
		<< " </TextureUnits>\n <SpecificType />\n</Material>\n";
}

static std::string TextureUnit(const char *apUnit, const char *apFile, const char *apWrap="Repeat")
{
	return std::string("  <") + apUnit + " File=\"" + apFile + ".bmp\" Mipmaps=\"true\" Wrap=\"" + apWrap + "\" />\n";
}

//-----------------------------------------------------------------------

static cGame *gpGame = NULL;

static void RenderFrames(const std::string &asOutput, const std::string &asName, int alFrames=3)
{
	iLowLevelGraphics *pLowGfx = gpGame->GetGraphics()->GetLowLevel();
	for(int i=0; i<alFrames; ++i)
	{
		// The same order as in cGame::Run, but with a fixed time step
		gpGame->GetScene()->Update(1.0f/60.0f);
		gpGame->GetScene()->UpdateRenderList(1.0f/60.0f);
		gpGame->GetScene()->Render(gpGame->GetUpdater(), 1.0f/60.0f);
		if(i == alFrames-1) pLowGfx->SaveScreenToBMP(asOutput + "/" + asName + ".bmp");
		pLowGfx->SwapBuffers();
		gpGame->GetGraphics()->GetRenderer3D()->FetchOcclusionQueries();
	}
	printf("%s\n", asName.c_str());
	fflush(stdout);
}

//-----------------------------------------------------------------------

static std::string AbsolutePath(const std::string &asPath)
{
	if(!asPath.empty() && (asPath[0] == '/' || asPath[0] == '\\' || asPath.find(':') != std::string::npos)) return asPath;
	char *pCurrent = SDL_GetCurrentDirectory();
	const std::string sPath = std::string(pCurrent ? pCurrent : "") + asPath;
	SDL_free(pCurrent);
	return sPath;
}

int RunWorldTest(const std::string &asBackend, const std::string &asCore, const std::string &asOut)
{
	const std::string sCoreDir = AbsolutePath(asCore), sOutput = AbsolutePath(asOut);
	// The engine looks for core/textures in the working directory.
	if(chdir((sCoreDir + "/..").c_str()) != 0) return 1;

	gsDataDir = sOutput + "/data";
	SDL_CreateDirectory(gsDataDir.c_str());

	WriteTexture("test_color", 128, 128, PixelColor);
	WriteTexture("test_normal", 128, 128, PixelNormal);
	WriteTexture("test_specular", 64, 64, PixelSpecular);
	WriteTexture("test_glow", 64, 64, PixelGlow);
	WriteTexture("test_illum", 64, 64, PixelIllumination);
	WriteTexture("core_falloff_linear", 64, 1, PixelFalloff);
	WriteTexture("core_spot_negative_reject", 64, 1, PixelReject);
	const char *vSides[] = {"_pos_x","_neg_x","_pos_y","_neg_y","_pos_z","_neg_z"};
	for(glCubeSide=0; glCubeSide<6; ++glCubeSide)
	{
		WriteTexture((std::string("test_cube") + vSides[glCubeSide]).c_str(), 32, 32, glCubeSide & 1 ? PixelColor : PixelSpecular);
		WriteTexture((std::string("Normalization") + vSides[glCubeSide]).c_str(), 64, 64, PixelNormalization);
	}

	const struct { const char *mpType, *mpUnits; } vSolid[] = {
		{"Diffuse", "d"}, {"Bump", "dn"}, {"DiffuseSpecular", "d"}, {"BumpSpecular", "dn"},
		{"BumpColorSpecular", "dns"}, {"Flat", "d"}, {"EnvironmentMapReflect", "dc"}, {"Diffuse", "di"}
	};
	const char *vTrans[] = {"Additive", "Alpha", "Modulative", "ModulativeX2"};
	// The last one is the high quality again, but with refractions. Both settings
	// are used when a material is loaded.
	const char *vVariants[] = {"very_low", "low", "medium", "high", "refraction"};
	const int lVariants = 5;

	for(int lVariant=0; lVariant<lVariants; ++lVariant)
	{
		// The engine keeps loaded materials, so every quality has its own files.
		const std::string sPrefix = std::string("q") + (char)('0'+lVariant) + "_";
		WriteMaterial(sPrefix + "floor", "BumpSpecular", TextureUnit("Diffuse","test_color") + TextureUnit("NMap","test_normal"));
		WriteMaterial(sPrefix + "halo", "Additive", TextureUnit("Diffuse","test_glow","ClampToEdge"));
		for(int i=0; i<8; ++i)
		{
			std::string sUnits;
			for(const char *p=vSolid[i].mpUnits; *p; ++p)
			{
				if(*p == 'd') sUnits += TextureUnit("Diffuse", "test_color");
				if(*p == 'n') sUnits += TextureUnit("NMap", "test_normal");
				if(*p == 's') sUnits += TextureUnit("Specular", "test_specular");
				if(*p == 'i') sUnits += TextureUnit("Illumination", "test_illum");
				if(*p == 'c') sUnits += "  <CubeMap File=\"test_cube\" Type=\"Cube\" Mipmaps=\"false\" Wrap=\"ClampToEdge\" />\n";
			}
			WriteMaterial(sPrefix + "solid" + (char)('0'+i), vSolid[i].mpType, sUnits, i == 0 ? "UseAlpha=\"true\"" : "");
		}
		for(int i=0; i<4; ++i)
		{
			const bool bRefraction = lVariant == 4;
			WriteMaterial(sPrefix + "trans" + (char)('0'+i), bRefraction && i == 3 ? "Water" : vTrans[i],
							TextureUnit("Diffuse","test_color") + TextureUnit("Refraction","test_normal"),
							bRefraction ? "Value=\"60\"" : "");
		}
	}

	cSetupVarContainer vars;
	vars.AddInt("ScreenWidth", 800);
	vars.AddInt("ScreenHeight", 600);
	vars.AddInt("ScreenBpp", 32);
	vars.AddBool("Fullscreen", false);
	vars.AddInt("Multisampling", 0);
	vars.AddInt("LogicUpdateRate", 60);
	vars.AddString("WindowCaption", "Render test");

	const eRenderBackend backend = asBackend == "vulkan" ? eRenderBackend_Vulkan : eRenderBackend_OpenGL;
	gpGame = hplNew( cGame, (hplNew( cSDLGameSetup, (backend) ), vars) );
	cResources *pResources = gpGame->GetResources();
	pResources->AddResourceDir(sCoreDir + "/programs");
	pResources->AddResourceDir(sCoreDir + "/textures");
	pResources->AddResourceDir(gsDataDir);

	cGraphics *pGraphics = gpGame->GetGraphics();
	cRenderer3D *pRenderer = pGraphics->GetRenderer3D();
	cRendererPostEffects *pEffects = pGraphics->GetRendererPostEffects();
	cScene *pScene = gpGame->GetScene();

	cCamera3D *pCamera = pScene->CreateCamera3D(eCameraMoveMode_Fly);
	pCamera->SetPosition(cVector3f(0,2.2f,6.5f));
	pCamera->SetPitch(-0.28f);
	pCamera->SetFOV(cMath::ToRad(70));
	pCamera->SetAspect(800.0f/600.0f);
	pCamera->SetNearClipPlane(0.05f);
	pCamera->SetFarClipPlane(100.0f);
	pScene->SetCamera(pCamera);
	pScene->SetCameraIsListener(false);


	for(int lVariant=0; lVariant<lVariants; ++lVariant)
	{
		iMaterial::SetQuality((eMaterialQuality)cMath::Min(lVariant, (int)eMaterialQuality_High));
		pRenderer->SetRefractionUsed(lVariant == 4);
		const std::string sPrefix = std::string("q") + (char)('0'+lVariant) + "_";

		cWorld3D *pWorld = pScene->CreateWorld3D("World");
		pScene->SetWorld3D(pWorld);
		pRenderer->SetAmbientColor(cColor(0.18f,0.18f,0.22f,1));
		pRenderer->SetFogActive(false);
		pRenderer->SetSkyBoxActive(false);
		pRenderer->SetShowShadows(eRendererShowShadows_All);

		cMeshCreator *pCreator = pGraphics->GetMeshCreator();
		cMeshEntity *pFloor = pWorld->CreateMeshEntity("floor", pCreator->CreateBox(sPrefix+"floor", cVector3f(16,0.5f,14), sPrefix+"floor.mat"));
		pFloor->SetPosition(cVector3f(0,-0.25f,0));
		for(int i=0; i<8; ++i)
		{
			const std::string sName = sPrefix + "solid" + (char)('0'+i);
			cMeshEntity *pBox = pWorld->CreateMeshEntity(sName, pCreator->CreateBox(sName, cVector3f(0.9f,0.9f,0.9f), sName+".mat"));
			cMatrixf mtx = cMath::MatrixRotateY(0.4f + i*0.3f);
			mtx.SetTranslation(cVector3f(-3.0f + (i%4)*2.0f, 0.7f, i<4 ? -2.0f : 0.6f));
			pBox->SetMatrix(mtx);
		}
		for(int i=0; i<4; ++i)
		{
			const std::string sName = sPrefix + "trans" + (char)('0'+i);
			cMeshEntity *pBox = pWorld->CreateMeshEntity(sName, pCreator->CreateBox(sName, cVector3f(1.1f,1.1f,0.1f), sName+".mat"));
			pBox->SetCastsShadows(false);
			cMatrixf mtx = cMath::MatrixRotateY(-0.2f + i*0.15f);
			mtx.SetTranslation(cVector3f(-2.6f + i*1.75f, 0.75f, 2.6f));
			pBox->SetMatrix(mtx);
		}

		cLight3DPoint *pPoint = pWorld->CreateLightPoint("point");
		pPoint->SetPosition(cVector3f(-2.5f,3.0f,1.5f));
		pPoint->SetDiffuseColor(cColor(1.0f,0.85f,0.6f,1));
		pPoint->SetFarAttenuation(9);
		pPoint->SetCastShadows(true);
		cLight3DSpot *pSpot = pWorld->CreateLightSpot("spot", "test_glow");
		pSpot->SetDiffuseColor(cColor(0.6f,0.8f,1.0f,1));
		pSpot->SetFarAttenuation(14);
		pSpot->SetFOV(cMath::ToRad(60));
		pSpot->SetAspect(1);
		pSpot->SetNearClipPlane(0.1f);
		pSpot->SetCastShadows(true);
		cMatrixf mtxSpot = cMath::MatrixRotate(cVector3f(-0.75f,0.5f,0), eEulerRotationOrder_XYZ);
		mtxSpot.SetTranslation(cVector3f(3.5f,4.0f,4.0f));
		pSpot->SetMatrix(mtxSpot);

		for(int i=0; i<2; ++i)
		{
			cBillboard *pBillboard = pWorld->CreateBillboard(i ? "halo" : "glow", cVector2f(1.5f,1.5f), sPrefix+"halo.mat");
			pBillboard->SetPosition(i ? cVector3f(-1.0f,2.2f,-1.0f) : cVector3f(2.5f,2.3f,-2.5f));
			pBillboard->SetColor(cColor(1,0.8f,0.5f,1));
			if(i)
			{
				pBillboard->SetHaloSourceSize(cVector3f(0.4f,0.4f,0.4f));
				pBillboard->SetIsHalo(true);
			}
		}

		const std::string sWorld = std::string("world_") + vVariants[lVariant];
		pEffects->SetActive(false);
		RenderFrames(sOutput, sWorld);

		pRenderer->SetFogActive(true);
		pRenderer->SetFogStart(4);
		pRenderer->SetFogEnd(13);
		pRenderer->SetFogColor(cColor(0.35f,0.4f,0.45f,1));
		RenderFrames(sOutput, sWorld + "_fog");
		pRenderer->SetFogActive(false);
		if(lVariant == 4) RenderFrames(sOutput, sWorld + "_later", 20);

		if(lVariant == eMaterialQuality_High)
		{
			pEffects->SetActive(true);
			pEffects->SetBloomActive(true);
			pEffects->SetBloomSpread(4);
			RenderFrames(sOutput, sWorld + "_bloom");
			pEffects->SetBloomActive(false);

			pEffects->SetDepthOfFieldActive(true);
			pEffects->SetDepthOfFieldMaxBlur(1);
			pEffects->SetDepthOfFieldNearPlane(3);
			pEffects->SetDepthOfFieldFocalPlane(5);
			pEffects->SetDepthOfFieldFarPlane(9);
			RenderFrames(sOutput, sWorld + "_depth_of_field");
			pEffects->SetDepthOfFieldActive(false);

			pEffects->SetMotionBlurActive(true);
			pEffects->SetMotionBlurAmount(1);
			RenderFrames(sOutput, sWorld + "_motion_blur_still", 2);
			pCamera->AddYaw(0.04f);
			RenderFrames(sOutput, sWorld + "_motion_blur", 1);
			pCamera->AddYaw(-0.04f);
			pEffects->SetMotionBlurActive(false);

			pEffects->SetImageTrailActive(true);
			pEffects->SetImageTrailAmount(0.7f);
			RenderFrames(sOutput, sWorld + "_trail_start", 2);
			pCamera->AddYaw(0.1f);
			RenderFrames(sOutput, sWorld + "_trail", 3);
			pCamera->AddYaw(-0.1f);
			pEffects->SetImageTrailActive(false);
			pEffects->SetActive(false);
		}

		pScene->SetWorld3D(NULL);
		pScene->DestroyWorld3D(pWorld);
	}

	hplDelete(gpGame);
	printf("done\n");
	return 0;
}
