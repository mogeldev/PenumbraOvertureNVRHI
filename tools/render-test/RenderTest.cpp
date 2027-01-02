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
// Draws the same scenes with the OpenGL and the Vulkan backend and compares the
// pictures. It uses the low level graphics interface directly and needs no game
// data, only the shaders in core/programs.
//
//   PenumbraRenderTest <opengl|vulkan> <core directory> <output directory> [samples]
//   PenumbraRenderTest world <opengl|vulkan|raytracing|effects|modern> <core directory> <output directory>
//   PenumbraRenderTest lights <opengl|vulkan|raytracing|effects|modern> <core directory> <output directory>
//   PenumbraRenderTest compare <directory A> <directory B>
//
// "world" and "lights" draw with the whole engine, see WorldTest.cpp.

#include "Graphics/Bitmap2D.h"
#include "Graphics/OcclusionQuery.h"
#include "Graphics/VertexBuffer.h"
#include "Implementation/LowLevelGraphicsSDL.h"
#ifdef PENUMBRA_WITH_VULKAN
#include "Implementation/NVRHI/CreateGraphicsNVRHI.h"
#endif
#include "Math/Math.h"
#include "System/LowLevelSystem.h"

#include <SDL3/SDL.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace hpl;

// WorldTest.cpp
int RunWorldTest(const std::string &asScenes, const std::string &asBackend, const std::string &asCoreDir, const std::string &asOutput);

static iLowLevelGraphicsWindowSDL *gpGfx = NULL;
static std::string gsCoreDir;
static std::string gsOutputDir;
static bool gbFailed = false;

static const cVector2f gvSize(800,600);

//////////////////////////////////////////////////////////////////////////
// HELPERS
//////////////////////////////////////////////////////////////////////////

static iTexture* CreateTexture(eTextureTarget aTarget, int alSize, bool abMipMaps, int alPattern)
{
	iTexture *pTex = gpGfx->CreateTexture(abMipMaps, eTextureType_Normal, aTarget);
	const int lH = aTarget == eTextureTarget_1D ? 1 : alSize;
	std::vector<unsigned char> vPixels(alSize*lH*4);
	for(int y=0; y<lH; ++y)
		for(int x=0; x<alSize; ++x)
		{
			unsigned char *p = &vPixels[(y*alSize + x)*4];
			const float u = (x+0.5f)/alSize, v = (y+0.5f)/lH;
			switch(alPattern)
			{
			case 0: // Checkers with a color gradient
				p[0] = (unsigned char)(u*255); p[1] = (unsigned char)(v*255);
				p[2] = ((x*8/alSize + y*8/lH) & 1) ? 220 : 40; p[3] = (unsigned char)(80 + u*175);
				break;
			case 1: // Normal map with bumps, gloss in alpha
				{
					cVector3f n(0.5f*sin(u*25), 0.5f*cos(v*25), 1);
					n.Normalise();
					p[0] = (unsigned char)((n.x*0.5f+0.5f)*255); p[1] = (unsigned char)((n.y*0.5f+0.5f)*255);
					p[2] = (unsigned char)((n.z*0.5f+0.5f)*255); p[3] = (unsigned char)(v*255);
				}
				break;
			case 2: // Falloff
				p[0] = p[1] = p[2] = p[3] = (unsigned char)((1.0f-u)*255);
				break;
			case 3: // Spot light
				{
					float f = cMath::Max(0.0f, 1.0f - 2.0f*sqrt((u-0.5f)*(u-0.5f) + (v-0.5f)*(v-0.5f)));
					p[0] = (unsigned char)(f*255); p[1] = (unsigned char)(f*230); p[2] = (unsigned char)(f*180); p[3] = (unsigned char)(f*255);
				}
				break;
			default: // White, black at the start
				p[0] = p[1] = p[2] = p[3] = u < 0.1f ? 0 : 255;
				break;
			}
		}

	if(aTarget == eTextureTarget_Rect)
	{
		// Rectangle textures are only made from bitmaps
		iBitmap2D *pBmp = gpGfx->CreateBitmap2D(cVector2l(alSize,lH), 32);
		memcpy(pBmp->GetRawData(), &vPixels[0], vPixels.size());
		pTex->CreateFromBitmap(pBmp);
		hplDelete(pBmp);
	}
	else pTex->CreateFromArray(&vPixels[0], 4, cVector3l(alSize,lH,1));
	return pTex;
}

/** Directions as colors, like the normalization map of the engine */
static iTexture* CreateNormalizationMap()
{
	const int lSize = 32;
	tBitmap2DVec vBitmaps;
	for(int lSide=0; lSide<6; ++lSide)
	{
		iBitmap2D *pBmp = gpGfx->CreateBitmap2D(cVector2l(lSize,lSize), 32);
		unsigned char *p = (unsigned char*)pBmp->GetRawData();
		for(int y=0; y<lSize; ++y)
			for(int x=0; x<lSize; ++x, p+=4)
			{
				const float s = 2*(x+0.5f)/lSize - 1, t = 2*(y+0.5f)/lSize - 1;
				cVector3f n;
				switch(lSide)
				{
				case 0: n = cVector3f(1,-t,-s); break;
				case 1: n = cVector3f(-1,-t,s); break;
				case 2: n = cVector3f(s,1,t); break;
				case 3: n = cVector3f(s,-1,-t); break;
				case 4: n = cVector3f(s,-t,1); break;
				default: n = cVector3f(-s,-t,-1); break;
				}
				n.Normalise();
				p[0] = (unsigned char)((n.x*0.5f+0.5f)*255); p[1] = (unsigned char)((n.y*0.5f+0.5f)*255);
				p[2] = (unsigned char)((n.z*0.5f+0.5f)*255); p[3] = 255;
			}
		vBitmaps.push_back(pBmp);
	}
	iTexture *pTex = gpGfx->CreateTexture(false, eTextureType_Normal, eTextureTarget_CubeMap);
	pTex->CreateCubeFromBitmapVec(&vBitmaps);
	pTex->SetWrapS(eTextureWrap_ClampToEdge);
	pTex->SetWrapT(eTextureWrap_ClampToEdge);
	for(size_t i=0; i<vBitmaps.size(); ++i) hplDelete(vBitmaps[i]);
	return pTex;
}

static std::map<std::string, iGpuProgram*> gmapPrograms;

static iGpuProgram* LoadProgram(const std::string &asName)
{
	iGpuProgram *&pProgram = gmapPrograms[asName];
	if(pProgram == NULL)
	{
		const bool bVertex = asName.find(".vert") != std::string::npos;
		pProgram = gpGfx->CreateGpuProgram(asName, bVertex ? eGpuProgramType_Vertex : eGpuProgramType_Fragment);
		if(!pProgram->CreateFromFile(gsCoreDir + "/programs/" + asName, "main"))
		{
			printf("FAILED to load %s\n", asName.c_str());
			gbFailed = true;
		}
	}
	return pProgram;
}

