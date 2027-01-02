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
#include "Graphics/Bone.h"
#include "Graphics/BoneState.h"
#include "Graphics/Graphics.h"
#include "Graphics/LowLevelGraphics.h"
#include "Graphics/Material.h"
#include "Graphics/Mesh.h"
#include "Graphics/MeshCreator.h"
#include "Graphics/RayTracing.h"
#include "Graphics/Renderer3D.h"
#include "Graphics/RendererPostEffects.h"
#include "Graphics/Skeleton.h"
#include "Graphics/SubMesh.h"
#include "Graphics/VertexBuffer.h"
#include "Implementation/SDLGameSetup.h"
#include "Math/Math.h"
#include "Resources/Resources.h"
#include "Resources/TextureManager.h"
#include "Scene/Camera3D.h"
#include "Scene/Light3DPoint.h"
#include "Scene/Light3DSpot.h"
#include "Scene/MeshEntity.h"
#include "Scene/PortalContainer.h"
#include "Scene/Scene.h"
#include "Scene/SubMeshEntity.h"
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
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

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

/** The mesh loader does this for models, but the mesh creator does not. */
static void MakeShadowCaster(cMeshEntity *apEntity)
{
	cSubMesh *pSubMesh = apEntity->GetSubMeshEntity(0)->GetSubMesh();
	iVertexBuffer *pBuffer = pSubMesh->GetVertexBuffer();
	const int lStride = kvVertexElements[cMath::Log2ToInt(eVertexFlag_Position)];

	pBuffer->CreateShadowDouble(true);
	cMath::CreateTriangleData(*pSubMesh->GetTriangleVecPtr(), pBuffer->GetIndices(), pBuffer->GetIndexNum(),
								pBuffer->GetArray(eVertexFlag_Position), lStride, pBuffer->GetVertexNum());
	bool bDoubleSided = false;
	cMath::CreateEdges(*pSubMesh->GetEdgeVecPtr(), pBuffer->GetIndices(), pBuffer->GetIndexNum(),
						pBuffer->GetArray(eVertexFlag_Position), lStride, pBuffer->GetVertexNum(), &bDoubleSided);
	pSubMesh->SetDoubleSided(bDoubleSided);
	apEntity->SetCastsShadows(true);
}

static cMeshEntity* AddBox(cWorld3D *apWorld, const std::string &asMaterial, const cVector3f &avSize, const cMatrixf &a_mtxTransform)
{
	static int slCount = 0;
	const std::string sName = "box" + std::to_string(slCount++);
	cMeshEntity *pBox = apWorld->CreateMeshEntity(sName, gpGame->GetGraphics()->GetMeshCreator()->CreateBox(sName, avSize, asMaterial + ".mat"));
	pBox->SetMatrix(a_mtxTransform);
	MakeShadowCaster(pBox);
	return pBox;
}

static cMatrixf Place(const cVector3f &avPos, float afAngle=0)
{
	cMatrixf mtx = cMath::MatrixRotateY(afAngle);
	mtx.SetTranslation(avPos);
	return mtx;
}

static bool TestOffscreenSkinning(cWorld3D *apWorld, const std::string &asOutput)
{
	cMesh *pMesh = gpGame->GetGraphics()->GetMeshCreator()->CreateBox("skinned", cVector3f(1,1,1), "matte.mat");
	cSkeleton *pSkeleton = hplNew(cSkeleton, ());
	pSkeleton->GetRootBone()->CreateChildBone("joint")->SetTransform(cMatrixf::Identity);
	pMesh->SetSkeleton(pSkeleton);
	cSubMesh *pSub = pMesh->GetSubMesh(0);
	for(int i=0; i<pSub->GetVertexBuffer()->GetVertexNum(); ++i)
		pSub->AddVertexBonePair(cVertexBonePair(i, 0, 1.0f));
	pSub->CompileBonePairs();

	// Keep it out of the raster list so only ray tracing can update the pose.
	cMeshEntity *pEntity = apWorld->CreateMeshEntity("skinned", pMesh, false);
	pEntity->SetPosition(cVector3f(0,0,10));
	pEntity->GetBoneState(0)->SetActive(false);
	const float fBindX = pSub->GetVertexBuffer()->GetArray(eVertexFlag_Position)[0];
	for(int i=1; i<=2; ++i)
	{
		pEntity->GetBoneState(0)->SetMatrix(Place(cVector3f((float)i,0,0)));
		RenderFrames(asOutput, "world_offscreen_skinning", 1);
		const float fSkinnedX = pEntity->GetSubMeshEntity(0)->GetVertexBuffer()->GetArray(eVertexFlag_Position)[0];
		if(!(std::abs(fSkinnedX - fBindX - i) < 0.001f)) return false;
	}
	return true;
}

