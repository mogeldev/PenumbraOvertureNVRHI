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
#include "Implementation/NVRHI/LowLevelGraphicsNVRHI.h"

#include "Implementation/NVRHI/CreateGraphicsNVRHI.h"
#include "Implementation/NVRHI/OcclusionQueryNVRHI.h"
#include "Implementation/NVRHI/TextureNVRHI.h"
#include "Implementation/NVRHI/VertexBufferNVRHI.h"
#include "Implementation/SDLBitmap2D.h"
#include "Math/Math.h"
#include "System/LowLevelSystem.h"

#include <nvrhi/utils.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace hpl {

	static_assert(sizeof(cVertexStateNVRHI) == 608, "Has to match VertexCommon.glsl");
	static_assert(sizeof(cFragmentStateNVRHI) == 368, "Has to match FragmentCommon.glsl");

	// Every draw call can need a new version of each constant buffer. A version is
	// free again when the GPU is done with its command list.
	static const int klMaxDrawsPerCommandList = 4096;
	static const int klMaxCommandListsInFlight = 3;
	static const int klConstantVersions = klMaxDrawsPerCommandList * (klMaxCommandListsInFlight + 1);

	static const size_t klMaxPendingUpload = 64 * 1024 * 1024;

	// 3 position, 4 color, 3 texture coordinate and 3 normal floats
	static const int klBatchStride = 13;

	// Binding slots of the textures, see TranslateShader.cmake
	static const int klCubeSlot = 8;
	static const int klVolumeSlot = 16;
	// See FragmentCommon.glsl
	static const int klExposureSlot = 20;
	// See VertexCommon.glsl
	static const int klParticleLightSlot = 21;

	//////////////////////////////////////////////////////////////////////////
	// CONVERSION
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	static int GetTriangleNum(nvrhi::PrimitiveType aType, int alVertexNum)
	{
		switch(aType)
		{
		case nvrhi::PrimitiveType::TriangleList:	return alVertexNum / 3;
		case nvrhi::PrimitiveType::TriangleStrip:
		case nvrhi::PrimitiveType::TriangleFan:		return alVertexNum - 2;
		default:									return 0;
		}
	}

	//-----------------------------------------------------------------------

	static nvrhi::BlendFactor ToBlendFactor(unsigned char alFunc)
	{
		switch(alFunc)
		{
		case eBlendFunc_Zero:					return nvrhi::BlendFactor::Zero;
		case eBlendFunc_One:					return nvrhi::BlendFactor::One;
		case eBlendFunc_SrcColor:				return nvrhi::BlendFactor::SrcColor;
		case eBlendFunc_OneMinusSrcColor:		return nvrhi::BlendFactor::InvSrcColor;
		case eBlendFunc_DestColor:				return nvrhi::BlendFactor::DstColor;
		case eBlendFunc_OneMinusDestColor:		return nvrhi::BlendFactor::InvDstColor;
		case eBlendFunc_SrcAlpha:				return nvrhi::BlendFactor::SrcAlpha;
		case eBlendFunc_OneMinusSrcAlpha:		return nvrhi::BlendFactor::InvSrcAlpha;
		case eBlendFunc_DestAlpha:				return nvrhi::BlendFactor::DstAlpha;
		case eBlendFunc_OneMinusDestAlpha:		return nvrhi::BlendFactor::InvDstAlpha;
		case eBlendFunc_SrcAlphaSaturate:		return nvrhi::BlendFactor::SrcAlphaSaturate;
		}
		return nvrhi::BlendFactor::One;
	}

	// eDepthTestFunc, eStencilFunc and eAlphaTestFunc have the same order.
	static nvrhi::ComparisonFunc ToComparison(unsigned char alFunc)
	{
		switch(alFunc)
		{
		case eDepthTestFunc_Never:			return nvrhi::ComparisonFunc::Never;
		case eDepthTestFunc_Less:			return nvrhi::ComparisonFunc::Less;
		case eDepthTestFunc_LessOrEqual:	return nvrhi::ComparisonFunc::LessOrEqual;
		case eDepthTestFunc_Greater:		return nvrhi::ComparisonFunc::Greater;
		case eDepthTestFunc_GreaterOrEqual:	return nvrhi::ComparisonFunc::GreaterOrEqual;
		case eDepthTestFunc_Equal:			return nvrhi::ComparisonFunc::Equal;
		case eDepthTestFunc_NotEqual:		return nvrhi::ComparisonFunc::NotEqual;
		}
		return nvrhi::ComparisonFunc::Always;
	}

	static nvrhi::StencilOp ToStencilOp(unsigned char alOp)
	{
		switch(alOp)
		{
		case eStencilOp_Zero:			return nvrhi::StencilOp::Zero;
		case eStencilOp_Replace:		return nvrhi::StencilOp::Replace;
		case eStencilOp_Increment:		return nvrhi::StencilOp::IncrementAndClamp;
		case eStencilOp_Decrement:		return nvrhi::StencilOp::DecrementAndClamp;
		case eStencilOp_Invert:			return nvrhi::StencilOp::Invert;
		case eStencilOp_IncrementWrap:	return nvrhi::StencilOp::IncrementAndWrap;
		case eStencilOp_DecrementWrap:	return nvrhi::StencilOp::DecrementAndWrap;
		}
		return nvrhi::StencilOp::Keep;
	}

	//-----------------------------------------------------------------------

	static const cMatrixNVRHI gIdentity = {{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};

	static cMatrixNVRHI Multiply(const cMatrixNVRHI &aA, const cMatrixNVRHI &aB)
	{
		cMatrixNVRHI result;
		for(int col=0; col<4; ++col)
			for(int row=0; row<4; ++row)
			{
				float v = 0.0f;
				for(int k=0; k<4; ++k) v += aA.m[k*4 + row] * aB.m[col*4 + k];
				result.m[col*4 + row] = v;
			}
		return result;
	}

	static cMatrixNVRHI Transpose(const cMatrixNVRHI &aA)
	{
		cMatrixNVRHI result;
		for(int col=0; col<4; ++col)
			for(int row=0; row<4; ++row) result.m[col*4 + row] = aA.m[row*4 + col];
		return result;
	}

	/** A matrix that can not be inverted is not changed. */
	static cMatrixNVRHI Invert(const cMatrixNVRHI &aA)
	{
		double a[4][8];
		for(int row=0; row<4; ++row)
			for(int col=0; col<4; ++col)
			{
				a[row][col] = aA.m[col*4 + row];
				a[row][col+4] = row == col ? 1.0 : 0.0;
			}

		for(int pivot=0; pivot<4; ++pivot)
		{
			int best = pivot;
			for(int row=pivot+1; row<4; ++row)
				if(std::fabs(a[row][pivot]) > std::fabs(a[best][pivot])) best = row;
			if(std::fabs(a[best][pivot]) < 1.0e-12) return aA;
			if(best != pivot) for(int col=0; col<8; ++col) std::swap(a[pivot][col], a[best][col]);

			const double divisor = a[pivot][pivot];
			for(int col=0; col<8; ++col) a[pivot][col] /= divisor;
			for(int row=0; row<4; ++row)
			{
				if(row == pivot) continue;
				const double factor = a[row][pivot];
				for(int col=0; col<8; ++col) a[row][col] -= factor * a[pivot][col];
			}
		}

		cMatrixNVRHI result;
		for(int row=0; row<4; ++row)
			for(int col=0; col<4; ++col) result.m[col*4 + row] = (float)a[row][col+4];
		return result;
	}

	//-----------------------------------------------------------------------

	iLowLevelGraphicsWindowSDL* CreateGraphicsNVRHI(bool abRayTracing)
	{
		if(!cLowLevelGraphicsNVRHI::IsSupported()) return NULL;
		return hplNew( cLowLevelGraphicsNVRHI, (abRayTracing) );
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cLowLevelGraphicsNVRHI::cLowLevelGraphicsNVRHI(bool abRayTracing) : mContext(abRayTracing)
	{
		mlCommandListId = 1;
		mlFrame = 1;
		mlPendingUpload = 0;
		mbQueryActive = false;
		mbVsync = false;
		mlMultisampling = 0;
		mfGammaCorrection = 1.0f;
		mvJitter = cVector2f(0,0);
		mlDrawsInCommandList = 0;
		mPresentFormat = nvrhi::Format::UNKNOWN;

		// The same start values as in an OpenGL context after setup.
		memset(&mState, 0, sizeof(mState));
		mState.mlSrcColor = mState.mlSrcAlpha = eBlendFunc_One;
		mState.mlDestColor = mState.mlDestAlpha = eBlendFunc_Zero;
		mState.mlColorMask = 0xF;
		mState.mbDepthTest = true;
		mState.mbDepthWrite = true;
		mState.mlDepthFunc = eDepthTestFunc_LessOrEqual;
		mState.mbFrontIsCCW = true;
		mState.mlStencilMask = 0xFF;
		for(int i=0; i<2; ++i)
		{
			mState.mvStencil[i].mlFunc = eStencilFunc_Always;
			mState.mvStencil[i].mlFail = eStencilOp_Keep;
			mState.mvStencil[i].mlDepthFail = eStencilOp_Keep;
			mState.mvStencil[i].mlPass = eStencilOp_Keep;
		}
		mlStencilRef = 0;
		mbScissor = false;

		mClearColor = cColor(0,0);
		mfClearDepth = 1.0f;
		mlClearStencil = 0;
		mbClearColor = true;
		mbClearDepth = true;
		mbClearStencil = false;

		memset(&mVertexState, 0, sizeof(mVertexState));
		memset(&mWrittenVertexState, 0, sizeof(mWrittenVertexState));
		memset(&mFragmentState, 0, sizeof(mFragmentState));
		memset(&mWrittenFragmentState, 0, sizeof(mWrittenFragmentState));
		for(int i=0; i<4; ++i) mVertexState.mvCurrentColor[i] = 1.0f;
		mVertexState.mvCurrentNormal[2] = 1.0f;
		for(int i=0; i<5; ++i) mVertexState.mvCurrentTexCoord[i][3] = 1.0f;
		mFragmentState.mlAlphaFunc = eAlphaTestFunc_Always;
		for(int i=0; i<klFixedUnitsNVRHI; ++i)
		{
			int *pEnv = mFragmentState.mvTextureEnv[i];
			pEnv[eTextureParam_ColorFunc] = pEnv[eTextureParam_AlphaFunc] = eTextureFunc_Modulate;
			pEnv[eTextureParam_ColorSource0] = pEnv[eTextureParam_AlphaSource0] = eTextureSource_Texture;
			pEnv[eTextureParam_ColorSource1] = pEnv[eTextureParam_AlphaSource1] = eTextureSource_Previous;
			pEnv[eTextureParam_ColorSource2] = pEnv[eTextureParam_AlphaSource2] = eTextureSource_Constant;
			pEnv[eTextureParam_ColorOp0] = pEnv[eTextureParam_ColorOp1] = eTextureOp_Color;
			pEnv[eTextureParam_ColorOp2] = eTextureOp_Alpha;
			pEnv[eTextureParam_AlphaOp0] = pEnv[eTextureParam_AlphaOp1] = pEnv[eTextureParam_AlphaOp2] = eTextureOp_Alpha;
			pEnv[eTextureParam_ColorScale] = pEnv[eTextureParam_AlphaScale] = 1;
		}
		mbConstantsLost = true;
		mvWrittenPrograms[0] = mvWrittenPrograms[1] = NULL;

		mvModelView.push_back(gIdentity);
		mvProjection.push_back(gIdentity);

		mlActiveUnit = 0;
		for(cTextureUnit &unit : mvUnits)
		{
			for(cTextureNVRHI *&pBound : unit.mvBound) pBound = NULL;
			unit.mEnabled = eTextureTarget_LastEnum;
			unit.mpCurrent = NULL;
			unit.mvMatrixStack.push_back(gIdentity);
		}

		mpVertexProgram = NULL;
		mpFragmentProgram = NULL;

		mpBoundBuffer = NULL;
		mbBoundArraysOutdated = false;

		memset(&mLastPipelineState, 0, sizeof(mLastPipelineState));
		mpLastPipeline = NULL;
		memset(&mLastBindingKey, 0, sizeof(mLastBindingKey));
		mpLastBindingSet = NULL;
	}

	//-----------------------------------------------------------------------

	cLowLevelGraphicsNVRHI::~cLowLevelGraphicsNVRHI()
	{
		if(mpCommandList)
		{
			// The command list and its last commands keep each other alive until
			// the commands are collected.
			mpCommandList->close();
			GetDevice()->executeCommandList(mpCommandList);
			mContext.WaitIdle();
			GetDevice()->runGarbageCollection();
		}
		// The members let go of all resources now, the device is the last of them.
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cLowLevelGraphicsNVRHI::Init(int alWidth, int alHeight, int alBpp, int alWindowMode,
									int alMultisampling, const tString& asWindowCaption)
	{
		if(!CreateSDLWindow(alWidth, alHeight, alBpp, alWindowMode, asWindowCaption, SDL_WINDOW_VULKAN))
			return false;

		Log(" Setting up Vulkan\n");
		if(!mContext.Init(mpWindow, mbVsync))
		{
			FatalError("Unable to set up Vulkan. Set RenderBackend to OpenGL in the Graphics section of the settings to use OpenGL.\n");
			return false;
		}
		mpGeometryHeap.reset(new cGeometryHeapNVRHI(&mContext));
		mStats.msDevice = tString("Vulkan, ") + mContext.GetDeviceName();

		mlMultisampling = alMultisampling > 1 ? mContext.GetMaxSamples(alMultisampling) : 0;
		if(mlMultisampling < 2) mlMultisampling = 0;
		if(alMultisampling > 0) Log("  Multisampling: %d samples (wanted %d)\n", mlMultisampling, alMultisampling);

		RefreshScreenSize();
		if(!CreateSharedResources() || !CreateRenderTargets())
		{
			FatalError("Unable to create the resources for the Vulkan backend\n");
			return false;
		}

		if(mContext.HasRayTracing())
		{
			mpRayTracing.reset(new cRayTracingNVRHI(this));
			if(!mpRayTracing->Init())
			{
				Error("Unable to set up ray tracing, the game runs without it\n");
				mpRayTracing.reset();
			}
		}

		nvrhi::CommandListParameters params;
		// The smallest amount of upload memory that is allocated at once
		params.uploadChunkSize = 4 * 1024 * 1024;
		mpCommandList = GetDevice()->createCommandList(params);
		OpenCommandList();

		// Undefined memory until now
		mpCommandList->clearTextureFloat(mpBlackTexture, nvrhi::AllSubresources, nvrhi::Color(0,0,0,1));
		OnTextureChanged(mpBlackTexture);
		mpCommandList->clearTextureFloat(mpBlackCube, nvrhi::AllSubresources, nvrhi::Color(0,0,0,1));
		const unsigned char vBlack[4] = {0,0,0,255};
		mpCommandList->writeTexture(mpBlackVolume, 0, 0, vBlack, 4, 4);
		const float vNull[4] = {0,0,0,0};
		mpCommandList->writeBuffer(mpNullVertices, vNull, sizeof(vNull));
		mNullSlice.mpBuffer = mpNullVertices;
		mNullSlice.mlSize = sizeof(vNull);

		ShowCursor(false);

		mbClearStencil = true;
		ClearScreen();
		mbClearStencil = false;
		SwapBuffers();
		return true;
	}

	//-----------------------------------------------------------------------

	int cLowLevelGraphicsNVRHI::GetCaps(eGraphicCaps aType)
	{
		switch(aType)
		{
		case eGraphicCaps_TextureTargetRectangle:	return 1;
		case eGraphicCaps_VertexBufferObject:		return 1;
		case eGraphicCaps_TwoSideStencil:			return 1;
		case eGraphicCaps_MaxTextureImageUnits:		return MAX_TEXTUREUNITS;
		case eGraphicCaps_MaxTextureCoordUnits:		return 5;
		case eGraphicCaps_AnisotropicFiltering:		return 1;
		case eGraphicCaps_MaxAnisotropicFiltering:	return (int)mContext.GetMaxAnisotropy();
		case eGraphicCaps_Multisampling:			return 1;
		case eGraphicCaps_GL_VertexProgram:			return 1;
		case eGraphicCaps_GL_FragmentProgram:		return 1;
		default:									return 0;
		}
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::SetVsyncActive(bool abX)
	{
		mbVsync = abX;
		mContext.SetVsync(abX);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::SetHdrOutput(bool abX, bool abSystemBrightness, float afPaperWhite, float afPeak)
	{
		mbSystemBrightness = abSystemBrightness;
		SetHdrBrightness(afPaperWhite, afPeak);

		const nvrhi::Format oldFormat = mContext.GetColorFormat();
		if(!mContext.SetHdr(abX))
		{
			Warning("The graphics card has no pictures with 16 bits per color, so there is no HDR\n");
			return;
		}
		UpdateColorFormat(oldFormat);
	}

	void cLowLevelGraphicsNVRHI::UpdateColorFormat(nvrhi::Format aOldFormat)
	{
		if(mContext.GetColorFormat() == aOldFormat) return;

		Submit();
		mContext.WaitIdle();
		// They only fit to the old format.
		m_mapPipelines.clear();
		mpLastPipeline = NULL;
		if(!CreateRenderTargets()) FatalError("Could not create render targets with another format\n");
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::SetHdrBrightness(float afPaperWhite, float afPeak)
	{
		mfPaperWhite = std::min(std::max(afPaperWhite, 80.0f), 1000.0f);
		mfPeak = std::min(std::max(afPeak, mfPaperWhite), 10000.0f);
	}

	void cLowLevelGraphicsNVRHI::UpdateSystemBrightness()
	{
#ifdef _WIN32
		// Only Windows has white in nits here, as a multiple of 80.
		if(!mbSystemBrightness || !mContext.IsHdrActive()) return;
		const SDL_PropertiesID properties = SDL_GetWindowProperties(mpWindow);
		const float fWhite = SDL_GetFloatProperty(properties, SDL_PROP_WINDOW_SDR_WHITE_LEVEL_FLOAT, 0.0f) * 80.0f;
		const float fHeadroom = SDL_GetFloatProperty(properties, SDL_PROP_WINDOW_HDR_HEADROOM_FLOAT, 0.0f);
		if(fWhite <= 0.0f || fHeadroom <= 1.0f) return;

		const float fOldWhite = mfPaperWhite, fOldPeak = mfPeak;
		SetHdrBrightness(fWhite, fWhite * fHeadroom);
		if(mfPaperWhite != fOldWhite || mfPeak != fOldPeak)
			Log("HDR brightness of the system: white %.0f nits, peak %.0f nits\n", mfPaperWhite, mfPeak);
#endif
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::BeginScene()
	{
		mbSceneOpen = true;
		mfWhiteValue = 1.0f;
		// The modern light has dark places where the steps of 8 bits are easy to see.
		const nvrhi::Format oldFormat = mContext.GetColorFormat();
		if(oldFormat == nvrhi::Format::RGBA8_UNORM && mpRayTracing && mpRayTracing->GetModernLight() && mContext.SetDeepColor())
			UpdateColorFormat(oldFormat);
	}

	void cLowLevelGraphicsNVRHI::EndScene()
	{
		if(mbSceneOpen && mContext.IsHdrActive() && ExpandPicture()) mfWhiteValue = std::pow(mfPaperWhite / mfPeak, 1.0f / 2.2f);
		mbSceneOpen = false;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::SetClipPlane(int alIdx, const cPlanef& aPlane)
	{
		mvClipPlanes[alIdx] = aPlane;

		// Planes are transformed to eye space when they are set.
		const cMatrixNVRHI inverse = Invert(mvModelView.back());
		const float vPlane[4] = { aPlane.a, aPlane.b, aPlane.c, aPlane.d };
		for(int col=0; col<4; ++col)
		{
			float v = 0;
			for(int row=0; row<4; ++row) v += vPlane[row] * inverse.m[col*4 + row];
			mVertexState.mvClipPlane[alIdx][col] = v;
		}
	}

	void cLowLevelGraphicsNVRHI::SetClipPlaneActive(int alIdx, bool abX)
	{
		if(abX)	mVertexState.mlClipPlaneMask |= 1 << alIdx;
		else	mVertexState.mlClipPlaneMask &= ~(1 << alIdx);
	}

	//-----------------------------------------------------------------------

	iTexture* cLowLevelGraphicsNVRHI::CreateTexture(bool abUseMipMaps, eTextureType aType, eTextureTarget aTarget)
	{
		return CreateTexture("", abUseMipMaps, aType, aTarget);
	}

	iTexture* cLowLevelGraphicsNVRHI::CreateTexture(const tString &asName,bool abUseMipMaps, eTextureType aType, eTextureTarget aTarget)
	{
		return hplNew( cTextureNVRHI, (asName, mpPixelFormat, this, aType, abUseMipMaps, aTarget) );
	}

	iTexture* cLowLevelGraphicsNVRHI::CreateTexture(iBitmap2D* apBmp,bool abUseMipMaps, eTextureType aType, eTextureTarget aTarget)
	{
		iTexture *pTex = CreateTexture("", abUseMipMaps, aType, aTarget);
		pTex->CreateFromBitmap(apBmp);
		return pTex;
	}

	iTexture* cLowLevelGraphicsNVRHI::CreateTexture(const cVector2l& avSize,int alBpp,cColor aFillCol,
											bool abUseMipMaps, eTextureType aType, eTextureTarget aTarget)
	{
		iTexture *pTex = CreateTexture("", abUseMipMaps, aType, aTarget);
		if(aType == eTextureType_RenderTarget)
		{
			pTex->Create(avSize.x, avSize.y, aFillCol);
			return pTex;
		}

		iBitmap2D* pBmp = CreateBitmap2D(avSize, alBpp);
		pBmp->FillRect(cRect2l(0,0,0,0), aFillCol);
		bool bRet = pTex->CreateFromBitmap(pBmp);
		hplDelete(pBmp);
		if(!bRet)
		{
			hplDelete(pTex);
			return NULL;
		}
		return pTex;
	}

	//-----------------------------------------------------------------------

	iGpuProgram* cLowLevelGraphicsNVRHI::CreateGpuProgram(const tString& asName, eGpuProgramType aType)
	{
		return hplNew( cGpuProgramNVRHI, (asName, aType, this) );
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::SaveScreenToBMP(const tString& asFile)
	{
		nvrhi::ITexture *pPicture = GetFinishedPicture();
		nvrhi::TextureDesc desc = pPicture->getDesc();
		nvrhi::StagingTextureHandle pStaging = GetDevice()->createStagingTexture(desc, nvrhi::CpuAccessMode::Read);
		if(!pStaging) return;
		mpCommandList->copyTexture(pStaging, nvrhi::TextureSlice(), pPicture, nvrhi::TextureSlice());
		Submit();
		SaveStagingToBMP(pStaging, desc, asFile);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::SaveStagingToBMP(nvrhi::IStagingTexture *apStaging, const nvrhi::TextureDesc &aDesc, const tString& asFile)
	{
		// Waits until the GPU is done with the copy.
		size_t lPitch = 0;
		const unsigned char *pSrc = (const unsigned char*)GetDevice()->mapStagingTexture(apStaging, nvrhi::TextureSlice(),
																nvrhi::CpuAccessMode::Read, &lPitch);
		if(pSrc == NULL) return;

		cSDLBitmap2D *pBmp = hplNew( cSDLBitmap2D, (mpPixelFormat) );
		pBmp->Create(cVector2l(aDesc.width, aDesc.height), 32);
		SDL_Surface *pSurface = pBmp->GetSurface();
		SDL_LockSurface(pSurface);
		for(unsigned int y=0; y<aDesc.height; ++y)
		{
			unsigned char *pDest = (unsigned char*)pSurface->pixels + (size_t)pSurface->pitch * (aDesc.height-1-y);
			if(aDesc.format == nvrhi::Format::RGBA16_UNORM)
			{
				// Everything brighter than white is white in the file.
				const uint16_t *pValues = (const uint16_t*)(pSrc + lPitch*y);
				for(unsigned int x=0; x<aDesc.width*4; ++x)
					pDest[x] = (unsigned char)(std::min((float)pValues[x] / 65535.0f / mfWhiteValue, 1.0f) * 255.0f + 0.5f);
			}
			else memcpy(pDest, pSrc + lPitch*y, (size_t)aDesc.width*4);
			for(unsigned int x=0; x<aDesc.width; ++x) pDest[x*4+3] = 255;
		}
		SDL_UnlockSurface(pSurface);
		SDL_SaveBMP(pSurface, asFile.c_str());
		hplDelete(pBmp);

		GetDevice()->unmapStagingTexture(apStaging);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::PushMatrix(eMatrix aMtxType)
	{
		std::vector<cMatrixNVRHI> &vStack = GetMatrixStack(aMtxType);
		const cMatrixNVRHI top = vStack.back();
		vStack.push_back(top);
	}

	void cLowLevelGraphicsNVRHI::PopMatrix(eMatrix aMtxType)
	{
		std::vector<cMatrixNVRHI> &vStack = GetMatrixStack(aMtxType);
		if(vStack.size() > 1) vStack.pop_back();
	}

	void cLowLevelGraphicsNVRHI::SetIdentityMatrix(eMatrix aMtxType)
	{
		GetMatrixStack(aMtxType).back() = gIdentity;
	}

	void cLowLevelGraphicsNVRHI::SetMatrix(eMatrix aMtxType, const cMatrixf& a_mtxA)
	{
		cMatrixNVRHI &dest = GetMatrixStack(aMtxType).back();
		for(int row=0; row<4; ++row)
			for(int col=0; col<4; ++col) dest.m[col*4 + row] = a_mtxA.m[row][col];
	}

	void cLowLevelGraphicsNVRHI::TranslateMatrix(eMatrix aMtxType, const cVector3f &avPos)
	{
		cMatrixNVRHI mtx = gIdentity;
		mtx.m[12] = avPos.x; mtx.m[13] = avPos.y; mtx.m[14] = avPos.z;
		MultiplyMatrix(aMtxType, mtx);
	}

	void cLowLevelGraphicsNVRHI::RotateMatrix(eMatrix aMtxType, const cVector3f &avRot)
	{
		// One degree around the vector, this is what the OpenGL backend does.
		const float fLength = std::sqrt(avRot.x*avRot.x + avRot.y*avRot.y + avRot.z*avRot.z);
		if(fLength <= 0) return;
		const float x = avRot.x/fLength, y = avRot.y/fLength, z = avRot.z/fLength;
		const float c = std::cos(kPif/180.0f), s = std::sin(kPif/180.0f), t = 1.0f - c;
		const cMatrixNVRHI mtx = {{	x*x*t+c,	y*x*t+z*s,	x*z*t-y*s,	0,
									x*y*t-z*s,	y*y*t+c,	y*z*t+x*s,	0,
									x*z*t+y*s,	y*z*t-x*s,	z*z*t+c,	0,
									0,			0,			0,			1 }};
		MultiplyMatrix(aMtxType, mtx);
	}

	void cLowLevelGraphicsNVRHI::ScaleMatrix(eMatrix aMtxType, const cVector3f &avScale)
	{
		cMatrixNVRHI mtx = gIdentity;
		mtx.m[0] = avScale.x; mtx.m[5] = avScale.y; mtx.m[10] = avScale.z;
		MultiplyMatrix(aMtxType, mtx);
	}

	void cLowLevelGraphicsNVRHI::SetOrthoProjection(const cVector2f& avSize, float afMin, float afMax)
	{
		// glOrtho(0, x, y, 0, min, max)
		cMatrixNVRHI mtx = gIdentity;
		mtx.m[0] = 2.0f / avSize.x;
		mtx.m[5] = -2.0f / avSize.y;
		mtx.m[10] = -2.0f / (afMax - afMin);
		mtx.m[12] = -1.0f;
		mtx.m[13] = 1.0f;
		mtx.m[14] = -(afMax + afMin) / (afMax - afMin);
		mvProjection.back() = mtx;
	}

	//-----------------------------------------------------------------------

	iOcclusionQuery* cLowLevelGraphicsNVRHI::CreateOcclusionQuery()
	{
		return hplNew( cOcclusionQueryNVRHI, (this) );
	}

	void cLowLevelGraphicsNVRHI::DestroyOcclusionQuery(iOcclusionQuery *apQuery)
	{
		if(apQuery) hplDelete(apQuery);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::ClearScreen()
	{
		if(mbClearColor && mState.mlColorMask != 0xF && mState.mlColorMask != 0) DrawClearColor();

		std::vector<VkClearAttachment> vAttachments;
		if(mbClearColor && mState.mlColorMask == 0xF)
		{
			VkClearAttachment attachment = {};
			attachment.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			attachment.clearValue.color.float32[0] = mClearColor.r * mfWhiteValue;
			attachment.clearValue.color.float32[1] = mClearColor.g * mfWhiteValue;
			attachment.clearValue.color.float32[2] = mClearColor.b * mfWhiteValue;
			attachment.clearValue.color.float32[3] = mClearColor.a;
			vAttachments.push_back(attachment);
		}
		VkImageAspectFlags depthAspects = 0;
		if(mbClearDepth && mState.mbDepthWrite)	depthAspects |= VK_IMAGE_ASPECT_DEPTH_BIT;
		if(mbClearStencil)						depthAspects |= VK_IMAGE_ASPECT_STENCIL_BIT;
		if(depthAspects)
		{
			VkClearAttachment attachment = {};
			attachment.aspectMask = depthAspects;
			attachment.clearValue.depthStencil.depth = std::min(std::max(mfClearDepth, 0.0f), 1.0f);
			attachment.clearValue.depthStencil.stencil = (uint32_t)mlClearStencil & 0xFF;
			vAttachments.push_back(attachment);
		}
		if(vAttachments.empty()) return;

		// This way the clear respects the scissor rect and doesn't interrupt the pass.
		// It has to be active for that, so prepare a draw call but don't draw.
		if(!PrepareDraw(nvrhi::PrimitiveType::TriangleList, cVertexArraysNVRHI(), NULL)) return;

		VkClearRect rect = {};
		rect.layerCount = 1;
		rect.rect.extent.width = (uint32_t)mvScreenSize.x;
		rect.rect.extent.height = (uint32_t)mvScreenSize.y;
		if(mbScissor)
		{
			if(mScissorRect.width() <= 0 || mScissorRect.height() <= 0) return;
			rect.rect.offset.x = mScissorRect.minX;
			rect.rect.offset.y = mScissorRect.minY;
			rect.rect.extent.width = (uint32_t)mScissorRect.width();
			rect.rect.extent.height = (uint32_t)mScissorRect.height();
		}

		VkCommandBuffer commandBuffer = mpCommandList->getNativeObject(nvrhi::ObjectTypes::VK_CommandBuffer);
		mContext.vkCmdClearAttachments(commandBuffer, (uint32_t)vAttachments.size(), vAttachments.data(), 1, &rect);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::SetColorWriteActive(bool abR,bool abG,bool abB,bool abA)
	{
		mState.mlColorMask = (abR ? 1 : 0) | (abG ? 2 : 0) | (abB ? 4 : 0) | (abA ? 8 : 0);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::SetAlphaTestFunc(eAlphaTestFunc aFunc,float afRef)
	{
		mFragmentState.mlAlphaFunc = aFunc;
		mFragmentState.mfAlphaRef = std::min(std::max(afRef, 0.0f), 1.0f);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::SetStencil(eStencilFunc aFunc,int alRef, unsigned int aMask,
					eStencilOp aFailOp,eStencilOp aZFailOp,eStencilOp aZPassOp)
	{
		SetStencilTwoSide(aFunc, aFunc, alRef, aMask, aFailOp, aZFailOp, aZPassOp, aFailOp, aZFailOp, aZPassOp);
	}

	void cLowLevelGraphicsNVRHI::SetStencilTwoSide(eStencilFunc aFrontFunc,eStencilFunc aBackFunc,
					int alRef, unsigned int aMask,
					eStencilOp aFrontFailOp,eStencilOp aFrontZFailOp,eStencilOp aFrontZPassOp,
					eStencilOp aBackFailOp,eStencilOp aBackZFailOp,eStencilOp aBackZPassOp)
	{
		mlStencilRef = std::min(std::max(alRef, 0), 255);
		mState.mlStencilMask = (unsigned char)(aMask & 0xFF);
		mState.mvStencil[0] = { (unsigned char)aFrontFunc, (unsigned char)aFrontFailOp,
								(unsigned char)aFrontZFailOp, (unsigned char)aFrontZPassOp };
		mState.mvStencil[1] = { (unsigned char)aBackFunc, (unsigned char)aBackFailOp,
								(unsigned char)aBackZFailOp, (unsigned char)aBackZPassOp };
	}

	void cLowLevelGraphicsNVRHI::SetStencilTwoSide(bool abX)
	{
		// Both sides use the front state again, the parameter never had an effect.
		mState.mvStencil[1] = mState.mvStencil[0];
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::SetScissorRect(const cRect2l &aRect)
	{
		const int lY = (mvScreenSize.y - aRect.y - 1) - aRect.h;
		mScissorRect.minX = std::min(std::max(aRect.x, 0), mvScreenSize.x);
		mScissorRect.maxX = std::min(std::max(aRect.x + aRect.w, mScissorRect.minX), mvScreenSize.x);
		mScissorRect.minY = std::min(std::max(lY, 0), mvScreenSize.y);
		mScissorRect.maxY = std::min(std::max(lY + aRect.h, mScissorRect.minY), mvScreenSize.y);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::SetBlendFunc(eBlendFunc aSrcFactor, eBlendFunc aDestFactor)
	{
		SetBlendFuncSeparate(aSrcFactor, aDestFactor, aSrcFactor, aDestFactor);
	}

	void cLowLevelGraphicsNVRHI::SetBlendFuncSeparate(eBlendFunc aSrcFactorColor, eBlendFunc aDestFactorColor,
		eBlendFunc aSrcFactorAlpha, eBlendFunc aDestFactorAlpha)
	{
		mState.mlSrcColor = (unsigned char)aSrcFactorColor;
		mState.mlDestColor = (unsigned char)aDestFactorColor;
		mState.mlSrcAlpha = (unsigned char)aSrcFactorAlpha;
		mState.mlDestAlpha = (unsigned char)aDestFactorAlpha;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::SetTexture(unsigned int alUnit,iTexture* apTex)
	{
		if(alUnit >= MAX_TEXTUREUNITS) return;
		cTextureUnit &unit = mvUnits[alUnit];

		// The active unit only changes if the texture does. Texture environment
		// calls of the materials depend on it.
		if(apTex == unit.mpCurrent) return;
		mlActiveUnit = alUnit;

		if(apTex)
		{
			unit.mvBound[apTex->GetTarget()] = static_cast<cTextureNVRHI*>(apTex);
			unit.mEnabled = apTex->GetTarget();
		}
		else
		{
			unit.mEnabled = eTextureTarget_LastEnum;
		}
		unit.mpCurrent = apTex;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::SetTextureEnv(eTextureParam aParam, int alVal)
	{
		if(mlActiveUnit < (unsigned int)klFixedUnitsNVRHI) mFragmentState.mvTextureEnv[mlActiveUnit][aParam] = alVal;
	}

	void cLowLevelGraphicsNVRHI::SetTextureConstantColor(const cColor &aColor)
	{
		if(mlActiveUnit >= (unsigned int)klFixedUnitsNVRHI) return;
		float *pDest = mFragmentState.mvTextureEnvColor[mlActiveUnit];
		pDest[0] = aColor.r; pDest[1] = aColor.g; pDest[2] = aColor.b; pDest[3] = aColor.a;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::SetColor(const cColor &aColor)
	{
		float *pDest = mVertexState.mvCurrentColor;
		pDest[0] = aColor.r; pDest[1] = aColor.g; pDest[2] = aColor.b; pDest[3] = aColor.a;
	}

	//-----------------------------------------------------------------------

	iVertexBuffer* cLowLevelGraphicsNVRHI::CreateVertexBuffer(tVertexFlag aFlags,
														eVertexBufferDrawType aDrawType,
														eVertexBufferUsageType aUsageType,
														int alReserveVtxSize,int alReserveIdxSize)
	{
		return hplNew( cVertexBufferNVRHI, (this, aFlags,aDrawType,aUsageType,alReserveVtxSize,alReserveIdxSize) );
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::DrawRect(const cVector2f &avPos,const cVector2f &avSize,float afZ)
	{
		tVertexVec vVtx;
		vVtx.push_back(cVertex(cVector3f(avPos.x, avPos.y,afZ), cVector2f(0,0), cColor(1,1)));
		vVtx.push_back(cVertex(cVector3f(avPos.x+avSize.x, avPos.y,afZ), cVector2f(1,0), cColor(1,1)));
		vVtx.push_back(cVertex(cVector3f(avPos.x+avSize.x, avPos.y+avSize.y,afZ), cVector2f(1,1), cColor(1,1)));
		vVtx.push_back(cVertex(cVector3f(avPos.x, avPos.y+avSize.y,afZ), cVector2f(0,1), cColor(1,1)));
		DrawQuad(vVtx);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::DrawTri(const tVertexVec &avVtx)
	{
		DrawVertices(nvrhi::PrimitiveType::TriangleList, &avVtx[0], 3);
	}

	void cLowLevelGraphicsNVRHI::DrawTri(const cVertex* avVtx)
	{
		DrawVertices(nvrhi::PrimitiveType::TriangleList, avVtx, 3);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::DrawQuad(const tVertexVec &avVtx)
	{
		// A fan of four vertices has the same two triangles as a quad.
		DrawVertices(nvrhi::PrimitiveType::TriangleFan, &avVtx[0], 4);
	}

	void cLowLevelGraphicsNVRHI::DrawQuad(const tVertexVec &avVtx, const cColor aCol)
	{
		cVertex vVtx[4];
		for(int i=0; i<4; ++i) { vVtx[i] = avVtx[i]; vVtx[i].col = aCol; }
		DrawVertices(nvrhi::PrimitiveType::TriangleFan, vVtx, 4);
	}

	void cLowLevelGraphicsNVRHI::DrawQuad(const tVertexVec &avVtx,const float afZ)
	{
		cVertex vVtx[4];
		for(int i=0; i<4; ++i) { vVtx[i] = avVtx[i]; vVtx[i].tex.z = afZ; }
		DrawVertices(nvrhi::PrimitiveType::TriangleFan, vVtx, 4);
	}

	void cLowLevelGraphicsNVRHI::DrawQuad(const tVertexVec &avVtx,const float afZ,const cColor &aCol)
	{
		cVertex vVtx[4];
		for(int i=0; i<4; ++i) { vVtx[i] = avVtx[i]; vVtx[i].tex.z = afZ; vVtx[i].col = aCol; }
		DrawVertices(nvrhi::PrimitiveType::TriangleFan, vVtx, 4);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::DrawQuadMultiTex(const tVertexVec &avVtx,const tVector3fVec &avExtraUvs)
	{
		cVertexArraysNVRHI arrays;
		cGeometrySlice slice;

		float *pPos = (float*)mpGeometryHeap->AllocTransient(sizeof(float)*3*4, slice);
		arrays.Set(eVertexAttributeNVRHI_Position, slice, 3);
		float *pColor = (float*)mpGeometryHeap->AllocTransient(sizeof(float)*4*4, slice);
		arrays.Set(eVertexAttributeNVRHI_Color, slice, 4);
		float *pTex = (float*)mpGeometryHeap->AllocTransient(sizeof(float)*3*4, slice);
		arrays.Set(eVertexAttributeNVRHI_TexCoord0, slice, 3);
		for(int i=0; i<4; ++i)
		{
			const cVertex &vtx = avVtx[i];
			pPos[i*3] = vtx.pos.x; pPos[i*3+1] = vtx.pos.y; pPos[i*3+2] = vtx.pos.z;
			pColor[i*4] = vtx.col.r; pColor[i*4+1] = vtx.col.g; pColor[i*4+2] = vtx.col.b; pColor[i*4+3] = vtx.col.a;
			pTex[i*3] = vtx.tex.x; pTex[i*3+1] = vtx.tex.y; pTex[i*3+2] = vtx.tex.z;
		}

		const int lExtraUnits = std::min((int)avExtraUvs.size()/4, 4);
		for(int lUnit=0; lUnit<lExtraUnits; ++lUnit)
		{
			float *pExtra = (float*)mpGeometryHeap->AllocTransient(sizeof(float)*3*4, slice);
			arrays.Set(eVertexAttributeNVRHI_TexCoord0 + 1 + lUnit, slice, 3);
			for(int i=0; i<4; ++i)
			{
				const cVector3f &vUv = avExtraUvs[lUnit*4 + i];
				pExtra[i*3] = vUv.x; pExtra[i*3+1] = vUv.y; pExtra[i*3+2] = vUv.z;
			}
			float *pCurrent = mVertexState.mvCurrentTexCoord[lUnit+1];
			pCurrent[0] = pExtra[9]; pCurrent[1] = pExtra[10]; pCurrent[2] = pExtra[11]; pCurrent[3] = 1;
		}

		if(PrepareDraw(nvrhi::PrimitiveType::TriangleFan, arrays, NULL))
		{
			mpCommandList->draw(nvrhi::DrawArguments().setVertexCount(4));
			mStats.AddDraw(2);
		}

		SetColor(avVtx[3].col);
		float *pCurrent = mVertexState.mvCurrentTexCoord[0];
		pCurrent[0] = avVtx[3].tex.x; pCurrent[1] = avVtx[3].tex.y; pCurrent[2] = avVtx[3].tex.z; pCurrent[3] = 1;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::AddVertexToBatch(const cVertex *apVtx)
	{
		AddBatchVertex(apVtx->pos, apVtx->col, apVtx->tex, apVtx->norm);
	}

	void cLowLevelGraphicsNVRHI::AddVertexToBatch(const cVertex *apVtx, const cVector3f* avTransform)
	{
		AddBatchVertex(apVtx->pos + *avTransform, apVtx->col, apVtx->tex, apVtx->norm);
	}

	void cLowLevelGraphicsNVRHI::AddVertexToBatch_Size2D(const cVertex *apVtx, const cVector3f* avTransform,
		const cColor* apCol,const float& mfW, const float& mfH)
	{
		AddBatchVertex(cVector3f(avTransform->x + mfW, avTransform->y + mfH, avTransform->z), *apCol, apVtx->tex, cVector3f(0,0,1));
	}

	void cLowLevelGraphicsNVRHI::AddVertexToBatch_Raw(	const cVector3f& avPos, const cColor &aColor,
														const cVector3f& avTex)
	{
		AddBatchVertex(avPos, aColor, avTex, cVector3f(0,0,1));
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::FlushTriBatch(tVtxBatchFlag aTypeFlags, bool abAutoClear)
	{
		FlushBatch(aTypeFlags, false, abAutoClear);
	}

	void cLowLevelGraphicsNVRHI::FlushQuadBatch(tVtxBatchFlag aTypeFlags, bool abAutoClear)
	{
		FlushBatch(aTypeFlags, true, abAutoClear);
	}

	void cLowLevelGraphicsNVRHI::ClearBatch()
	{
		mvBatchVertices.clear();
		mvBatchIndices.clear();
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::DrawLine(const cVector3f& avBegin, const cVector3f& avEnd, cColor aCol)
	{
		SetTexture(0,NULL);
		DrawLines(nvrhi::PrimitiveType::LineList, {avBegin, avEnd}, aCol);
	}

	void cLowLevelGraphicsNVRHI::DrawBoxMaxMin(const cVector3f& avMax, const cVector3f& avMin, cColor aCol)
	{
		SetTexture(0,NULL);
		SetBlendActive(false);

		// One line along each axis from the corners where that axis is at its maximum
		std::vector<cVector3f> vPoints;
		for(int lAxis=0; lAxis<3; ++lAxis)
		{
			for(int lCorner=0; lCorner<4; ++lCorner)
			{
				float vStart[3], vEnd[3];
				const float vMax[3] = {avMax.x, avMax.y, avMax.z}, vMin[3] = {avMin.x, avMin.y, avMin.z};
				vStart[lAxis] = vMax[lAxis];
				vEnd[lAxis] = vMin[lAxis];
				const int lA = (lAxis+1)%3, lB = (lAxis+2)%3;
				vStart[lA] = vEnd[lA] = (lCorner & 1) ? vMin[lA] : vMax[lA];
				vStart[lB] = vEnd[lB] = (lCorner & 2) ? vMin[lB] : vMax[lB];
				vPoints.push_back(cVector3f(vStart[0], vStart[1], vStart[2]));
				vPoints.push_back(cVector3f(vEnd[0], vEnd[1], vEnd[2]));
			}
		}
		DrawLines(nvrhi::PrimitiveType::LineList, vPoints, aCol);
	}

	void cLowLevelGraphicsNVRHI::DrawSphere(const cVector3f& avPos, float afRadius, cColor aCol)
	{
		SetTexture(0,NULL);
		SetBlendActive(false);

		const float fStep = k2Pif / 32.0f;
		std::vector<cVector3f> vPoints;
		for(int lAxis=0; lAxis<3; ++lAxis)
		{
			for(float a=0; a< k2Pif; a+= fStep)
			{
				for(int i=0; i<2; ++i)
				{
					const float fSin = sin(a + fStep*i)*afRadius, fCos = cos(a + fStep*i)*afRadius;
					if(lAxis == 0)		vPoints.push_back(cVector3f(avPos.x, avPos.y + fSin, avPos.z + fCos));
					else if(lAxis == 1)	vPoints.push_back(cVector3f(avPos.x + fCos, avPos.y, avPos.z + fSin));
					else				vPoints.push_back(cVector3f(avPos.x + fCos, avPos.y + fSin, avPos.z));
				}
			}
		}
		DrawLines(nvrhi::PrimitiveType::LineList, vPoints, aCol);
	}

	void cLowLevelGraphicsNVRHI::DrawLine2D(const cVector2f& avBegin, const cVector2f& avEnd, float afZ, cColor aCol)
	{
		SetTexture(0,NULL);
		SetBlendActive(false);
		DrawLines(nvrhi::PrimitiveType::LineList, {cVector3f(avBegin.x,avBegin.y,afZ), cVector3f(avEnd.x,avEnd.y,afZ)}, aCol);
	}

	void cLowLevelGraphicsNVRHI::DrawLineRect2D(const cRect2f& aRect, float afZ, cColor aCol)
	{
		SetTexture(0, NULL);
		SetBlendActive(false);
		DrawLines(nvrhi::PrimitiveType::LineStrip, {
			cVector3f(aRect.x,aRect.y,afZ), cVector3f(aRect.x+aRect.w,aRect.y,afZ),
			cVector3f(aRect.x+aRect.w,aRect.y+aRect.h,afZ), cVector3f(aRect.x,aRect.y+aRect.h,afZ),
			cVector3f(aRect.x,aRect.y,afZ)}, aCol);
	}

	void cLowLevelGraphicsNVRHI::DrawFilledRect2D(const cRect2f& aRect, float afZ, cColor aCol)
	{
		SetTexture(0, NULL);
		DrawLines(nvrhi::PrimitiveType::TriangleFan, {
			cVector3f(aRect.x,aRect.y,afZ), cVector3f(aRect.x+aRect.w,aRect.y,afZ),
			cVector3f(aRect.x+aRect.w,aRect.y+aRect.h,afZ), cVector3f(aRect.x,aRect.y+aRect.h,afZ)}, aCol);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::CopyContextToTexure(iTexture* apTex, const cVector2l &avPos,
							const cVector2l &avSize, const cVector2l &avTexOffset)
	{
		if(apTex==NULL) return;
		SetTexture(0, apTex);

		nvrhi::ITexture *pDest = static_cast<cTextureNVRHI*>(apTex)->GetCurrentTexture();
		if(pDest == NULL) return;

		// The rows go from bottom to top, both on the screen and in the texture.
		int lSrcX = avPos.x, lSrcY = (mvScreenSize.y - avSize.y) - avPos.y;
		int lDestX = avTexOffset.x, lDestY = (apTex->GetHeight() - avSize.y) - avTexOffset.y;
		int lW = avSize.x, lH = avSize.y;

		// Leave out everything outside of the screen and the texture
		const int lCutX = std::max(std::max(-lSrcX, -lDestX), 0), lCutY = std::max(std::max(-lSrcY, -lDestY), 0);
		lSrcX += lCutX; lDestX += lCutX; lW -= lCutX;
		lSrcY += lCutY; lDestY += lCutY; lH -= lCutY;
		lW = std::min(lW, std::min(mvScreenSize.x - lSrcX, (int)apTex->GetWidth() - lDestX));
		lH = std::min(lH, std::min(mvScreenSize.y - lSrcY, (int)apTex->GetHeight() - lDestY));
		if(lW <= 0 || lH <= 0) return;

		nvrhi::TextureSlice srcSlice, destSlice;
		srcSlice.x = lSrcX; srcSlice.y = lSrcY; srcSlice.width = lW; srcSlice.height = lH;
		destSlice.x = lDestX; destSlice.y = lDestY; destSlice.width = lW; destSlice.height = lH;
		nvrhi::ITexture *pPicture = GetFinishedPicture();
		pDest = static_cast<cTextureNVRHI*>(apTex)->UseFormat(pPicture->getDesc().format);
		if(pDest == NULL) return;
		mpCommandList->copyTexture(pDest, destSlice, pPicture, srcSlice);
		OnTextureChanged(pDest);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::SetRenderTarget(iTexture* pTex)
	{
		if(pTex) Error("Render target textures are not supported by the Vulkan backend\n");
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::SwapBuffers()
	{
		// Only copies on the GPU during a burst, so that the frames keep their timing.
		if(IsBurstCapturing())
		{
			nvrhi::ITexture *pPicture = GetFinishedPicture();
			nvrhi::StagingTextureHandle pStaging = GetDevice()->createStagingTexture(pPicture->getDesc(), nvrhi::CpuAccessMode::Read);
			if(pStaging)
			{
				mpCommandList->copyTexture(pStaging, nvrhi::TextureSlice(), pPicture, nvrhi::TextureSlice());
				mvBurstPictures.emplace_back(mlBurstDone, pStaging);
			}
			++mlBurstDone;
		}

		// Nothing can be shown while the window is minimized, but the frame ends anyway.
		nvrhi::IFramebuffer *pWindow = mContext.BeginPresent();
		if(pWindow)
		{
			if(!CreatePresentPipeline(pWindow)) FatalError("Could not create the Vulkan presentation pipeline\n");
			nvrhi::ITexture *pPicture = GetFinishedPicture();
			if(!mpPresentBindings)
			{
				nvrhi::BindingSetDesc desc;
				desc.bindings = {
					nvrhi::BindingSetItem::Texture_SRV(0, pPicture),
					nvrhi::BindingSetItem::Sampler(0, mpPresentSampler),
					nvrhi::BindingSetItem::ConstantBuffer(0, mpPresentConstants)
				};
				mpPresentBindings = GetDevice()->createBindingSet(desc, mpPresentLayout);
				if(!mpPresentBindings) FatalError("Could not create the Vulkan presentation bindings\n");
			}

			// The steps of 10 bits are so fine that the pattern would be easier to see than they are.
			const float fStep = mContext.GetColorFormat() == nvrhi::Format::RGBA8_UNORM ||
								pWindow->getFramebufferInfo().colorFormats[0] == nvrhi::Format::R10G10B10A2_UNORM ? 0.0f : 1.0f / 255.0f;
			const float vState[8] = { mfGammaCorrection, 1.0f / mfWhiteValue, mContext.IsHdrActive() ? mfPaperWhite : 0.0f, mfPeak,
										fStep, (float)(mlFrame % 64), 0, 0 };
			mpCommandList->writeBuffer(mpPresentConstants, vState, sizeof(vState));

			nvrhi::GraphicsState state;
			state.pipeline = mpPresentPipeline;
			state.framebuffer = pWindow;
			state.bindings = { mpPresentBindings };
			state.viewport.addViewportAndScissorRect(pWindow->getFramebufferInfo().getViewport());
			mpCommandList->setGraphicsState(state);
			mpCommandList->draw(nvrhi::DrawArguments().setVertexCount(3));

			mContext.SignalPresent();
		}

		const uint64_t lSubmission = Submit();
		mContext.SetLatencyMarker(eLatencyMarker_RenderEnd);
		if(pWindow) mContext.EndPresent(lSubmission);
		UpdateSystemBrightness();
		mpGeometryHeap->EndFrame(lSubmission);
		if(mpRayTracing) mpRayTracing->EndFrame(lSubmission);

		if(!mvBurstPictures.empty() && !IsBurstCapturing())
		{
			for(auto &picture : mvBurstPictures)
				SaveStagingToBMP(picture.second, picture.second->getDesc(), GetBurstFile(picture.first));
			Log("Burst capture: saved %d pictures as %s_*.bmp\n", (int)mvBurstPictures.size(), msBurstPrefix.c_str());
			mvBurstPictures.clear();
		}

		mStats.mfWaitTime += mContext.TakeWaitTime();
		if(mStats.mbActive && mlFrame % 32 == 0)
		{
			mContext.GetVideoMemory(mStats.mfVideoMemory, mStats.mfVideoMemoryLimit);
			mStats.mfLatency = mContext.GetLatency();
		}

		++mlFrame;
		if(mlFrame == 0) ++mlFrame;
		// Look it up again in every frame, so that its age is right.
		mpLastBindingSet = NULL;
		// Arrays that change often have to be written again for the next frame.
		mbBoundArraysOutdated = true;

		if(mlFrame % 256 == 0)
		{
			for(auto it = m_mapBindingSets.begin(); it != m_mapBindingSets.end(); )
			{
				if(mlFrame - it->second.mlLastFrame > 256)	it = m_mapBindingSets.erase(it);
				else										++it;
			}
		}
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::OnUpload(size_t alSize)
	{
		mlPendingUpload += alSize;
		if(mlPendingUpload > klMaxPendingUpload && !mbQueryActive) Submit();
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::PrepareChangedTextures()
	{
		for(const nvrhi::TextureHandle &pTexture : mvChangedTextures)
			mpCommandList->setTextureState(pTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
		mvChangedTextures.clear();
	}

	//-----------------------------------------------------------------------

	nvrhi::ISampler* cLowLevelGraphicsNVRHI::GetCachedSampler(const nvrhi::SamplerDesc &aDesc)
	{
		const std::vector<float> vKey = {
			(float)aDesc.minFilter, (float)aDesc.magFilter, (float)aDesc.mipFilter, aDesc.maxAnisotropy,
			(float)aDesc.addressU, (float)aDesc.addressV, (float)aDesc.addressW
		};
		nvrhi::SamplerHandle &pSampler = m_mapSamplers[vKey];
		if(!pSampler) pSampler = GetDevice()->createSampler(aDesc);
		return pSampler;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::OnTextureDestroyed(iTexture *apTexture)
	{
		for(cTextureUnit &unit : mvUnits)
		{
			for(cTextureNVRHI *&pBound : unit.mvBound) if(pBound == apTexture) pBound = NULL;
			if(unit.mpCurrent == apTexture)
			{
				unit.mpCurrent = NULL;
				unit.mEnabled = eTextureTarget_LastEnum;
			}
		}
		for(cGpuProgramNVRHI *pProgram : m_setPrograms) pProgram->OnTextureDestroyed(apTexture);
		if(mpRayTracing) mpRayTracing->OnTextureDestroyed();
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::QuadsToTriangles(const unsigned int *apIndices, int alCount, tUIntVec &avDest)
	{
		avDest.clear();
		avDest.reserve(alCount / 4 * 6);
		for(int i=0; i+3<alCount; i+=4)
		{
			const unsigned int vTriangles[6] = { apIndices[i], apIndices[i+1], apIndices[i+2],
												apIndices[i], apIndices[i+2], apIndices[i+3] };
			avDest.insert(avDest.end(), vTriangles, vTriangles+6);
		}
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::BindVertexArrays(cVertexBufferNVRHI *apBuffer, const cVertexArraysNVRHI &aArrays)
	{
		mpBoundBuffer = apBuffer;
		mBoundArrays = aArrays;
		mbBoundArraysOutdated = false;
	}

	void cLowLevelGraphicsNVRHI::OnVertexBufferChanged(cVertexBufferNVRHI *apBuffer)
	{
		if(mpBoundBuffer == apBuffer) mbBoundArraysOutdated = true;
	}

	void cLowLevelGraphicsNVRHI::OnVertexBufferDestroyed(cVertexBufferNVRHI *apBuffer)
	{
		if(mpBoundBuffer != apBuffer) return;
		mpBoundBuffer = NULL;
		mBoundArrays = cVertexArraysNVRHI();
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::DrawBoundArrays(eVertexBufferDrawType aType, const unsigned int *apIndices, int alCount)
	{
		if(alCount <= 0) return;

		if(aType == eVertexBufferDrawType_Quad)
		{
			QuadsToTriangles(apIndices, alCount, mvTempIndices);
			apIndices = mvTempIndices.data();
			alCount = (int)mvTempIndices.size();
			if(alCount == 0) return;
		}

		cGeometrySlice slice;
		memcpy(mpGeometryHeap->AllocTransient(sizeof(unsigned int)*alCount, slice), apIndices, sizeof(unsigned int)*alCount);
		DrawBoundArrays(aType == eVertexBufferDrawType_Lines ? nvrhi::PrimitiveType::LineStrip : nvrhi::PrimitiveType::TriangleList,
						slice, alCount);
	}

	void cLowLevelGraphicsNVRHI::DrawBoundArrays(nvrhi::PrimitiveType aType, const cGeometrySlice &aIndices, int alCount)
	{
		if(mbBoundArraysOutdated && mpBoundBuffer) mpBoundBuffer->Bind();
		if(alCount <= 0 || !aIndices.IsValid() || mBoundArrays.mvElements[eVertexAttributeNVRHI_Position] == 0) return;
		// Only as long as the exposure for it is set
		const int lLightRow = mbExposed && mpBoundBuffer ? mpBoundBuffer->GetLightRow() : -1;
		mVertexState.mlLightRow = lLightRow + 1;
		mFragmentState.mfLit = lLightRow >= 0 ? 1.0f : 0.0f;
		if(PrepareDraw(aType, mBoundArrays, &aIndices))
		{
			mpCommandList->drawIndexed(nvrhi::DrawArguments().setVertexCount(alCount));
			mStats.AddDraw(GetTriangleNum(aType, alCount));
		}
		mVertexState.mlLightRow = 0;
		mFragmentState.mfLit = 0;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::OnProgramCreated(cGpuProgramNVRHI *apProgram)
	{
		m_setPrograms.insert(apProgram);
	}

	void cLowLevelGraphicsNVRHI::OnProgramDestroyed(cGpuProgramNVRHI *apProgram)
	{
		m_setPrograms.erase(apProgram);
		UnBindProgram(apProgram);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::BindProgram(cGpuProgramNVRHI *apProgram)
	{
		if(apProgram->GetType() == eGpuProgramType_Vertex)	mpVertexProgram = apProgram;
		else												mpFragmentProgram = apProgram;
		ActivatePrograms();
	}

	void cLowLevelGraphicsNVRHI::UnBindProgram(cGpuProgramNVRHI *apProgram)
	{
		// The renderer also unbinds programs that are not active any more.
		if(mpVertexProgram == apProgram)		mpVertexProgram = NULL;
		else if(mpFragmentProgram == apProgram)	mpFragmentProgram = NULL;
		else return;
		ActivatePrograms();
	}

	bool cLowLevelGraphicsNVRHI::IsProgramActive(cGpuProgramNVRHI *apProgram)
	{
		return (apProgram == mpVertexProgram || apProgram == mpFragmentProgram) && apProgram->GetStage().mpShader;
	}

	cGpuProgramNVRHI* cLowLevelGraphicsNVRHI::GetOtherActiveProgram(cGpuProgramNVRHI *apProgram)
	{
		cGpuProgramNVRHI *pOther = apProgram == mpVertexProgram ? mpFragmentProgram : mpVertexProgram;
		return pOther && pOther->GetStage().mpShader ? pOther : NULL;
	}

	void cLowLevelGraphicsNVRHI::ApplyProgramTextures(cGpuProgramNVRHI *apProgram)
	{
		// Only fragment programs have textures, but they can be set through both.
		if(mpFragmentProgram) apProgram->ApplyTextureUnits(mpFragmentProgram->GetStage());
	}

	void cLowLevelGraphicsNVRHI::BindTextureForProgram(int alUnit, iTexture *apTexture)
	{
		mvUnits[alUnit].mvBound[apTexture->GetTarget()] = static_cast<cTextureNVRHI*>(apTexture);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::GetStateMatrix(eGpuProgramMatrix aType, eGpuProgramMatrixOp aOp, float *apDest)
	{
		cMatrixNVRHI mtx;
		switch(aType)
		{
		case eGpuProgramMatrix_ViewProjection:	mtx = Multiply(mvProjection.back(), mvModelView.back()); break;
		case eGpuProgramMatrix_Projection:		mtx = mvProjection.back(); break;
		case eGpuProgramMatrix_Texture:			mtx = GetMatrixStack(eMatrix_Texture).back(); break;
		default:								mtx = mvModelView.back(); break;
		}
		if(aOp == eGpuProgramMatrixOp_Transpose || aOp == eGpuProgramMatrixOp_InverseTranspose) mtx = Transpose(mtx);
		if(aOp == eGpuProgramMatrixOp_Inverse || aOp == eGpuProgramMatrixOp_InverseTranspose) mtx = Invert(mtx);
		memcpy(apDest, mtx.m, sizeof(mtx.m));
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::BeginQuery(VkQueryPool aPool, uint32_t alIndex)
	{
		// The query spans whole render passes, so it must begin outside of one.
		mpCommandList->clearState();
		VkCommandBuffer commandBuffer = mpCommandList->getNativeObject(nvrhi::ObjectTypes::VK_CommandBuffer);
		mContext.vkCmdBeginQuery(commandBuffer, aPool, alIndex, VK_QUERY_CONTROL_PRECISE_BIT);
		mbQueryActive = true;
	}

	void cLowLevelGraphicsNVRHI::EndQuery(VkQueryPool aPool, uint32_t alIndex)
	{
		mpCommandList->clearState();
		VkCommandBuffer commandBuffer = mpCommandList->getNativeObject(nvrhi::ObjectTypes::VK_CommandBuffer);
		mContext.vkCmdEndQuery(commandBuffer, aPool, alIndex);
		mbQueryActive = false;
	}

	//-----------------------------------------------------------------------

	uint64_t cLowLevelGraphicsNVRHI::Submit()
	{
		if(mpTimer)
		{
			mpCommandList->endTimerQuery(mpTimer);
			mvSubmittedTimers.push_back(mpTimer);
			mpTimer = nullptr;
		}
		mpCommandList->close();
		const uint64_t lId = GetDevice()->executeCommandList(mpCommandList);
		mvSubmissions.push_back(lId);

		// This also keeps the CPU from running ahead of the GPU.
		while((int)mvSubmissions.size() > klMaxCommandListsInFlight)
		{
			mContext.WaitForSubmission(mvSubmissions.front());
			mvSubmissions.pop_front();
		}

		while(!mvSubmittedTimers.empty() && GetDevice()->pollTimerQuery(mvSubmittedTimers.front()))
		{
			nvrhi::TimerQueryHandle pTimer = mvSubmittedTimers.front();
			mvSubmittedTimers.pop_front();
			mStats.mfGpuTime += GetDevice()->getTimerQueryTime(pTimer) * 1000.0;
			GetDevice()->resetTimerQuery(pTimer);
			mvFreeTimers.push_back(pTimer);
		}

		GetDevice()->runGarbageCollection();
		OpenCommandList();
		return lId;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PROTECTED METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cLowLevelGraphicsNVRHI::OnWindowModeChanged()
	{
		if(!mpCommandList) return false;
		mContext.InvalidateSwapchain();
		return true;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::OnDrawableResized()
	{
		if(!mpCommandList) return;
		Submit();
		mContext.WaitIdle();
		mContext.InvalidateSwapchain();
		if(!CreateRenderTargets()) FatalError("Could not create render targets for the new window size\n");
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cLowLevelGraphicsNVRHI::CreateSharedResources()
	{
		nvrhi::IDevice *pDevice = GetDevice();

		if(!mFixedVertexStage.Create(pDevice, "Fixed.vert", eGpuProgramType_Vertex) ||
			!mFixedFragmentStage.Create(pDevice, "Fixed.frag", eGpuProgramType_Fragment) ||
			!mPresentVertexStage.Create(pDevice, "Present.vert", eGpuProgramType_Vertex) ||
			!mPresentFragmentStage.Create(pDevice, "Present.frag", eGpuProgramType_Fragment) ||
			!mExpandStage.Create(pDevice, "HdrExpand.frag", eGpuProgramType_Fragment)) return false;

		// All programs share one layout.
		nvrhi::BindingLayoutDesc layoutDesc;
		layoutDesc.visibility = nvrhi::ShaderType::AllGraphics;
		const size_t vSizes[eConstantBuffer_LastEnum] = { klMaxUniformSize, klMaxUniformSize,
															sizeof(cVertexStateNVRHI), sizeof(cFragmentStateNVRHI) };
		for(int i=0; i<eConstantBuffer_LastEnum; ++i)
		{
			layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(i));
			mvConstantBuffers[i] = pDevice->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(
										(uint32_t)vSizes[i], "Constants", klConstantVersions));
			if(!mvConstantBuffers[i]) return false;
		}
		for(int i=0; i<MAX_TEXTUREUNITS; ++i)
		{
			layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(i));
			layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(klCubeSlot + i));
			layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(i));
		}
		for(int i=0; i<klFixedUnitsNVRHI; ++i)
			layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(klVolumeSlot + i));
		layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(klExposureSlot));
		layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(klParticleLightSlot));
		mpBindingLayout = pDevice->createBindingLayout(layoutDesc);

		// Stand in for vertex attributes and textures that are not set
		nvrhi::BufferDesc bufferDesc;
		bufferDesc.byteSize = 16;
		bufferDesc.isVertexBuffer = true;
		bufferDesc.debugName = "Null vertices";
		bufferDesc.initialState = nvrhi::ResourceStates::VertexBuffer;
		bufferDesc.keepInitialState = true;
		mpNullVertices = pDevice->createBuffer(bufferDesc);

		nvrhi::TextureDesc textureDesc;
		textureDesc.format = nvrhi::Format::RGBA8_UNORM;
		textureDesc.debugName = "Black";
		textureDesc.isRenderTarget = true;
		textureDesc.initialState = nvrhi::ResourceStates::ShaderResource;
		textureDesc.keepInitialState = true;
		mpBlackTexture = pDevice->createTexture(textureDesc);
		textureDesc.dimension = nvrhi::TextureDimension::TextureCube;
		textureDesc.arraySize = 6;
		mpBlackCube = pDevice->createTexture(textureDesc);
		textureDesc.dimension = nvrhi::TextureDimension::Texture3D;
		textureDesc.arraySize = 1;
		textureDesc.isRenderTarget = false;
		mpBlackVolume = pDevice->createTexture(textureDesc);
		textureDesc.dimension = nvrhi::TextureDimension::Texture2D;
		textureDesc.format = nvrhi::Format::RGBA16_FLOAT;
		textureDesc.debugName = "Current exposure";
		mpExposure = pDevice->createTexture(textureDesc);
		textureDesc.width = klRayTracingParticleRowSize;
		textureDesc.height = klRayTracingParticleRows;
		textureDesc.debugName = "Current particle light";
		mpParticleLight = pDevice->createTexture(textureDesc);
		if(!mpExposure || !mpParticleLight) return false;
		mpDefaultSampler = pDevice->createSampler(nvrhi::SamplerDesc());

		// Present pass
		nvrhi::BindingLayoutDesc presentDesc;
		presentDesc.visibility = nvrhi::ShaderType::Pixel;
		presentDesc.bindings = { nvrhi::BindingLayoutItem::Texture_SRV(0), nvrhi::BindingLayoutItem::Sampler(0),
								nvrhi::BindingLayoutItem::VolatileConstantBuffer(0) };
		mpPresentLayout = pDevice->createBindingLayout(presentDesc);
		mpPresentConstants = pDevice->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(32, "Present constants", 16));
		mpPresentSampler = pDevice->createSampler(nvrhi::SamplerDesc().setAllFilters(false));

		return mpBindingLayout && mpNullVertices && mpBlackTexture && mpBlackCube && mpBlackVolume && mpDefaultSampler &&
				mpPresentLayout && mpPresentConstants && mpPresentSampler;
	}

	//-----------------------------------------------------------------------

	bool cLowLevelGraphicsNVRHI::CreateRenderTargets()
	{
		mpPresentBindings = nullptr;
		mpExpandInput = nullptr;
		mpExpandBindings = nullptr;
		mpExpandPipeline = nullptr;
		mpFramebuffer = nullptr;
		mpColorTarget = nullptr;
		mpDepthTarget = nullptr;
		mpResolvedColor = nullptr;

		nvrhi::TextureDesc desc;
		desc.width = std::max(mvScreenSize.x, 1);
		desc.height = std::max(mvScreenSize.y, 1);
		desc.sampleCount = std::max(mlMultisampling, 1);
		desc.dimension = mlMultisampling ? nvrhi::TextureDimension::Texture2DMS : nvrhi::TextureDimension::Texture2D;
		desc.isRenderTarget = true;
		desc.keepInitialState = true;

		desc.format = mContext.GetColorFormat();
		desc.debugName = "Color target";
		desc.initialState = nvrhi::ResourceStates::RenderTarget;
		mpColorTarget = GetDevice()->createTexture(desc);

		desc.format = mContext.GetDepthFormat();
		desc.debugName = "Depth target";
		desc.isShaderResource = false;
		desc.initialState = nvrhi::ResourceStates::DepthWrite;
		mpDepthTarget = GetDevice()->createTexture(desc);

		if(mlMultisampling)
		{
			desc.format = mContext.GetColorFormat();
			desc.debugName = "Resolved color";
			desc.sampleCount = 1;
			desc.dimension = nvrhi::TextureDimension::Texture2D;
			desc.isShaderResource = true;
			desc.initialState = nvrhi::ResourceStates::ShaderResource;
			mpResolvedColor = GetDevice()->createTexture(desc);
			if(!mpResolvedColor) return false;
		}
		if(!mpColorTarget || !mpDepthTarget) return false;

		mpFramebuffer = GetDevice()->createFramebuffer(nvrhi::FramebufferDesc()
							.addColorAttachment(mpColorTarget).setDepthAttachment(mpDepthTarget));
		return mpFramebuffer != nullptr;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::OpenCommandList()
	{
		mpCommandList->open();
		if(mStats.mbActive)
		{
			if(mvFreeTimers.empty()) mpTimer = GetDevice()->createTimerQuery();
			else
			{
				mpTimer = mvFreeTimers.back();
				mvFreeTimers.pop_back();
			}
			if(mpTimer) mpCommandList->beginTimerQuery(mpTimer);
		}
		++mlCommandListId;
		mlPendingUpload = 0;
		// The old command list has made them readable at its end.
		mvChangedTextures.clear();
		mlDrawsInCommandList = 0;
		mbConstantsLost = true;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::WriteConstants(eConstantBuffer aBuffer, const void *apData)
	{
		const size_t vSizes[eConstantBuffer_LastEnum] = { klMaxUniformSize, klMaxUniformSize,
															sizeof(cVertexStateNVRHI), sizeof(cFragmentStateNVRHI) };
		mpCommandList->writeBuffer(mvConstantBuffers[aBuffer], apData, vSizes[aBuffer]);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::ActivatePrograms()
	{
		// Matrices of the state get their value when a program is activated.
		if(mpVertexProgram && mpVertexProgram->GetStage().mpShader)		mpVertexProgram->ApplyValues();
		if(mpFragmentProgram && mpFragmentProgram->GetStage().mpShader)	mpFragmentProgram->ApplyValues();
		if(mpVertexProgram)		ApplyProgramTextures(mpVertexProgram);
		if(mpFragmentProgram)	ApplyProgramTextures(mpFragmentProgram);
	}

	//-----------------------------------------------------------------------

	std::vector<cMatrixNVRHI>& cLowLevelGraphicsNVRHI::GetMatrixStack(eMatrix aType)
	{
		switch(aType)
		{
		case eMatrix_Projection:	return mvProjection;
		case eMatrix_Texture:		return mvUnits[std::min(mlActiveUnit, (unsigned int)MAX_TEXTUREUNITS-1)].mvMatrixStack;
		default:					return mvModelView;
		}
	}

	void cLowLevelGraphicsNVRHI::MultiplyMatrix(eMatrix aType, const cMatrixNVRHI &aMtx)
	{
		cMatrixNVRHI &top = GetMatrixStack(aType).back();
		top = Multiply(top, aMtx);
	}

	//-----------------------------------------------------------------------

	nvrhi::IInputLayout* cLowLevelGraphicsNVRHI::GetInputLayout(const cVertexArraysNVRHI &aArrays, unsigned int &alKey)
	{
		alKey = aArrays.mlStride << 16;
		for(int i=0; i<eVertexAttributeNVRHI_LastEnum; ++i)
			if(aArrays.mvElements[i]) alKey |= (aArrays.mvElements[i] == 3 ? 1 : 2) << (i*2);

		nvrhi::InputLayoutHandle &pLayout = m_mapInputLayouts[alKey];
		if(!pLayout)
		{
			nvrhi::VertexAttributeDesc vDescs[eVertexAttributeNVRHI_LastEnum];
			for(int i=0; i<eVertexAttributeNVRHI_LastEnum; ++i)
			{
				const int lElements = aArrays.mvElements[i];
				vDescs[i].name = "ATTRIBUTE" + std::to_string(i);
				vDescs[i].bufferIndex = i;
				vDescs[i].format = lElements == 3 ? nvrhi::Format::RGB32_FLOAT : nvrhi::Format::RGBA32_FLOAT;
				// All vertices read the same null vertex if there is no array.
				if(lElements) vDescs[i].elementStride = aArrays.mlStride ? aArrays.mlStride : lElements * sizeof(float);
			}
			pLayout = GetDevice()->createInputLayout(vDescs, eVertexAttributeNVRHI_LastEnum, mFixedVertexStage.mpShader);
		}
		return pLayout;
	}

	//-----------------------------------------------------------------------

	nvrhi::IGraphicsPipeline* cLowLevelGraphicsNVRHI::GetPipeline(const cPipelineState &aState)
	{
		if(mpLastPipeline && memcmp(&aState, &mLastPipelineState, sizeof(aState)) == 0) return mpLastPipeline;
		mLastPipelineState = aState;

		nvrhi::GraphicsPipelineHandle &pPipeline = m_mapPipelines[aState];
		mpLastPipeline = pPipeline;
		if(pPipeline) return pPipeline;

		nvrhi::GraphicsPipelineDesc desc;
		desc.primType = (nvrhi::PrimitiveType)aState.mlPrimitive;
		desc.inputLayout = m_mapInputLayouts[aState.mlVertexLayout];
		desc.VS = aState.mpVertexShader;
		desc.PS = aState.mpFragmentShader;
		desc.bindingLayouts = { mpBindingLayout };

		nvrhi::BlendState::RenderTarget &blend = desc.renderState.blendState.targets[0];
		blend.blendEnable = aState.mbBlend;
		blend.srcBlend = ToBlendFactor(aState.mlSrcColor);
		blend.destBlend = ToBlendFactor(aState.mlDestColor);
		blend.srcBlendAlpha = ToBlendFactor(aState.mlSrcAlpha);
		blend.destBlendAlpha = ToBlendFactor(aState.mlDestAlpha);
		blend.colorWriteMask = (nvrhi::ColorMask)aState.mlColorMask;

		nvrhi::DepthStencilState &depth = desc.renderState.depthStencilState;
		depth.depthTestEnable = aState.mbDepthTest;
		depth.depthWriteEnable = aState.mbDepthTest && aState.mbDepthWrite;
		depth.depthFunc = ToComparison(aState.mlDepthFunc);
		depth.stencilEnable = aState.mbStencil;
		depth.stencilReadMask = aState.mlStencilMask;
		depth.stencilWriteMask = 0xFF;
		depth.dynamicStencilRef = true;
		nvrhi::DepthStencilState::StencilOpDesc *vFaces[2] = { &depth.frontFaceStencil, &depth.backFaceStencil };
		for(int i=0; i<2; ++i)
		{
			vFaces[i]->stencilFunc = ToComparison(aState.mvStencil[i].mlFunc);
			vFaces[i]->failOp = ToStencilOp(aState.mvStencil[i].mlFail);
			vFaces[i]->depthFailOp = ToStencilOp(aState.mvStencil[i].mlDepthFail);
			vFaces[i]->passOp = ToStencilOp(aState.mvStencil[i].mlPass);
		}

		nvrhi::RasterState &raster = desc.renderState.rasterState;
		raster.cullMode = aState.mbCull ? nvrhi::RasterCullMode::Back : nvrhi::RasterCullMode::None;
		// The rows of the picture are upside down for Vulkan, which turns the winding around.
		raster.frontCounterClockwise = !aState.mbFrontIsCCW;
		raster.depthClipEnable = true;
		raster.scissorEnable = true;
		raster.multisampleEnable = mlMultisampling > 0;

		pPipeline = GetDevice()->createGraphicsPipeline(desc, mpFramebuffer->getFramebufferInfo());
		if(!pPipeline) Error("Could not create a graphics pipeline\n");
		mpLastPipeline = pPipeline;
		return pPipeline;
	}

	//-----------------------------------------------------------------------

	nvrhi::IBindingSet* cLowLevelGraphicsNVRHI::GetBindingSet(const cShaderStageNVRHI *apFragmentStage)
	{
		cBindingKey key;
		for(int i=0; i<MAX_TEXTUREUNITS; ++i)
		{
			key.mvFlat[i] = mpBlackTexture;
			key.mvCube[i] = mpBlackCube;
			key.mvSamplers[i] = mpDefaultSampler;
		}
		for(int i=0; i<klFixedUnitsNVRHI; ++i) key.mvVolume[i] = mpBlackVolume;

		auto pAdd = [&](int alUnit, eTextureTarget aTarget)
		{
			cTextureNVRHI *pTexture = mvUnits[alUnit].mvBound[aTarget];
			nvrhi::ITexture *pData = pTexture ? pTexture->GetCurrentTexture() : NULL;
			if(pData == NULL) return;
			if(aTarget == eTextureTarget_CubeMap)	key.mvCube[alUnit] = pData;
			else if(aTarget == eTextureTarget_3D)	key.mvVolume[alUnit] = pData;
			else									key.mvFlat[alUnit] = pData;
			key.mvSamplers[alUnit] = pTexture->GetSampler();
		};

		if(apFragmentStage)
		{
			for(const cShaderStageNVRHI::cSampler &sampler : apFragmentStage->mvSamplers) pAdd(sampler.mlUnit, sampler.mTarget);
		}
		else
		{
			for(int i=0; i<klFixedUnitsNVRHI; ++i)
				if(mFragmentState.mvUnitType[i] != 0) pAdd(i, mvUnits[i].mEnabled);
		}

		if(mpLastBindingSet && memcmp(&key, &mLastBindingKey, sizeof(key)) == 0) return mpLastBindingSet;
		mLastBindingKey = key;

		cCachedBindingSet &cached = m_mapBindingSets[key];
		cached.mlLastFrame = mlFrame;
		if(!cached.mpSet)
		{
			nvrhi::BindingSetDesc desc;
			for(int i=0; i<eConstantBuffer_LastEnum; ++i)
				desc.addItem(nvrhi::BindingSetItem::ConstantBuffer(i, mvConstantBuffers[i]));
			for(int i=0; i<MAX_TEXTUREUNITS; ++i)
			{
				desc.addItem(nvrhi::BindingSetItem::Texture_SRV(i, key.mvFlat[i]));
				desc.addItem(nvrhi::BindingSetItem::Texture_SRV(klCubeSlot + i, key.mvCube[i]));
				desc.addItem(nvrhi::BindingSetItem::Sampler(i, key.mvSamplers[i]));
			}
			for(int i=0; i<klFixedUnitsNVRHI; ++i)
				desc.addItem(nvrhi::BindingSetItem::Texture_SRV(klVolumeSlot + i, key.mvVolume[i]));
			desc.addItem(nvrhi::BindingSetItem::Texture_SRV(klExposureSlot, mpExposure));
			desc.addItem(nvrhi::BindingSetItem::Texture_SRV(klParticleLightSlot, mpParticleLight));
			cached.mpSet = GetDevice()->createBindingSet(desc, mpBindingLayout);
		}
		mpLastBindingSet = cached.mpSet;
		return cached.mpSet;
	}

	//-----------------------------------------------------------------------

	bool cLowLevelGraphicsNVRHI::PrepareDraw(nvrhi::PrimitiveType aType, const cVertexArraysNVRHI &aArrays,
											const cGeometrySlice *apIndices)
	{
		if(mlDrawsInCommandList >= klMaxDrawsPerCommandList && !mbQueryActive) Submit();
		++mlDrawsInCommandList;

		cGpuProgramNVRHI *pVertexProgram = mpVertexProgram && mpVertexProgram->GetStage().mpShader ? mpVertexProgram : NULL;
		cGpuProgramNVRHI *pFragmentProgram = mpFragmentProgram && mpFragmentProgram->GetStage().mpShader ? mpFragmentProgram : NULL;

		////////////////////////////////
		// State of the vertex stage
		mVertexState.mModelView = mvModelView.back();
		mVertexState.mModelViewProj = Multiply(mvProjection.back(), mvModelView.back());
		for(int i=0; i<klFixedUnitsNVRHI; ++i) mVertexState.mvTextureMatrix[i] = mvUnits[i].mvMatrixStack.back();
		mVertexState.mlAttributeMask = 0;
		for(int i=0; i<eVertexAttributeNVRHI_LastEnum; ++i)
			if(aArrays.mvElements[i]) mVertexState.mlAttributeMask |= 1 << i;

		if(mbConstantsLost || memcmp(&mVertexState, &mWrittenVertexState, sizeof(mVertexState)) != 0)
		{
			WriteConstants(eConstantBuffer_VertexState, &mVertexState);
			mWrittenVertexState = mVertexState;
		}

		////////////////////////////////
		// State of the fragment stage
		for(int i=0; i<klFixedUnitsNVRHI; ++i)
		{
			int lType = 0;
			if(pFragmentProgram == NULL)
			{
				switch(mvUnits[i].mEnabled)
				{
				case eTextureTarget_2D:			lType = 1; break;
				case eTextureTarget_1D:			lType = 2; break;
				case eTextureTarget_Rect:		lType = 3; break;
				case eTextureTarget_CubeMap:	lType = 4; break;
				case eTextureTarget_3D:			lType = 5; break;
				default: break;
				}
			}
			mFragmentState.mvUnitType[i] = lType;
		}
		// Not for materials that multiply the picture, and not for refractions, which replace
		// it with a copy. Those already have the exposure.
		const bool bOwnColor = mState.mbBlend ? mState.mlDestColor != eBlendFunc_SrcColor : pFragmentProgram == NULL;
		mFragmentState.mfExposed = mbExposed && bOwnColor ? 1.0f : 0.0f;
		const bool bMultiplies = mState.mbBlend && (mState.mlDestColor == eBlendFunc_SrcColor || mState.mlSrcColor == eBlendFunc_DestColor);
		mFragmentState.mfWhiteValue = mfWhiteValue < 1.0f && !bMultiplies ? mfWhiteValue : 0.0f;

		if(mbConstantsLost || memcmp(&mFragmentState, &mWrittenFragmentState, sizeof(mFragmentState)) != 0)
		{
			WriteConstants(eConstantBuffer_FragmentState, &mFragmentState);
			mWrittenFragmentState = mFragmentState;
		}

		////////////////////////////////
		// Uniforms of the programs
		cGpuProgramNVRHI *vPrograms[2] = { pVertexProgram, pFragmentProgram };
		for(int i=0; i<2; ++i)
		{
			if(vPrograms[i] == NULL)
			{
				static const unsigned char vZero[klMaxUniformSize] = {};
				if(mbConstantsLost) WriteConstants((eConstantBuffer)i, vZero);
				if(mbConstantsLost) mvWrittenPrograms[i] = NULL;
				continue;
			}
			if(mbConstantsLost || vPrograms[i]->mbUniformsDirty || mvWrittenPrograms[i] != vPrograms[i])
			{
				WriteConstants((eConstantBuffer)i, vPrograms[i]->GetUniformData());
				vPrograms[i]->mbUniformsDirty = false;
				mvWrittenPrograms[i] = vPrograms[i];
			}
		}
		mbConstantsLost = false;

		////////////////////////////////
		// Pipeline
		const cShaderStageNVRHI &vertexStage = pVertexProgram ? pVertexProgram->GetStage() : mFixedVertexStage;
		const cShaderStageNVRHI &fragmentStage = pFragmentProgram ? pFragmentProgram->GetStage() : mFixedFragmentStage;

		cPipelineState key;
		memcpy(&key, &mState, sizeof(key));
		key.mbAlphaTest = mState.mbAlphaTest && mFragmentState.mlAlphaFunc != eAlphaTestFunc_Always;
		key.mlPrimitive = (unsigned char)aType;
		GetInputLayout(aArrays, key.mlVertexLayout);
		key.mpVertexShader = vertexStage.mpShader;
		key.mpFragmentShader = key.mbAlphaTest ? fragmentStage.mpAlphaTestShader : fragmentStage.mpShader;
		// States without effect must not lead to more pipelines.
		if(!key.mbBlend) key.mlSrcColor = key.mlDestColor = key.mlSrcAlpha = key.mlDestAlpha = 0;
		if(!key.mbDepthTest) { key.mbDepthWrite = false; key.mlDepthFunc = 0; }
		if(!key.mbStencil) { key.mlStencilMask = 0; memset(key.mvStencil, 0, sizeof(key.mvStencil)); }

		nvrhi::GraphicsState state;
		state.pipeline = GetPipeline(key);
		if(state.pipeline == nullptr) return false;
		state.framebuffer = mpFramebuffer;
		state.dynamicStencilRefValue = (uint8_t)mlStencilRef;

		nvrhi::Viewport viewport(mvJitter.x, mvJitter.x + (float)mvScreenSize.x, mvJitter.y, mvJitter.y + (float)mvScreenSize.y, 0.0f, 1.0f);
		state.viewport.addViewport(viewport);
		state.viewport.addScissorRect(mbScissor ? mScissorRect : nvrhi::Rect(mvScreenSize.x, mvScreenSize.y));

		state.bindings = { GetBindingSet(pFragmentProgram ? &fragmentStage : NULL) };

		for(int i=0; i<eVertexAttributeNVRHI_LastEnum; ++i)
		{
			const cGeometrySlice &slice = aArrays.mvElements[i] ? aArrays.mvSlices[i] : mNullSlice;
			state.vertexBuffers.push_back(nvrhi::VertexBufferBinding().setBuffer(slice.mpBuffer).setSlot(i).setOffset(slice.mlOffset));
		}
		if(apIndices)
		{
			state.indexBuffer.buffer = apIndices->mpBuffer;
			state.indexBuffer.offset = (uint32_t)apIndices->mlOffset;
			state.indexBuffer.format = nvrhi::Format::R32_UINT;
		}

		mpCommandList->setGraphicsState(state);
		return true;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::DrawVertices(nvrhi::PrimitiveType aType, const float *apVertices, int alCount, tVtxBatchFlag aFlags)
	{
		cGeometrySlice slice;
		const size_t lSize = sizeof(float) * klBatchStride * alCount;
		memcpy(mpGeometryHeap->AllocTransient(lSize, slice), apVertices, lSize);

		cVertexArraysNVRHI arrays;
		arrays.mlStride = sizeof(float) * klBatchStride;
		auto pAdd = [&](int alAttribute, int alFirstFloat, int alElements)
		{
			cGeometrySlice part = slice;
			part.mlOffset += sizeof(float) * alFirstFloat;
			arrays.Set(alAttribute, part, alElements);
		};
		pAdd(eVertexAttributeNVRHI_Position, 0, 3);
		if(aFlags & eVtxBatchFlag_Color0)	pAdd(eVertexAttributeNVRHI_Color, 3, 4);
		if(aFlags & eVtxBatchFlag_Normal)	pAdd(eVertexAttributeNVRHI_Normal, 10, 3);
		// All units have the same coordinates.
		if(aFlags & eVtxBatchFlag_Texture0)	pAdd(eVertexAttributeNVRHI_TexCoord0, 7, 3);
		if(aFlags & eVtxBatchFlag_Texture1)	pAdd(eVertexAttributeNVRHI_TexCoord0+1, 7, 3);
		if(aFlags & eVtxBatchFlag_Texture2)	pAdd(eVertexAttributeNVRHI_TexCoord0+2, 7, 3);

		if(!mvTempIndices.empty())
		{
			cGeometrySlice indices;
			const size_t lIndexSize = sizeof(unsigned int) * mvTempIndices.size();
			memcpy(mpGeometryHeap->AllocTransient(lIndexSize, indices), mvTempIndices.data(), lIndexSize);
			if(PrepareDraw(aType, arrays, &indices))
			{
				mpCommandList->drawIndexed(nvrhi::DrawArguments().setVertexCount((uint32_t)mvTempIndices.size()));
				mStats.AddDraw(GetTriangleNum(aType, (int)mvTempIndices.size()));
			}
		}
		else if(PrepareDraw(aType, arrays, NULL))
		{
			mpCommandList->draw(nvrhi::DrawArguments().setVertexCount(alCount));
			mStats.AddDraw(GetTriangleNum(aType, alCount));
		}
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::DrawVertices(nvrhi::PrimitiveType aType, const cVertex *apVertices, int alCount)
	{
		float vData[klBatchStride * 4];
		for(int i=0; i<alCount; ++i)
		{
			const cVertex &vtx = apVertices[i];
			const float vVertex[klBatchStride] = { vtx.pos.x, vtx.pos.y, vtx.pos.z, vtx.col.r, vtx.col.g, vtx.col.b, vtx.col.a,
													vtx.tex.x, vtx.tex.y, vtx.tex.z, 0, 0, 1 };
			memcpy(&vData[i*klBatchStride], vVertex, sizeof(vVertex));
		}
		mvTempIndices.clear();
		DrawVertices(aType, vData, alCount, eVtxBatchFlag_Position | eVtxBatchFlag_Color0 | eVtxBatchFlag_Texture0);

		// The last values stay active in OpenGL.
		const cVertex &last = apVertices[alCount-1];
		SetColor(last.col);
		float *pCurrent = mVertexState.mvCurrentTexCoord[0];
		pCurrent[0] = last.tex.x; pCurrent[1] = last.tex.y; pCurrent[2] = last.tex.z; pCurrent[3] = 1;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::DrawLines(nvrhi::PrimitiveType aType, const std::vector<cVector3f> &avPoints, const cColor &aCol)
	{
		SetColor(aCol);
		std::vector<float> vData(avPoints.size() * klBatchStride, 0.0f);
		for(size_t i=0; i<avPoints.size(); ++i)
		{
			vData[i*klBatchStride] = avPoints[i].x;
			vData[i*klBatchStride+1] = avPoints[i].y;
			vData[i*klBatchStride+2] = avPoints[i].z;
		}
		mvTempIndices.clear();
		DrawVertices(aType, vData.data(), (int)avPoints.size(), eVtxBatchFlag_Position);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::DrawClearColor()
	{
		// Use the normal drawing with everything switched off but the color mask.
		const cPipelineState oldState = mState;
		cGpuProgramNVRHI *pOldVertexProgram = mpVertexProgram, *pOldFragmentProgram = mpFragmentProgram;
		const cVertexStateNVRHI oldVertexState = mVertexState;
		eTextureTarget vOldEnabled[klFixedUnitsNVRHI];
		for(int i=0; i<klFixedUnitsNVRHI; ++i)
		{
			vOldEnabled[i] = mvUnits[i].mEnabled;
			mvUnits[i].mEnabled = eTextureTarget_LastEnum;
		}
		mpVertexProgram = mpFragmentProgram = NULL;
		mVertexState.mlClipPlaneMask = 0;
		mState.mbBlend = mState.mbDepthTest = mState.mbAlphaTest = mState.mbCull = mState.mbStencil = false;
		mvModelView.push_back(gIdentity);
		mvProjection.push_back(gIdentity);

		DrawLines(nvrhi::PrimitiveType::TriangleFan,
					{cVector3f(-1,-1,0), cVector3f(1,-1,0), cVector3f(1,1,0), cVector3f(-1,1,0)}, mClearColor);

		mvModelView.pop_back();
		mvProjection.pop_back();
		mState = oldState;
		mVertexState = oldVertexState;
		mpVertexProgram = pOldVertexProgram;
		mpFragmentProgram = pOldFragmentProgram;
		for(int i=0; i<klFixedUnitsNVRHI; ++i) mvUnits[i].mEnabled = vOldEnabled[i];
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::FlushBatch(tVtxBatchFlag aFlags, bool abQuads, bool abAutoClear)
	{
		const int lVertices = (int)mvBatchVertices.size() / klBatchStride;
		if(lVertices > 0 && !mvBatchIndices.empty())
		{
			if(abQuads)	QuadsToTriangles(mvBatchIndices.data(), (int)mvBatchIndices.size(), mvTempIndices);
			else		mvTempIndices = mvBatchIndices;
			if(!mvTempIndices.empty())
				DrawVertices(nvrhi::PrimitiveType::TriangleList, mvBatchVertices.data(), lVertices, aFlags);
		}
		if(abAutoClear) ClearBatch();
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::AddBatchVertex(const cVector3f &avPos, const cColor &aCol, const cVector3f &avTex, const cVector3f &avNormal)
	{
		const float vVertex[klBatchStride] = { avPos.x, avPos.y, avPos.z, aCol.r, aCol.g, aCol.b, aCol.a,
												avTex.x, avTex.y, avTex.z, avNormal.x, avNormal.y, avNormal.z };
		mvBatchVertices.insert(mvBatchVertices.end(), vVertex, vVertex + klBatchStride);
	}

	//-----------------------------------------------------------------------

	nvrhi::ITexture* cLowLevelGraphicsNVRHI::GetFinishedPicture()
	{
		if(mpScreenFramebuffer) return mpFramebuffer->getDesc().colorAttachments[0].texture;
		if(!mlMultisampling) return mpColorTarget;
		mpCommandList->resolveTexture(mpResolvedColor, nvrhi::TextureSubresourceSet(), mpColorTarget, nvrhi::TextureSubresourceSet());
		return mpResolvedColor;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::SetExposure(nvrhi::ITexture *apExposure)
	{
		mbExposed = apExposure != NULL;
		if(apExposure) mpCommandList->copyTexture(mpExposure, nvrhi::TextureSlice(), apExposure, nvrhi::TextureSlice());
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsNVRHI::SetWorldTarget(nvrhi::IFramebuffer *apTarget)
	{
		if(mpScreenFramebuffer)
		{
			mpFramebuffer = mpScreenFramebuffer;
			mpScreenFramebuffer = nullptr;
			mvScreenSize = mvRealScreenSize;
		}
		if(apTarget)
		{
			mpScreenFramebuffer = mpFramebuffer;
			mvRealScreenSize = mvScreenSize;
			mpFramebuffer = apTarget;
			const nvrhi::FramebufferInfoEx &info = apTarget->getFramebufferInfo();
			mvScreenSize = cVector2l((int)info.width, (int)info.height);
		}
	}

	//-----------------------------------------------------------------------

	bool cLowLevelGraphicsNVRHI::CreatePresentPipeline(nvrhi::IFramebuffer *apFramebuffer)
	{
		const nvrhi::FramebufferInfoEx &info = apFramebuffer->getFramebufferInfo();
		if(mpPresentPipeline && mPresentFormat == info.colorFormats[0]) return true;

		nvrhi::GraphicsPipelineDesc desc;
		desc.primType = nvrhi::PrimitiveType::TriangleList;
		desc.VS = mPresentVertexStage.mpShader;
		desc.PS = mPresentFragmentStage.mpShader;
		desc.bindingLayouts = { mpPresentLayout };
		desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
		desc.renderState.depthStencilState.depthTestEnable = false;
		desc.renderState.depthStencilState.depthWriteEnable = false;
		mpPresentPipeline = GetDevice()->createGraphicsPipeline(desc, info);
		mPresentFormat = info.colorFormats[0];
		return mpPresentPipeline != nullptr;
	}

	//-----------------------------------------------------------------------

	bool cLowLevelGraphicsNVRHI::ExpandPicture()
	{
		nvrhi::ITexture *pPicture = GetFinishedPicture();
		const nvrhi::FramebufferInfoEx &info = mpFramebuffer->getFramebufferInfo();
		if(!mpExpandPipeline)
		{
			// A pass can not read the picture that it draws into.
			nvrhi::TextureDesc copyDesc;
			copyDesc.width = pPicture->getDesc().width;
			copyDesc.height = pPicture->getDesc().height;
			copyDesc.format = pPicture->getDesc().format;
			copyDesc.initialState = nvrhi::ResourceStates::ShaderResource;
			copyDesc.keepInitialState = true;
			copyDesc.debugName = "Picture without HDR";
			mpExpandInput = GetDevice()->createTexture(copyDesc);
			if(!mpExpandInput) return false;

			nvrhi::BindingSetDesc bindingDesc;
			bindingDesc.bindings = {
				nvrhi::BindingSetItem::Texture_SRV(0, mpExpandInput),
				nvrhi::BindingSetItem::Sampler(0, mpPresentSampler),
				nvrhi::BindingSetItem::ConstantBuffer(0, mpPresentConstants)
			};
			mpExpandBindings = GetDevice()->createBindingSet(bindingDesc, mpPresentLayout);
			if(!mpExpandBindings) return false;

			nvrhi::GraphicsPipelineDesc desc;
			desc.primType = nvrhi::PrimitiveType::TriangleList;
			desc.VS = mPresentVertexStage.mpShader;
			desc.PS = mExpandStage.mpShader;
			desc.bindingLayouts = { mpPresentLayout };
			desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
			desc.renderState.rasterState.multisampleEnable = info.sampleCount > 1;
			desc.renderState.depthStencilState.depthTestEnable = false;
			desc.renderState.depthStencilState.depthWriteEnable = false;
			mpExpandPipeline = GetDevice()->createGraphicsPipeline(desc, info);
			if(!mpExpandPipeline) return false;
		}

		mpCommandList->copyTexture(mpExpandInput, nvrhi::TextureSlice(), pPicture, nvrhi::TextureSlice());
		const float vHeadroom[4] = { mfPeak / mfPaperWhite, 0, 0, 0 };
		mpCommandList->writeBuffer(mpPresentConstants, vHeadroom, sizeof(vHeadroom));

		nvrhi::GraphicsState state;
		state.pipeline = mpExpandPipeline;
		state.framebuffer = mpFramebuffer;
		state.bindings = { mpExpandBindings };
		state.viewport.addViewportAndScissorRect(info.getViewport());
		mpCommandList->setGraphicsState(state);
		mpCommandList->draw(nvrhi::DrawArguments().setVertexCount(3));
		return true;
	}

	//-----------------------------------------------------------------------

}