static tVertexVec Quad(float afX, float afY, float afW, float afH, float afZ, const cColor &aCol, float afU=1)
{
	tVertexVec v;
	v.push_back(cVertex(cVector3f(afX,afY,afZ), cVector2f(0,0), aCol));
	v.push_back(cVertex(cVector3f(afX+afW,afY,afZ), cVector2f(afU,0), aCol));
	v.push_back(cVertex(cVector3f(afX+afW,afY+afH,afZ), cVector2f(afU,afU), aCol));
	v.push_back(cVertex(cVector3f(afX,afY+afH,afZ), cVector2f(0,afU), aCol));
	return v;
}

static void AddBoxSide(iVertexBuffer *apBuffer, const cVector3f &avCenter, const cVector3f &avRight, const cVector3f &avUp, bool abQuads)
{
	const int lFirst = apBuffer->GetVertexNum();
	cVector3f vNormal = cMath::Vector3Cross(avRight, avUp);
	vNormal.Normalise();
	const float vCorners[4][2] = {{-1,-1},{1,-1},{1,1},{-1,1}};
	for(int i=0; i<4; ++i)
	{
		apBuffer->AddVertex(eVertexFlag_Position, avCenter + avRight*vCorners[i][0] + avUp*vCorners[i][1]);
		apBuffer->AddVertex(eVertexFlag_Normal, vNormal);
		apBuffer->AddVertex(eVertexFlag_Texture0, cVector3f(vCorners[i][0]*0.5f+0.5f, vCorners[i][1]*0.5f+0.5f, 0));
		apBuffer->AddColor(eVertexFlag_Color0, cColor(1,1));
	}
	const int vTris[] = {0,1,2,0,2,3};
	for(int i=0; i<(abQuads ? 4 : 6); ++i) apBuffer->AddIndex(lFirst + (abQuads ? i : vTris[i]));
}

static iVertexBuffer* CreateBox(const cVector3f &avPos, float afSize, eVertexBufferUsageType aUsage, bool abQuads=false)
{
	iVertexBuffer *pBuffer = gpGfx->CreateVertexBuffer(
		eVertexFlag_Position | eVertexFlag_Normal | eVertexFlag_Texture0 | eVertexFlag_Color0,
		abQuads ? eVertexBufferDrawType_Quad : eVertexBufferDrawType_Tri, aUsage, 24, 36);
	const float s = afSize;
	AddBoxSide(pBuffer, avPos+cVector3f(0,0,s), cVector3f(s,0,0), cVector3f(0,s,0), abQuads);
	AddBoxSide(pBuffer, avPos+cVector3f(0,0,-s), cVector3f(-s,0,0), cVector3f(0,s,0), abQuads);
	AddBoxSide(pBuffer, avPos+cVector3f(s,0,0), cVector3f(0,0,-s), cVector3f(0,s,0), abQuads);
	AddBoxSide(pBuffer, avPos+cVector3f(-s,0,0), cVector3f(0,0,s), cVector3f(0,s,0), abQuads);
	AddBoxSide(pBuffer, avPos+cVector3f(0,s,0), cVector3f(s,0,0), cVector3f(0,0,-s), abQuads);
	AddBoxSide(pBuffer, avPos+cVector3f(0,-s,0), cVector3f(s,0,0), cVector3f(0,0,s), abQuads);
	pBuffer->Compile(abQuads ? 0 : eVertexCompileFlag_CreateTangents);
	return pBuffer;
}

static void Draw(iVertexBuffer *apBuffer)
{
	apBuffer->Bind();
	apBuffer->Draw();
	apBuffer->UnBind();
}

static cMatrixf ViewMatrix()
{
	return cMath::MatrixMul(cMath::MatrixTranslate(cVector3f(0,-0.3f,-6)),
							cMath::MatrixRotate(cVector3f(0.35f,0.6f,0), eEulerRotationOrder_XYZ));
}

static cMatrixf gmtxProjection;

static void Set3D()
{
	const float fNear = 0.5f, fFar = 50.0f, fTop = fNear*0.55f, fRight = fTop*gvSize.x/gvSize.y;
	cMatrixf mtx(	fNear/fRight,0,0,0,		0,fNear/fTop,0,0,
					0,0,-(fFar+fNear)/(fFar-fNear),-2*fFar*fNear/(fFar-fNear),	0,0,-1,0);
	gmtxProjection = mtx;
	gpGfx->SetMatrix(eMatrix_Projection, mtx);
	gpGfx->SetMatrix(eMatrix_ModelView, ViewMatrix());
	gpGfx->SetDepthTestActive(true);
	gpGfx->SetCullActive(true);
	gpGfx->SetCullMode(eCullMode_Clockwise);
}

static void Set2D()
{
	gpGfx->SetOrthoProjection(gvSize, -1000, 1000);
	gpGfx->SetIdentityMatrix(eMatrix_ModelView);
	gpGfx->SetDepthTestActive(false);
	gpGfx->SetCullActive(false);
}

static void BeginScene(const cColor &aCol = cColor(0.1f,0.15f,0.3f,1))
{
	gpGfx->SetClearColor(aCol);
	gpGfx->SetClearStencilActive(true);
	gpGfx->SetBlendActive(false);
	gpGfx->SetAlphaTestActive(false);
	gpGfx->SetStencilActive(false);
	gpGfx->SetScissorActive(false);
	gpGfx->SetDepthWriteActive(true);
	gpGfx->SetDepthTestFunc(eDepthTestFunc_LessOrEqual);
	gpGfx->SetColorWriteActive(true,true,true,true);
	for(int i=0; i<MAX_TEXTUREUNITS; ++i) gpGfx->SetTexture(i, NULL);
	gpGfx->SetActiveTextureUnit(0);
	gpGfx->SetColor(cColor(1,1));
	gpGfx->ClearScreen();
	Set2D();
}

static void EndScene(const char *apName, float afGamma=1)
{
	gpGfx->SaveScreenToBMP(gsOutputDir + "/" + apName + ".bmp");
	gpGfx->SetGammaCorrection(afGamma);
	gpGfx->SwapBuffers();
	printf("%s\n", apName);
	fflush(stdout);
}

//////////////////////////////////////////////////////////////////////////
// SCENES
//////////////////////////////////////////////////////////////////////////

struct cTextures
{
	iTexture *mpColor, *mpColorMip, *mpNormal, *mpFalloff, *mpSpot, *mpReject, *mpCube, *mpRect;
};
static cTextures gTex;