static cLight3DPoint* AddPoint(cWorld3D *apWorld, const cVector3f &avPos, const cColor &aColor, float afRange, bool abShadows)
{
	cLight3DPoint *pLight = apWorld->CreateLightPoint("point");
	pLight->SetPosition(avPos);
	pLight->SetDiffuseColor(aColor);
	pLight->SetFarAttenuation(afRange);
	pLight->SetCastShadows(abShadows);
	return pLight;
}

static cLight3DSpot* AddSpot(cWorld3D *apWorld, const char *apProjection, bool abShadows)
{
	cLight3DSpot *pLight = apWorld->CreateLightSpot("spot", apProjection);
	pLight->SetDiffuseColor(cColor(1.4f,1.5f,1.6f,0));
	pLight->SetFarAttenuation(14);
	pLight->SetFOV(cMath::ToRad(60));
	pLight->SetCastShadows(abShadows);
	cMatrixf mtx = cMath::MatrixRotate(cVector3f(-0.75f,0.5f,0), eEulerRotationOrder_XYZ);
	mtx.SetTranslation(cVector3f(3.5f,4.0f,4.0f));
	pLight->SetMatrix(mtx);
	return pLight;
}

/**
 * One picture for every property of a light. The materials have no highlights
 * where that matters: the normal shaders calculate their direction per vertex,
 * which is too rough for a comparison.
 */