static void SceneFlat()
{
	BeginScene();
	gpGfx->SetTexture(0, gTex.mpColorMip);
	gpGfx->DrawQuad(Quad(20,20,200,150,0,cColor(1,1)));
	gpGfx->DrawQuad(Quad(240,20,20,20,0,cColor(1,1)));
	gpGfx->DrawRect(cVector2f(240,60), cVector2f(100,60), 0);

	gpGfx->SetBlendActive(true);
	for(int i=0; i<6; ++i)
	{
		const eBlendFunc vFuncs[6][2] = {
			{eBlendFunc_SrcAlpha,eBlendFunc_OneMinusSrcAlpha}, {eBlendFunc_One,eBlendFunc_One},
			{eBlendFunc_DestColor,eBlendFunc_Zero}, {eBlendFunc_DestColor,eBlendFunc_SrcColor},
			{eBlendFunc_DestAlpha,eBlendFunc_One}, {eBlendFunc_OneMinusDestColor,eBlendFunc_OneMinusSrcColor} };
		gpGfx->SetBlendFunc(vFuncs[i][0], vFuncs[i][1]);
		gpGfx->DrawQuad(Quad(20.0f+125*i,140,115,115,0,cColor(1,0.7f,0.5f,0.7f),2));
	}
	gpGfx->SetBlendFuncSeparate(eBlendFunc_One, eBlendFunc_Zero, eBlendFunc_Zero, eBlendFunc_One);
	gpGfx->DrawQuad(Quad(360,20,100,100,0,cColor(1,1)));
	gpGfx->SetBlendActive(false);

	gpGfx->SetTexture(0, gTex.mpRect);
	tVertexVec vRect = Quad(480,20,100,100,0,cColor(1,1));
	for(int i=0; i<4; ++i) vRect[i].tex = vRect[i].tex * 64.0f;
	gpGfx->DrawQuad(vRect);
	gpGfx->SetTexture(0, gTex.mpFalloff);
	gpGfx->DrawQuad(Quad(600,20,100,100,0,cColor(1,1)));

	// Every alpha test function
	gpGfx->SetTexture(0, gTex.mpColor);
	gpGfx->SetAlphaTestActive(true);
	for(int i=0; i<eAlphaTestFunc_LastEnum; ++i)
	{
		gpGfx->SetAlphaTestFunc((eAlphaTestFunc)i, 0.6f);
		gpGfx->DrawQuad(Quad(20.0f+95*i,270,85,85,0,cColor(1,1)));
	}
	gpGfx->SetAlphaTestActive(false);

	// Batches with and without color
	tVertexVec vBatch = Quad(20,370,150,90,0,cColor(1,0.8f,0,1));
	for(int i=0; i<4; ++i) { gpGfx->AddVertexToBatch(&vBatch[i]); gpGfx->AddIndexToBatch(i); }
	gpGfx->FlushQuadBatch(eVtxBatchFlag_Position | eVtxBatchFlag_Color0 | eVtxBatchFlag_Texture0);
	gpGfx->SetColor(cColor(0.5f,1,0.5f,1));
	const cVector3f vMove(170,0,0);
	for(int i=0; i<3; ++i) { gpGfx->AddVertexToBatch(&vBatch[i], &vMove); gpGfx->AddIndexToBatch(i); }
	gpGfx->FlushTriBatch(eVtxBatchFlag_Position | eVtxBatchFlag_Texture0);

	// Clip planes, as in the user interface
	gpGfx->PushMatrix(eMatrix_ModelView);
	gpGfx->TranslateMatrix(eMatrix_ModelView, cVector3f(360,370,0));
	gpGfx->SetClipPlane(0, cPlanef(1,0,0,-20));
	gpGfx->SetClipPlane(1, cPlanef(0,-1,0,70));
	gpGfx->SetClipPlaneActive(0, true);
	gpGfx->SetClipPlaneActive(1, true);
	gpGfx->DrawQuad(Quad(0,0,150,90,0,cColor(1,1)));
	gpGfx->SetClipPlaneActive(0, false);
	gpGfx->SetClipPlaneActive(1, false);
	gpGfx->PopMatrix(eMatrix_ModelView);

	// Texture matrix and partial texture updates
	iTexture *pTex = CreateTexture(eTextureTarget_2D, 64, false, 0);
	std::vector<unsigned char> vPixels(32*16*3, 0);
	for(size_t i=0; i<vPixels.size(); i+=3) vPixels[i] = 255;
	gpGfx->SetTexture(0, pTex);
	pTex->SetPixels2D(0, cVector2l(16,8), cVector2l(32,16), eColorDataFormat_BGR, &vPixels[0]);
	gpGfx->SetMatrix(eMatrix_Texture, cMath::MatrixScale(cVector3f(2,1.5f,1)));
	gpGfx->DrawQuad(Quad(530,370,150,90,0,cColor(1,1)));
	gpGfx->SetIdentityMatrix(eMatrix_Texture);
	gpGfx->SetTexture(0, NULL);
	hplDelete(pTex);

	// Lines
	gpGfx->DrawLine(cVector3f(20,480,0), cVector3f(300,590,0), cColor(1,0,0,1));
	gpGfx->DrawLineRect2D(cRect2f(320,480,100,80), 0, cColor(0,1,0,1));
	gpGfx->DrawFilledRect2D(cRect2f(440,480,100,80), 0, cColor(0,0.5f,1,1));
	gpGfx->DrawSphere(cVector3f(620,530,0), 40, cColor(0,1,1,1));
	gpGfx->DrawBoxMaxMin(cVector3f(780,570,0), cVector3f(700,490,0), cColor(1,1,0,1));

	// Clears that only affect a part
	gpGfx->SetScissorActive(true);
	gpGfx->SetScissorRect(cRect2l(710,20,60,40));
	gpGfx->SetClearColor(cColor(1,0,1,1));
	gpGfx->ClearScreen();
	gpGfx->SetScissorRect(cRect2l(710,70,60,40));
	gpGfx->SetColorWriteActive(true,false,false,false);
	gpGfx->ClearScreen();
	gpGfx->SetScissorActive(false);
	gpGfx->SetColorWriteActive(true,true,true,true);

	EndScene("flat", 1.4f);
}

//-----------------------------------------------------------------------

static void SceneTextureEnv()
{
	BeginScene(cColor(0,0));
	for(int i=0; i<eTextureFunc_LastEnum; ++i)
	{
		gpGfx->SetTexture(0, gTex.mpColor);
		gpGfx->SetTexture(1, gTex.mpNormal);
		gpGfx->SetActiveTextureUnit(1);
		gpGfx->SetTextureEnv(eTextureParam_ColorFunc, (eTextureFunc)i);
		if(i < eTextureFunc_Dot3RGB) gpGfx->SetTextureEnv(eTextureParam_AlphaFunc, (eTextureFunc)i);
		gpGfx->SetTextureConstantColor(cColor(0.3f,0.6f,0.9f,0.4f));
		tVector3fVec vUvs;
		vUvs.push_back(cVector3f(0,0,0)); vUvs.push_back(cVector3f(1,0,0));
		vUvs.push_back(cVector3f(1,1,0)); vUvs.push_back(cVector3f(0,1,0));
		gpGfx->DrawQuadMultiTex(Quad(10.0f+98*i,20,90,150,0,cColor(1,0.8f,0.6f,0.9f)), vUvs);

		gpGfx->SetTextureEnv(eTextureParam_ColorSource1, eTextureSource_Constant);
		gpGfx->SetTextureEnv(eTextureParam_ColorOp0, eTextureOp_OneMinusColor);
		gpGfx->SetTextureEnv(eTextureParam_ColorScale, 2);
		gpGfx->DrawQuadMultiTex(Quad(10.0f+98*i,190,90,150,0,cColor(1,0.8f,0.6f,0.9f)), vUvs);
		gpGfx->SetTextureEnv(eTextureParam_ColorSource1, eTextureSource_Primary);
		gpGfx->SetTextureEnv(eTextureParam_ColorOp0, eTextureOp_Alpha);
		gpGfx->SetTextureEnv(eTextureParam_ColorScale, 1);
		gpGfx->DrawQuadMultiTex(Quad(10.0f+98*i,360,90,150,0,cColor(1,0.8f,0.6f,0.9f)), vUvs);

		gpGfx->SetTextureEnv(eTextureParam_ColorSource1, eTextureSource_Previous);
		gpGfx->SetTextureEnv(eTextureParam_ColorOp0, eTextureOp_Color);
		gpGfx->SetTextureEnv(eTextureParam_ColorFunc, eTextureFunc_Modulate);
		gpGfx->SetTextureEnv(eTextureParam_AlphaFunc, eTextureFunc_Modulate);
	}
	EndScene("texture_env");
}

//-----------------------------------------------------------------------

static iVertexBuffer *gpBox = NULL, *gpFloor = NULL, *gpMovingBox = NULL, *gpQuadBox = NULL, *gpShadowBox = NULL;

static void DrawWorld(){ Draw(gpFloor); Draw(gpBox); }

/** Depth and ambient light, as before all light passes */
static void DrawZPass()
{
	iGpuProgram *pVtx = LoadProgram("Diffuse_Color_vp.vert");
	iGpuProgram *pFrag = LoadProgram("Ambient_Color_fp.frag");
	gpGfx->SetTexture(0, gTex.mpColorMip);
	pVtx->SetMatrixf("worldViewProj", eGpuProgramMatrix_ViewProjection, eGpuProgramMatrixOp_Identity);
	pVtx->Bind();
	pFrag->Bind();
	pFrag->SetColor3f("ambientColor", cColor(0.25f,1));
	DrawWorld();
	pFrag->UnBind();
	pVtx->UnBind();
}

static void SetLightTextures()
{
	gpGfx->SetTexture(0, gTex.mpColorMip);
	gpGfx->SetTexture(1, gTex.mpNormal);
	gpGfx->SetTexture(2, gTex.mpCube);
	gpGfx->SetTexture(3, gTex.mpFalloff);
	gpGfx->SetTexture(4, gTex.mpSpot);
	gpGfx->SetTexture(5, gTex.mpReject);
	gpGfx->SetTexture(6, gTex.mpColor);
}