static void RunLightScenes(const std::string &asOutput, const std::string &asPrefix)
{
	cRenderer3D *pRenderer = gpGame->GetGraphics()->GetRenderer3D();
	cScene *pScene = gpGame->GetScene();
	cCamera3D *pCamera = static_cast<cCamera3D*>(pScene->GetCamera());
	const cVector3f vCameraPosition = pCamera->GetPosition();
	const float fCameraPitch = pCamera->GetPitch();
	const cColor white(1,1,1,0), warm(1.0f,0.85f,0.6f,0);

	const char *vScenes[] = {
		"ambient", "off", "point", "point_shadow", "static_shadow", "no_caster", "spot", "spot_shadow", "spot_shape",
		"moving", "fading", "many", "overbright", "highlight", "alpha_test", "scaled", "deforming", "sectors", "removed",
		"switched", "glow_dark", "glow_bright", "water", "water_fog", "water_below", "water_sky", "flying_glow", "animated"
	};
	for(const char *pName : vScenes)
	{
		const std::string sScene = pName;
		const bool bGlow = sScene == "glow_dark" || sScene == "glow_bright";
		cWorld3D *pWorld = pScene->CreateWorld3D("World");
		pScene->SetWorld3D(pWorld);
		pRenderer->SetAmbientColor(cColor(0.1f,0.1f,0.14f,1));
		pRenderer->SetFogActive(false);
		pRenderer->SetSkyBoxActive(false);
		pCamera->SetPosition(vCameraPosition);
		pCamera->SetPitch(fCameraPitch);
		pRenderer->SetShowShadows(sScene == "static_shadow" ? eRendererShowShadows_Static : eRendererShowShadows_All);

		const std::string sDiffuse = "matte", sHoles = asPrefix + "solid0",
							sShiny = asPrefix + (sScene == "highlight" ? "solid4" : "solid1");
		std::vector<cMeshEntity*> vBoxes;
		if(sScene != "sectors")
		{
			AddBox(pWorld, sDiffuse, cVector3f(16,0.5f,14), Place(cVector3f(0,-0.25f,0)));
			// The glow needs a black background to be measured.
			if(!bGlow && sScene != "water_sky") AddBox(pWorld, sDiffuse, cVector3f(16,8,0.5f), Place(cVector3f(0,4,-6)));
			for(int i=0; i<5; ++i)
			{
				cMatrixf mtx = Place(cVector3f(-3.2f + i*1.6f, 0.9f, (i%2) ? -1.5f : 0.8f), 0.4f + i*0.3f);
				if(sScene == "scaled") mtx = cMath::MatrixMul(mtx, cMath::MatrixScale(i%2 ? cVector3f(1.4f,1.4f,1.4f) : cVector3f(-1,1,1)));
				vBoxes.push_back(AddBox(pWorld, sScene == "alpha_test" ? sHoles : i%2 ? sShiny :
									sScene == "highlight" ? asPrefix + (i%4 ? "solid2" : "solid3") : sDiffuse, cVector3f(0.9f,1.4f,0.9f), mtx));
			}
		}

		if(sScene == "off")
		{
			AddPoint(pWorld, cVector3f(-2.5f,3,1.5f), white, 9, true)->SetVisible(false);
			AddPoint(pWorld, cVector3f(-2.5f,3,1.5f), cColor(0,0), 9, true);
			AddPoint(pWorld, cVector3f(-2.5f,3,1.5f), white, 0, true);
			AddSpot(pWorld, "", true);
		}
		else if(sScene == "point" || sScene == "alpha_test" || sScene == "scaled")
		{
			AddPoint(pWorld, cVector3f(-2.5f,3,1.5f), warm, 9, sScene != "point");
		}
		else if(sScene == "point_shadow" || sScene == "static_shadow" || sScene == "highlight" || sScene == "moving" || sScene == "deforming")
		{
			AddPoint(pWorld, cVector3f(-2.5f,3,1.5f), sScene == "highlight" ? cColor(0.3f,0.3f,0.3f,1) : warm, 9, true);
			AddPoint(pWorld, cVector3f(3.0f,2.5f,2.5f), cColor(0.3f,0.4f,0.7f,0), 8, true);
		}
		else if(sScene == "no_caster")
		{
			AddPoint(pWorld, cVector3f(-2.5f,3,1.5f), warm, 9, true);
			vBoxes[1]->SetCastsShadows(false);
			vBoxes[2]->SetVisible(false);
			vBoxes[3]->SetVisible(false);
			vBoxes[3]->SetForceShadow(true);
		}
		else if(sScene == "spot" || sScene == "spot_shadow")
		{
			AddSpot(pWorld, "test_glow", sScene == "spot_shadow");
		}
		else if(sScene == "spot_shape")
		{
			// A near plane this far away also shows that the projection divides by z.
			cLight3DSpot *pSpot = AddSpot(pWorld, "test_color", true);
			pSpot->SetFOV(cMath::ToRad(35));
			pSpot->SetAspect(2);
			pSpot->SetNearClipPlane(1.0f);
			pSpot->SetFarAttenuation(20);
		}
		else if(sScene == "fading" || sScene == "removed")
		{
			AddPoint(pWorld, cVector3f(-2.5f,3,1.5f), warm, 9, true)->FadeTo(cColor(0.1f,0.2f,1.0f,0), 5, 0.1f);
			AddPoint(pWorld, cVector3f(2.5f,3,1.5f), warm, 9, true);
		}
		else if(sScene == "switched")
		{
			AddPoint(pWorld, cVector3f(-2.5f,3,1.5f), cColor(1.5f,1.3f,0.9f,0), 9, true);
			AddPoint(pWorld, cVector3f(3.0f,2.5f,2.5f), cColor(0.3f,0.4f,0.7f,0), 8, true);
		}
		else if(sScene.find("water") == 0)
		{
			pRenderer->SetFogActive(sScene == "water_fog");
			pRenderer->SetFogStart(4);
			pRenderer->SetFogEnd(13);
			pRenderer->SetFogColor(cColor(0.35f,0.4f,0.45f,1));
			// The reflections of the water belong behind the glow in front of it.
			AddPoint(pWorld, cVector3f(-2.5f,3,1.5f), warm, 9, true);
			// From below, flat views only show a mirror.
			if(sScene == "water_below")
			{
				pCamera->SetPosition(cVector3f(0,0.6f,6.5f));
				pCamera->SetPitch(0.3f);
			}
			// There is no wall behind the boxes, and the reflections have to show the sky too.
			if(sScene == "water_sky")
			{
				pRenderer->SetSkyBox(gpGame->GetResources()->GetTextureManager()->CreateCubeMap("test_cube", false), true);
				pRenderer->SetSkyBoxActive(true);
			}
			AddBox(pWorld, "test_water", cVector3f(12,0.02f,10), Place(cVector3f(0,sScene == "water_below" ? 1.4f : 0.4f,0)));
			cBillboard *pGlow = pWorld->CreateBillboard("glow", cVector2f(1.2f,1.2f), asPrefix + "halo.mat");
			pGlow->SetPosition(cVector3f(0,1.0f,3.5f));
			pGlow->SetColor(cColor(0.8f,0.6f,0.3f,1));
		}
		else if(sScene == "flying_glow" || sScene == "animated")
		{
			AddPoint(pWorld, cVector3f(-2.5f,3,1.5f), warm, 9, true);
		}
		else if(bGlow)
		{
			// The same glow, its brightness has to follow the exposure of the modern light.
			const float fLight = sScene == "glow_dark" ? 0.15f : 3.0f;
			AddPoint(pWorld, cVector3f(-2.5f,3,1.5f), cColor(fLight,fLight,fLight,0), 9, true);
			cBillboard *pGlow = pWorld->CreateBillboard("glow", cVector2f(1.5f,1.5f), asPrefix + "halo.mat");
			pGlow->SetPosition(cVector3f(0,3.2f,0));
			pGlow->SetColor(cColor(0.5f,0.4f,0.25f,1));
		}
		else if(sScene == "many")
		{
			// As many as the normal renderer can draw
			for(int i=0; i<MAX_NUM_OF_LIGHTS; ++i)
				AddPoint(pWorld, cVector3f(-5.5f + (i%6)*2.2f, 1.2f + 0.3f*(i%3), -4.0f + (i/6)*1.8f),
						cColor(0.25f+0.15f*(i%4), 0.25f+0.15f*(i%3), 0.25f+0.2f*(i%2), 0), 2.5f, i%2 == 0);
		}
		else if(sScene == "overbright")
		{
			AddPoint(pWorld, cVector3f(-2.5f,3,1.5f), cColor(4,3,2,0), 9, true);
			AddPoint(pWorld, cVector3f(3,2.5f,2.5f), white, 9, true);
		}
		else if(sScene == "sectors")
		{
			// Two rooms side by side, the camera is in both. One light only reaches the left one.
			cPortalContainer *pContainer = pWorld->GetPortalContainer();
			for(int i=0; i<2; ++i)
			{
				const std::string sSector = i ? "right" : "left";
				pContainer->AddSector(sSector);
				const float fSide = i ? 1.0f : -1.0f;
				const cVector3f vSizes[] = { cVector3f(8,0.5f,16), cVector3f(8,0.1f,16) };
				const cVector3f vPositions[] = { cVector3f(4*fSide,-0.25f,0), cVector3f(3.9f*fSide,8,0) };
				for(int j=0; j<2; ++j)
				{
					cMeshEntity *pMesh = AddBox(pWorld, sDiffuse, vSizes[j], cMatrixf::Identity);
					pContainer->Remove(pMesh);
					// Static objects have no matrix, their vertices are in world space.
					pMesh->GetSubMeshEntity(0)->GetSubMesh()->GetVertexBuffer()->Transform(cMath::MatrixTranslate(vPositions[j]));
					pMesh->SetStatic(true);
					pMesh->GetBoundingVolume()->SetLocalMinMax(vPositions[j] - vSizes[j]*0.5f, vPositions[j] + vSizes[j]*0.5f);
					pContainer->AddToSector(pMesh, sSector);
				}
				pContainer->GetSector(sSector)->SetAmbientColor(i ? cColor(3,1,1,1) : cColor(1,1,3,1));
			}
			AddBox(pWorld, sDiffuse, cVector3f(1,1.4f,1), Place(cVector3f(-2,0.8f,0), 0.4f));
			AddBox(pWorld, sDiffuse, cVector3f(1,1.4f,1), Place(cVector3f(2,0.8f,0), 0.4f));
			AddPoint(pWorld, cVector3f(-1,3,2), warm, 7, false)->SetOnlyAffectInSector(true);
			AddPoint(pWorld, cVector3f(0,2,-3), cColor(0.1f,0.6f,0.1f,0), 5, false);
		}

		if(sScene == "deforming")
		{
			// Animated models get new vertices in every frame.
			cSubMesh *pSubMesh = vBoxes[2]->GetSubMeshEntity(0)->GetSubMesh();
			iVertexBuffer *pStatic = pSubMesh->GetVertexBuffer();
			iVertexBuffer *pDynamic = pStatic->CreateCopy(eVertexBufferUsageType_Dynamic);
			vBoxes[2]->SetCastsShadows(false);
			pSubMesh->SetVertexBuffer(pDynamic);
			for(int i=0; i<4; ++i)
			{
				float *pPositions = pDynamic->GetArray(eVertexFlag_Position);
				for(int j=0; j<pDynamic->GetVertexNum(); ++j)
					if(pPositions[j*4+1] > 0) pPositions[j*4] += 0.15f;
				pDynamic->UpdateData(eVertexFlag_Position, false);
				RenderFrames(asOutput, "light_deforming", 1);
			}
			hplDelete(pStatic);
		}
		else if(sScene == "moving")
		{
			for(int i=0; i<4; ++i)
			{
				for(size_t j=0; j<vBoxes.size(); ++j)
					vBoxes[j]->SetMatrix(Place(cVector3f(-3.2f + j*1.6f, 0.9f + 0.1f*i, 0.2f*i), 0.4f + j*0.3f + i*0.2f));
				RenderFrames(asOutput, "light_moving", 1);
			}
		}
		else if(sScene == "flying_glow")
		{
			// Must not leave a trail, the second picture shows how it should look.
			cBillboard *pGlow = pWorld->CreateBillboard("glow", cVector2f(0.8f,0.8f), asPrefix + "halo.mat");
			pGlow->SetColor(cColor(1,0.8f,0.5f,1));
			for(int i=0; i<40; ++i)
			{
				pGlow->SetPosition(cVector3f(-3.0f + i*0.12f, 2.6f, 1.0f));
				RenderFrames(asOutput, "light_flying_glow", 1);
			}
			RenderFrames(asOutput, "light_flying_glow_still", 60);
		}
		else if(sScene == "animated")
		{
			// The same for a model that bends
			cSubMesh *pSubMesh = vBoxes[2]->GetSubMeshEntity(0)->GetSubMesh();
			iVertexBuffer *pStatic = pSubMesh->GetVertexBuffer();
			iVertexBuffer *pDynamic = pStatic->CreateCopy(eVertexBufferUsageType_Dynamic);
			vBoxes[2]->SetCastsShadows(false);
			pSubMesh->SetVertexBuffer(pDynamic);
			for(int i=0; i<40; ++i)
			{
				float *pPositions = pDynamic->GetArray(eVertexFlag_Position);
				for(int j=0; j<pDynamic->GetVertexNum(); ++j)
					if(pPositions[j*4+1] > 0) pPositions[j*4] += 0.04f;
				pDynamic->UpdateData(eVertexFlag_Position, false);
				RenderFrames(asOutput, "light_animated", 1);
			}
			RenderFrames(asOutput, "light_animated_still", 60);
			hplDelete(pStatic);
		}
		else if(sScene == "switched")
		{
			// The light that comes back from the surfaces has to go out with its lamp.
			RenderFrames(asOutput, "light_switched_on", 40);
			(*pWorld->GetLightList()->begin())->SetVisible(false);
			RenderFrames(asOutput, "light_switched_1", 1);
			RenderFrames(asOutput, "light_switched_4", 3);
			RenderFrames(asOutput, "light_switched_120", 116);
		}
		else
		{
			// The exposure needs about a second.
			RenderFrames(asOutput, "light_" + sScene, bGlow ? 400 : 3);
			if(sScene == "removed")
			{
				pWorld->DestroyLight(*pWorld->GetLightList()->begin());
				pWorld->DestroyMeshEntity(vBoxes[0]);
				RenderFrames(asOutput, "light_removed");
			}
		}

		pScene->SetWorld3D(NULL);
		pScene->DestroyWorld3D(pWorld);
	}
}