static void ScenePrograms()
{
	// Every pair of programs with the uniforms of the materials
	const char *vPairs[][2] = {
		{"Diffuse_Light_vp.vert", "Diffuse_Light_fp.frag"},
		{"Diffuse_Light_vp.vert", "Bump_Light_fp.frag"},
		{"DiffuseSpec_Light_vp.vert", "DiffuseSpec_Light_fp.frag"},
		{"DiffuseSpec_Light_vp.vert", "BumpSpec_Light_fp.frag"},
		{"DiffuseSpec_Light_vp.vert", "BumpColorSpec_Light_fp.frag"},
		{"Diffuse_Light_Spot_vp.vert", "Diffuse_Light_Spot_fp.frag"},
		{"Diffuse_Light_Spot_vp.vert", "Bump_Light_Spot_fp.frag"},
		{"DiffuseSpec_Light_Spot_vp.vert", "DiffuseSpec_Light_Spot_fp.frag"},
		{"DiffuseSpec_Light_Spot_vp.vert", "BumpSpec_Light_Spot_fp.frag"},
		{"DiffuseSpec_Light_Spot_vp.vert", "BumpColorSpec_Light_Spot_fp.frag"},
		{"Diffuse_Light_Spot_vp.vert", "Diffuse_Light_Spot_fp_pass1.frag"},
		{"Diffuse_Light_Spot_vp.vert", "Diffuse_Light_Spot_fp_pass2.frag"},
		{"Diffuse_Light_Spot_vp.vert", "Bump_Light_Spot_fp_pass2.frag"},
		{"DiffuseSpec_Light_Spot_vp.vert", "DiffuseSpec_Light_Spot_fp_pass2.frag"},
		{"DiffuseSpec_Light_Spot_vp.vert", "BumpSpec_Light_Spot_fp_pass2.frag"},
		{"Bump2D_Light_vp.vert", "Bump2D_Light_fp.frag"},
		{"BumpSpec2D_Light_vp.vert", "BumpSpec2D_Light_fp.frag"},
		{"Diffuse_ColorMul_vp.vert", "Diffuse_Color_fp.frag"},
		{"Fog_Solid_vp.vert", "Fog_Solid_fp.frag"},
		{"Fog_Trans_vp.vert", "Fog_Trans_Alpha_fp.frag"},
		{"Fog_Trans_vp.vert", "Fog_Trans_Mod_fp.frag"},
		{"Fog_Trans_vp.vert", "Fog_Trans_ModX2_fp.frag"},
		{"Water_Fog_vp.vert", "Fog_Trans_Alpha_fp.frag"},
		// Without a fragment program the fixed function pipeline takes over.
		{"Diffuse_EnvMap_Reflect_vp.vert", NULL},
		{"Water_Diffuse_vp.vert", NULL},
		{"Fallback01_Diffuse_Light_p1_vp.vert", NULL},
		{"Fallback01_Diffuse_Light_p2_vp.vert", NULL},
		{"Fallback01_Diffuse_Light_Spot_p2_vp.vert", NULL},
		{"Fallback02_Diffuse_Light_p1_vp.vert", NULL},
		{"Fallback02_Diffuse_Light_p2_vp.vert", NULL},
		{"Fallback02_Diffuse_Light_Spot_p2_vp.vert", NULL},
		{"Fallback02_Diffuse_Light_Spot_p3_vp.vert", NULL},
	};

	const cVector3f vLight(1.5f,2.5f,2.5f), vEye(-3.2f,2.2f,4.6f);
	for(size_t i=0; i<sizeof(vPairs)/sizeof(vPairs[0]); ++i)
	{
		BeginScene(cColor(0,0));
		Set3D();
		DrawZPass();

		const std::string sVertex = vPairs[i][0];
		iGpuProgram *pVtx = LoadProgram(sVertex);
		iGpuProgram *pFrag = vPairs[i][1] ? LoadProgram(vPairs[i][1]) : NULL;

		SetLightTextures();
		if(sVertex.find("Fog") == 0 || sVertex.find("Water_Fog") == 0)
		{
			gpGfx->SetTexture(0, sVertex == "Fog_Solid_vp.vert" ? gTex.mpFalloff : gTex.mpColorMip);
			gpGfx->SetTexture(1, gTex.mpFalloff);
		}
		if(pFrag && std::string(vPairs[i][1]).find("2D_Light") != std::string::npos)
		{
			// Named and numbered in another way than the 3D programs
			gpGfx->SetTexture(0, gTex.mpNormal);
			gpGfx->SetTexture(1, gTex.mpSpot);
			gpGfx->SetTexture(2, gTex.mpColorMip);
		}
		if(pFrag == NULL)
		{
			gpGfx->SetTexture(1, NULL);
			gpGfx->SetTexture(2, NULL);
			for(int u=3; u<7; ++u) gpGfx->SetTexture(u, NULL);
			if(sVertex == "Diffuse_EnvMap_Reflect_vp.vert") gpGfx->SetTexture(1, gTex.mpCube);
			if(sVertex.find("p1_vp") != std::string::npos)
			{
				gpGfx->SetTexture(0, gTex.mpCube);
				gpGfx->SetActiveTextureUnit(0);
				gpGfx->SetTextureEnv(eTextureParam_ColorFunc, eTextureFunc_Dot3RGBA);
				gpGfx->SetTextureEnv(eTextureParam_ColorSource1, eTextureSource_Constant);
				gpGfx->SetTextureConstantColor(cColor(0.5f,0.5f,1,0));
			}
		}

		// Water moves the vertices, all others must hit exactly the same depth.
		gpGfx->SetDepthTestFunc(sVertex.find("Water") == 0 ? eDepthTestFunc_Always : eDepthTestFunc_Equal);
		gpGfx->SetDepthWriteActive(false);
		gpGfx->SetBlendActive(true);
		gpGfx->SetBlendFunc(eBlendFunc_One, eBlendFunc_One);

		cMatrixf mtxSpot = cMath::MatrixMul(cMatrixf(0.5f,0,0,0.5f, 0,0.5f,0,0.5f, 0,0,0.5f,0.5f, 0,0,0,1),
								cMath::MatrixMul(cMatrixf(1.2f,0,0,0, 0,1.2f,0,0, 0,0,-1.1f,-0.2f, 0,0,-1,0),
								cMath::MatrixMul(cMath::MatrixRotate(cVector3f(0.7f,-0.5f,0), eEulerRotationOrder_XYZ),
												cMath::MatrixTranslate(vLight*-1.0f))));

		pVtx->Bind();
		if(pFrag) pFrag->Bind();
		pVtx->SetMatrixf("worldViewProj", eGpuProgramMatrix_ViewProjection, eGpuProgramMatrixOp_Identity);
		pVtx->SetMatrixf("objectWorldMatrix", cMath::MatrixRotateY(0.4f));
		pVtx->SetMatrixf("spotViewProj", mtxSpot);
		pVtx->SetVec3f("LightPos", vLight);
		pVtx->SetVec3f("EyePos", vEye);
		pVtx->SetVec3f("eyeWorldPos", vEye);
		pVtx->SetVec3f("LightDirMul", 0.2f,0.2f,0.2f);
		pVtx->SetVec4f("LightColor", 1,0.9f,0.7f,0.8f);
		pVtx->SetVec4f("colorMul", 0.5f,0.7f,1,1);
		pVtx->SetFloat("LightRadius", 5.0f);
		pVtx->SetFloat("fogStart", 3.0f);
		pVtx->SetFloat("fogEnd", 9.0f);
		pVtx->SetVec3f("fogColor", 0.6f,0.7f,0.8f);
		pVtx->SetFloat("timeCount", 0.0f);
		pVtx->SetFloat("waveHeight", 0.04f);
		DrawWorld();
		if(pFrag) pFrag->UnBind();
		pVtx->UnBind();

		gpGfx->SetActiveTextureUnit(0);
		gpGfx->SetTextureEnv(eTextureParam_ColorFunc, eTextureFunc_Modulate);
		gpGfx->SetTextureEnv(eTextureParam_ColorSource1, eTextureSource_Previous);

		std::string sName = "program_" + sVertex.substr(0, sVertex.size()-5);
		if(pFrag) sName += "_" + std::string(vPairs[i][1]).substr(0, strlen(vPairs[i][1])-5);
		EndScene(sName.c_str());
	}
}

//-----------------------------------------------------------------------

static void SceneShadows(const char *apName="shadows")
{
	BeginScene(cColor(0,0));
	Set3D();
	DrawZPass();

	// Shadow volume of the box: the front caps, the extruded back caps and all
	// edges, which is more than needed but correct with a counting stencil.
	const cVector3f vLight(1.5f,2.5f,2.5f);
	if(gpShadowBox == NULL)
	{
		gpShadowBox = CreateBox(cVector3f(0,0,0), 0.8f, eVertexBufferUsageType_Static);
		gpShadowBox->CreateShadowDouble(true);
	}
	iVertexBuffer *pVolume = gpShadowBox;
	std::vector<unsigned int> vIndices;
	const unsigned int *pIdx = pVolume->GetIndices();
	const float *pPos = pVolume->GetArray(eVertexFlag_Position);
	const unsigned int lDouble = pVolume->GetVertexNum();
	for(int i=0; i<pVolume->GetIndexNum(); i+=3)
	{
		cVector3f p[3];
		for(int j=0; j<3; ++j) p[j] = cVector3f(pPos[pIdx[i+j]*4], pPos[pIdx[i+j]*4+1], pPos[pIdx[i+j]*4+2]);
		cVector3f n = cMath::Vector3Cross(p[1]-p[0], p[2]-p[0]);
		if(cMath::Vector3Dot(n, vLight - p[0]) <= 0) continue;
		const unsigned int a=pIdx[i], b=pIdx[i+1], c=pIdx[i+2];
		const unsigned int vTris[] = { a,b,c, c+lDouble,b+lDouble,a+lDouble,
			a,a+lDouble,b, b,a+lDouble,b+lDouble, b,b+lDouble,c, c,b+lDouble,c+lDouble, c,c+lDouble,a, a,c+lDouble,a+lDouble };
		vIndices.insert(vIndices.end(), vTris, vTris+24);
	}

	iGpuProgram *pExtrude = LoadProgram("ShadowExtrude_vp.vert");
	iGpuProgram *pExtrudeFrag = LoadProgram("ShadowExtrude_fp.frag");
	gpGfx->SetTexture(0, NULL);
	gpGfx->SetDepthWriteActive(false);
	gpGfx->SetDepthTestFunc(eDepthTestFunc_Less);
	gpGfx->SetColorWriteActive(false,false,false,false);
	gpGfx->SetCullActive(false);
	gpGfx->SetStencilActive(true);
	gpGfx->SetStencilTwoSide(eStencilFunc_Always, eStencilFunc_Always, 0, 0xFF,
							eStencilOp_Keep, eStencilOp_DecrementWrap, eStencilOp_Keep,
							eStencilOp_Keep, eStencilOp_IncrementWrap, eStencilOp_Keep);
	pExtrude->Bind();
	pExtrudeFrag->Bind();
	pExtrude->SetMatrixf("worldViewProj", eGpuProgramMatrix_ViewProjection, eGpuProgramMatrixOp_Identity);
	pExtrude->SetVec3f("lightPosition", vLight);
	pVolume->Bind();
	pVolume->DrawIndices(&vIndices[0], (int)vIndices.size());
	pVolume->UnBind();
	pExtrudeFrag->UnBind();
	pExtrude->UnBind();
	gpGfx->SetStencilTwoSide(false);

	// Light where the stencil is untouched, only inside of a scissor rect
	gpGfx->SetStencil(eStencilFunc_Equal, 0, 0xFF, eStencilOp_Keep, eStencilOp_Keep, eStencilOp_Keep);
	gpGfx->SetColorWriteActive(true,true,true,true);
	gpGfx->SetCullActive(true);
	gpGfx->SetDepthTestFunc(eDepthTestFunc_Equal);
	gpGfx->SetScissorActive(true);
	gpGfx->SetScissorRect(cRect2l(60,50,680,500));
	gpGfx->SetBlendActive(true);
	gpGfx->SetBlendFunc(eBlendFunc_One, eBlendFunc_One);
	SetLightTextures();
	iGpuProgram *pVtx = LoadProgram("DiffuseSpec_Light_vp.vert"), *pFrag = LoadProgram("BumpSpec_Light_fp.frag");
	pVtx->Bind();
	pFrag->Bind();
	pVtx->SetMatrixf("worldViewProj", eGpuProgramMatrix_ViewProjection, eGpuProgramMatrixOp_Identity);
	pVtx->SetVec3f("LightPos", vLight);
	pVtx->SetVec3f("EyePos", -3.2f,2.2f,4.6f);
	pVtx->SetVec3f("LightDirMul", 0.2f,0.2f,0.2f);
	pVtx->SetVec4f("LightColor", 1,0.9f,0.7f,0.8f);
	DrawWorld();
	pFrag->UnBind();
	pVtx->UnBind();
	gpGfx->SetStencilActive(false);
	gpGfx->SetScissorActive(false);
	EndScene(apName);
}

//-----------------------------------------------------------------------

static void ScenePostEffects()
{
	const cVector2l vScreen((int)gpGfx->GetScreenSize().x, (int)gpGfx->GetScreenSize().y);
	iTexture *pScreen = gpGfx->CreateTexture(vScreen, 32, cColor(0,0), false, eTextureType_Normal, eTextureTarget_Rect);
	iTexture *pSmall = gpGfx->CreateTexture(cVector2l(256,256), 32, cColor(0,0), false, eTextureType_Normal, eTextureTarget_2D);

	struct { const char *mpVertex, *mpFragment; } vEffects[] = {
		{"PostEffect_Blur_vp.vert", "PostEffect_Blur_Rect_fp.frag"},
		{"PostEffect_Blur_vp.vert", "PostEffect_Blur_2D_fp.frag"},
		{"PostEffect_Blur_vp.vert", "PostEffect_Fallback01_Blur_Rect_fp.frag"},
		{"PostEffect_Blur_vp.vert", "PostEffect_Fallback01_Blur_2D_fp.frag"},
		{"PostEffect_Bloom_vp.vert", "PostEffect_Bloom_fp.frag"},
		{"PostEffect_Offset_vp.vert", "PostEffect_Offset_fp.frag"},
		{"PostEffect_DoF_vp.vert", "PostEffect_DoF_fp.frag"},
		{"PostEffect_Motion_vp.vert", "PostEffect_Motion_fp.frag"},
		{"PostEffect_Motion_vp.vert", "PostEffect_Motion_staticloop_fp.frag"},
		{"refract_vp.vert", "refract_fp.frag"},
		{"refract_vp.vert", "refract_special_fp.frag"},
		{"refract_water_vp.vert", "refract_water_fp.frag"},
	};
	for(size_t i=0; i<sizeof(vEffects)/sizeof(vEffects[0]); ++i)
	{
		BeginScene();
		Set3D();
		DrawZPass();
		gpGfx->CopyContextToTexure(pScreen, 0, vScreen);
		gpGfx->CopyContextToTexure(pSmall, cVector2l(200,150), cVector2l(200,180), cVector2l(20,30));

		const std::string sFragment = vEffects[i].mpFragment;
		const bool bGeometry = sFragment.find("refract") == 0 || sFragment.find("Motion") != std::string::npos ||
								sFragment.find("DoF") != std::string::npos;
		iGpuProgram *pVtx = LoadProgram(vEffects[i].mpVertex), *pFrag = LoadProgram(sFragment);

		for(int u=0; u<4; ++u) gpGfx->SetTexture(u, NULL);
		gpGfx->SetTexture(0, sFragment.find("Blur_2D") != std::string::npos ? pSmall : pScreen);
		gpGfx->SetTexture(1, sFragment.find("refract") == 0 ? gTex.mpNormal :
							(sFragment.find("DoF") != std::string::npos || sFragment.find("Bloom") != std::string::npos ? pSmall : gTex.mpNormal));
		gpGfx->SetTexture(2, gTex.mpColorMip);

		if(!bGeometry) Set2D();
		gpGfx->SetDepthTestFunc(eDepthTestFunc_LessOrEqual);
		pVtx->Bind();
		pFrag->Bind();
		pVtx->SetMatrixf("worldViewProj", eGpuProgramMatrix_ViewProjection, eGpuProgramMatrixOp_Identity);
		const cMatrixf mtxPrevView = cMath::MatrixMul(cMath::MatrixTranslate(cVector3f(0.3f,0.1f,0)), ViewMatrix());
		pVtx->SetMatrixf("modelView", eGpuProgramMatrix_View, eGpuProgramMatrixOp_Identity);
		pVtx->SetMatrixf("prevModelView", mtxPrevView);
		pVtx->SetMatrixf("prevWorldViewProj", cMath::MatrixMul(gmtxProjection, mtxPrevView));
		pVtx->SetFloat("xOffset", 3.0f);
		pVtx->SetFloat("yOffset", 2.0f);
		pVtx->SetFloat("amount", 2.0f);
		pVtx->SetVec3f("planes", 4,6,9);
		pVtx->SetFloat("blurScale", 1.0f);
		pFrag->SetVec2f("halfScreenSize", vScreen.x*0.5f, vScreen.y*0.5f);
		pFrag->SetVec2f("screenSize", (float)vScreen.x, (float)vScreen.y);
		pFrag->SetFloat("scale", 10.0f);
		pFrag->SetFloat("t", 0.4f);
		pFrag->SetVec3f("planes", 4,6,9);
		pFrag->SetFloat("maxBlur", 0.8f);
		if(bGeometry) DrawWorld();
		else
		{
			tVertexVec vQuad = Quad(0,0,gvSize.x,gvSize.y,0,cColor(1,1));
			const float fScaleX = sFragment.find("2D") != std::string::npos ? 1.0f : (float)vScreen.x;
			const float fScaleY = sFragment.find("2D") != std::string::npos ? 1.0f : (float)vScreen.y;
			tVector3fVec vUvs;
			for(int c=0; c<4; ++c)
			{
				vQuad[c].tex.y = 1 - vQuad[c].tex.y;
				vUvs.push_back(vQuad[c].tex);
				vQuad[c].tex.x *= fScaleX;
				vQuad[c].tex.y *= fScaleY;
			}
			gpGfx->DrawQuadMultiTex(vQuad, vUvs);
		}
		pFrag->UnBind();
		pVtx->UnBind();
		EndScene(("effect_" + sFragment.substr(0, sFragment.size()-5)).c_str());
	}
	for(int u=0; u<4; ++u) gpGfx->SetTexture(u, NULL);
	hplDelete(pScreen);
	hplDelete(pSmall);
}