//-----------------------------------------------------------------------

int RunWorldTest(const std::string &asScenes, const std::string &asBackend, const std::string &asCore, const std::string &asOut)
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
	WriteMaterial("matte", "Diffuse", TextureUnit("Diffuse","test_color"));
	WriteMaterial("test_water", "Alpha", TextureUnit("Diffuse","test_color"));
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

	const char *pMetal = asScenes == "world" && asBackend == "modern" ? SDL_getenv("PENUMBRA_TEST_METAL") : nullptr;
	const std::string sMetal = pMetal ? pMetal : "";
	if(pMetal && sMetal != "native" && sMetal != "dlss" && sMetal != "rr" && sMetal != "fsr")
	{
		printf("PENUMBRA_TEST_METAL must be native, dlss, rr or fsr\n");
		return 1;
	}
	for(int lVariant=0; lVariant<lVariants; ++lVariant)
	{
		// The engine keeps loaded materials, so every quality has its own files.
		const std::string sPrefix = std::string("q") + (char)('0'+lVariant) + "_";
		WriteMaterial(sPrefix + "floor", "BumpSpecular", TextureUnit("Diffuse","test_color") + TextureUnit("NMap","test_normal"),
			pMetal ? "PhysicsMaterial=\"Metal\"" : "");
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
	const char *pSamples = SDL_getenv("PENUMBRA_TEST_SAMPLES");
	vars.AddInt("Multisampling", pSamples ? atoi(pSamples) : 0);
	vars.AddInt("LogicUpdateRate", 60);
	vars.AddString("WindowCaption", "Render test");

	const bool bEffects = asBackend == "effects" || asBackend == "modern";
	const bool bRayTracing = asBackend == "raytracing" || bEffects;
	const eRenderBackend backend = asBackend == "vulkan" || bRayTracing ? eRenderBackend_Vulkan : eRenderBackend_OpenGL;
	gpGame = hplNew( cGame, (hplNew( cSDLGameSetup, (backend, bRayTracing) ), vars) );
	if(bRayTracing && gpGame->GetGraphics()->GetLowLevel()->GetRayTracing() == NULL)
	{
		printf("Ray tracing is not available\n");
		hplDelete(gpGame);
		return 1;
	}
	gpGame->GetGraphics()->GetRenderer3D()->SetRayTracingActive(bRayTracing);
	if(SDL_getenv("PENUMBRA_TEST_HDR")) gpGame->GetGraphics()->GetLowLevel()->SetHdrOutput(true, false, 200, 1000);
	if(bEffects)
	{
		gpGame->GetGraphics()->GetLowLevel()->GetRayTracing()->SetSoftShadows(true);
		gpGame->GetGraphics()->GetLowLevel()->GetRayTracing()->SetIndirectLight(true);
		gpGame->GetGraphics()->GetLowLevel()->GetRayTracing()->SetModernLight(asBackend == "modern");
		gpGame->GetGraphics()->GetLowLevel()->GetRayTracing()->SetFenceShadows(asBackend == "modern");
		gpGame->GetGraphics()->GetLowLevel()->GetRayTracing()->SetLightBeams(asBackend == "modern" && !SDL_getenv("PENUMBRA_TEST_NO_BEAMS"));
		gpGame->GetGraphics()->GetLowLevel()->GetRayTracing()->SetLitParticles(asBackend == "modern");
		gpGame->GetGraphics()->GetLowLevel()->GetRayTracing()->SetBetterWater(asBackend == "modern");
		gpGame->GetGraphics()->GetLowLevel()->GetRayTracing()->SetHdrBloom(asBackend == "modern");
		gpGame->GetGraphics()->GetLowLevel()->GetRayTracing()->SetAntiAliasing(asBackend == "modern");
		gpGame->GetGraphics()->GetLowLevel()->GetRayTracing()->SetReflections(asBackend == "modern");
		gpGame->GetGraphics()->GetLowLevel()->GetRayTracing()->SetReflectionEffects(asBackend == "modern");
		if(pMetal && sMetal != "native")
		{
			gpGame->GetGraphics()->GetLowLevel()->GetRayTracing()->SetRayReconstruction(sMetal == "rr");
			gpGame->GetGraphics()->GetLowLevel()->GetRayTracing()->SetUpscaler(sMetal == "fsr" ? eUpscaler_FSR : eUpscaler_DLSS);
			gpGame->GetGraphics()->GetLowLevel()->GetRayTracing()->SetDlss(eDlssMode_Quality, 13);
		}
		if(!pMetal && (SDL_getenv("PENUMBRA_TEST_DLSS") || SDL_getenv("PENUMBRA_TEST_FSR")))
		{
			gpGame->GetGraphics()->GetLowLevel()->GetRayTracing()->SetUpscaler(SDL_getenv("PENUMBRA_TEST_FSR") ? eUpscaler_FSR : eUpscaler_DLSS);
			gpGame->GetGraphics()->GetLowLevel()->GetRayTracing()->SetDlss(eDlssMode_Quality, 13);
		}
	}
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

	if(asScenes == "lights")
	{
		iMaterial::SetQuality(eMaterialQuality_High);
		pRenderer->SetRefractionUsed(false);
		pEffects->SetActive(false);
		RunLightScenes(sOutput, std::string("q") + (char)('0'+eMaterialQuality_High) + "_");
	}

	for(int lVariant = asScenes == "lights" ? lVariants : 0; lVariant<lVariants; ++lVariant)
	{
		if(pMetal && lVariant != eMaterialQuality_High) continue;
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
			MakeShadowCaster(pBox);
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
		if(pMetal)
		{
			const auto *pStats = pGraphics->GetLowLevel()->GetStats();
			if((sMetal == "rr") != pStats->mbRayReconstruction || (sMetal != "native") != (pStats->mvWorldSize.x > 0))
			{
				printf("Requested metal test mode %s is unavailable\n", pMetal);
				hplDelete(gpGame);
				return 1;
			}
			// Let exposure and reflection history settle, then capture consecutive frames.
			RenderFrames(sOutput, "warmup", 64);
			for(int i=0; i<32; ++i) RenderFrames(sOutput, "metal_" + std::to_string(i), 1);
		}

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
			if(asBackend == "raytracing")
			{
				iRayTracing *pRays = pGraphics->GetLowLevel()->GetRayTracing();
				pRays->SetReflections(true);
				RenderFrames(sOutput, "world_reflections_without_indirect");
				pRays->SetReflections(false);
				if(!TestOffscreenSkinning(pWorld, sOutput))
				{
					printf("Off-screen skinned vertices did not follow their bone\n");
					hplDelete(gpGame);
					return 1;
				}
			}
		}

		pScene->SetWorld3D(NULL);
		pScene->DestroyWorld3D(pWorld);
	}

	if(sMetal == "dlss" || sMetal == "fsr")
	{
		cWorld3D *pEmpty = pScene->CreateWorld3D("Empty");
		pScene->SetWorld3D(pEmpty);
		RenderFrames(sOutput, "world_empty_" + sMetal, 2);
		if(pGraphics->GetLowLevel()->GetStats()->mvWorldSize.x <= 0)
		{
			printf("%s failed on an empty world\n", sMetal.c_str());
			hplDelete(gpGame);
			return 1;
		}
		pScene->SetWorld3D(NULL);
		pScene->DestroyWorld3D(pEmpty);
	}
	hplDelete(gpGame);
	printf("done\n");
	return 0;
}