//-----------------------------------------------------------------------

static void SceneDynamic()
{
	// Data that changes from frame to frame and in the middle of a frame
	for(int lFrame=0; lFrame<5; ++lFrame)
	{
		BeginScene();
		Set3D();
		gpGfx->SetTexture(0, gTex.mpColorMip);
		Draw(gpFloor);
		for(int i=0; i<3; ++i)
		{
			gpMovingBox->Transform(cMath::MatrixTranslate(cVector3f(i==0 ? 0.05f*lFrame - 1.2f : 1.2f, 0, 0)));
			Draw(gpMovingBox);
		}
		gpMovingBox->Transform(cMath::MatrixTranslate(cVector3f(-0.05f*lFrame - 1.2f, 0, 0)));

		// Buffers with quads, only a part of them and drawn as lines
		gpGfx->PushMatrix(eMatrix_ModelView);
		gpGfx->TranslateMatrix(eMatrix_ModelView, cVector3f(0,1.5f,0));
		gpGfx->RotateMatrix(eMatrix_ModelView, cVector3f(0,1,0));
		gpGfx->ScaleMatrix(eMatrix_ModelView, cVector3f(1,0.5f,1));
		gpQuadBox->SetElementNum(16);
		Draw(gpQuadBox);
		gpQuadBox->SetElementNum(-1);
		gpGfx->SetTexture(0, NULL);
		gpGfx->TranslateMatrix(eMatrix_ModelView, cVector3f(1.5f,0,0));
		gpQuadBox->Bind();
		gpQuadBox->Draw(eVertexBufferDrawType_Lines);
		gpGfx->PopMatrix(eMatrix_ModelView);
		if(lFrame < 4) gpGfx->SwapBuffers();
	}
	EndScene("dynamic");
}

//-----------------------------------------------------------------------

static void SceneQueries()
{
	iOcclusionQuery *vQueries[3];
	BeginScene();
	Set3D();
	Draw(gpBox);
	for(int i=0; i<3; ++i)
	{
		vQueries[i] = gpGfx->CreateOcclusionQuery();
		gpGfx->SetDepthTestFunc(i==2 ? eDepthTestFunc_Greater : eDepthTestFunc_LessOrEqual);
		gpGfx->SetDepthTestActive(i != 0);
		vQueries[i]->Begin();
		Draw(gpFloor);
		vQueries[i]->End();
	}
	EndScene("queries");
	for(int i=0; i<3; ++i)
	{
		while(!vQueries[i]->FetchResults());
		printf("  samples %d: %u\n", i, vQueries[i]->GetSampleCount());
		gpGfx->DestroyOcclusionQuery(vQueries[i]);
	}
}

//////////////////////////////////////////////////////////////////////////
// MAIN
//////////////////////////////////////////////////////////////////////////

static int Run(const std::string &asBackend, int alSamples)
{
	if(!SDL_Init(SDL_INIT_VIDEO))
	{
		printf("SDL_Init failed: %s\n", SDL_GetError());
		return 1;
	}

	if(asBackend == "opengl") gpGfx = hplNew( cLowLevelGraphicsSDL, () );
#ifdef PENUMBRA_WITH_VULKAN
	else if(asBackend == "vulkan") gpGfx = CreateGraphicsNVRHI(false);
#endif
	if(gpGfx == NULL)
	{
		printf("The backend '%s' is not available\n", asBackend.c_str());
		return 1;
	}
	if(!gpGfx->Init((int)gvSize.x, (int)gvSize.y, 32, 0, alSamples, "Render test")) return 1;
	gpGfx->SetVirtualSize(gvSize);

	gTex.mpColor = CreateTexture(eTextureTarget_2D, 64, false, 0);
	gTex.mpColorMip = CreateTexture(eTextureTarget_2D, 64, true, 0);
	gTex.mpColorMip->SetFilter(eTextureFilter_Trilinear);
	gTex.mpNormal = CreateTexture(eTextureTarget_2D, 64, true, 1);
	gTex.mpFalloff = CreateTexture(eTextureTarget_1D, 64, false, 2);
	gTex.mpFalloff->SetWrapS(eTextureWrap_ClampToEdge);
	gTex.mpSpot = CreateTexture(eTextureTarget_2D, 64, false, 3);
	gTex.mpSpot->SetWrapS(eTextureWrap_ClampToBorder);
	gTex.mpSpot->SetWrapT(eTextureWrap_ClampToBorder);
	gTex.mpReject = CreateTexture(eTextureTarget_1D, 64, false, 4);
	gTex.mpReject->SetWrapS(eTextureWrap_ClampToEdge);
	gTex.mpCube = CreateNormalizationMap();
	gTex.mpRect = CreateTexture(eTextureTarget_Rect, 64, false, 0);

	gpBox = CreateBox(cVector3f(0,0,0), 0.8f, eVertexBufferUsageType_Static);
	gpFloor = CreateBox(cVector3f(0,-3.8f,0), 3.0f, eVertexBufferUsageType_Static);
	gpMovingBox = CreateBox(cVector3f(0,0,0), 0.4f, eVertexBufferUsageType_Dynamic);
	gpQuadBox = CreateBox(cVector3f(0,0,0), 0.5f, eVertexBufferUsageType_Static, true);

	SceneFlat();
	SceneTextureEnv();
	ScenePrograms();
	SceneShadows();
	ScenePostEffects();
	SceneDynamic();
	SceneQueries();

	SDL_SetWindowSize(gpGfx->GetWindow(), 640, 480);
	SDL_SyncWindow(gpGfx->GetWindow());
	SDL_PumpEvents();
	gpGfx->RefreshScreenSize();
	SceneShadows("shadows_resized");
	gpGfx->ToggleFullscreen();
	SceneShadows("shadows_fullscreen");
	gpGfx->ToggleFullscreen();
	SceneShadows("shadows_windowed");

	// Leave nothing behind, this also tests the shutdown.
	iTexture *vTextures[] = { gTex.mpColor, gTex.mpColorMip, gTex.mpNormal, gTex.mpFalloff, gTex.mpSpot,
								gTex.mpReject, gTex.mpCube, gTex.mpRect };
	for(size_t i=0; i<sizeof(vTextures)/sizeof(vTextures[0]); ++i) hplDelete(vTextures[i]);
	iVertexBuffer *vBuffers[] = { gpBox, gpFloor, gpMovingBox, gpQuadBox, gpShadowBox };
	for(size_t i=0; i<sizeof(vBuffers)/sizeof(vBuffers[0]); ++i) hplDelete(vBuffers[i]);
	for(std::map<std::string, iGpuProgram*>::iterator it=gmapPrograms.begin(); it!=gmapPrograms.end(); ++it) hplDelete(it->second);
	hplDelete(gpGfx);
	SDL_Quit();
	printf("done\n");

	return gbFailed ? 1 : 0;
}

//-----------------------------------------------------------------------

static int CompareDirectories(const char *apDir, const char *apOther)
{
	int lNum = 0;
	char **ppFiles = SDL_GlobDirectory(apDir, "*.bmp", 0, &lNum);
	if(ppFiles == NULL) return 2;

	// Differences up to this are normal, every driver filters a bit differently.
	const int lTolerance = 6;
	int lBad = 0;
	for(int i=0; i<lNum; ++i)
	{
		SDL_Surface *vSurfaces[2];
		vSurfaces[0] = SDL_LoadBMP((std::string(apDir) + "/" + ppFiles[i]).c_str());
		vSurfaces[1] = SDL_LoadBMP((std::string(apOther) + "/" + ppFiles[i]).c_str());
		for(int s=0; s<2; ++s)
		{
			if(vSurfaces[s] == NULL) continue;
			SDL_Surface *pConverted = SDL_ConvertSurface(vSurfaces[s], SDL_PIXELFORMAT_RGBA32);
			SDL_DestroySurface(vSurfaces[s]);
			vSurfaces[s] = pConverted;
		}
		SDL_Surface *pA = vSurfaces[0], *pB = vSurfaces[1];
		if(pA == NULL || pB == NULL || pA->w != pB->w || pA->h != pB->h)
		{
			printf("MISSING  %s\n", ppFiles[i]);
			++lBad;
			continue;
		}

		int lMax = 0, lOver = 0;
		double fSum = 0;
		SDL_Surface *pDiff = SDL_CreateSurface(pA->w, pA->h, SDL_PIXELFORMAT_RGBA32);
		for(int y=0; y<pA->h; ++y)
			for(int x=0; x<pA->w; ++x)
			{
				const unsigned char *a = (unsigned char*)pA->pixels + y*pA->pitch + x*4;
				const unsigned char *b = (unsigned char*)pB->pixels + y*pB->pitch + x*4;
				unsigned char *d = (unsigned char*)pDiff->pixels + y*pDiff->pitch + x*4;
				int lPixel = 0;
				for(int c=0; c<3; ++c)
				{
					const int lDiff = abs((int)a[c] - (int)b[c]);
					lPixel = cMath::Max(lPixel, lDiff);
					fSum += lDiff;
					d[c] = (unsigned char)cMath::Min(lDiff*8, 255);
				}
				d[3] = 255;
				lMax = cMath::Max(lMax, lPixel);
				if(lPixel > lTolerance) ++lOver;
			}
		const double fPercent = 100.0 * lOver / (pA->w*pA->h);
		const bool bOk = fPercent < 1.0;
		if(!bOk) ++lBad;
		printf("%s  %-75s max %3d  mean %6.3f  over %6.3f%%\n", bOk ? "ok      " : "DIFFERS ", ppFiles[i], lMax,
				fSum / (pA->w*pA->h*3.0), fPercent);
		if(lOver) SDL_SaveBMP(pDiff, (std::string(apOther) + "/diff_" + ppFiles[i]).c_str());
		SDL_DestroySurface(pDiff);
		SDL_DestroySurface(pA);
		SDL_DestroySurface(pB);
	}
	SDL_free(ppFiles);
	printf("%d of %d pictures differ\n", lBad, lNum);
	return lBad ? 1 : 0;
}

//-----------------------------------------------------------------------

int hplMain(const tString &asCommandLine)
{
	std::vector<std::string> vArgs;
	std::istringstream line(asCommandLine);
	for(std::string sArg; line >> sArg; ) vArgs.push_back(sArg);

	int lResult = 2;
	if(vArgs.size() == 3 && vArgs[0] == "compare")
	{
		lResult = CompareDirectories(vArgs[1].c_str(), vArgs[2].c_str());
	}
	else if(vArgs.size() == 4 && (vArgs[0] == "world" || vArgs[0] == "lights"))
	{
		lResult = RunWorldTest(vArgs[0], vArgs[1], vArgs[2], vArgs[3]);
	}
	else if(vArgs.size() >= 3)
	{
		gsCoreDir = vArgs[1];
		gsOutputDir = vArgs[2];
		lResult = Run(vArgs[0], vArgs.size() > 3 ? atoi(vArgs[3].c_str()) : 0);
	}
	else
	{
		printf("Usage: PenumbraRenderTest <opengl|vulkan> <core directory> <output directory> [samples]\n"
				"       PenumbraRenderTest world <opengl|vulkan|raytracing|effects|modern> <core directory> <output directory>\n"
				"       PenumbraRenderTest lights <opengl|vulkan|raytracing|effects|modern> <core directory> <output directory>\n"
				"       PenumbraRenderTest compare <directory A> <directory B>\n");
	}
	fflush(stdout);
	return lResult;
}
