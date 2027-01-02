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
#include "Implementation/NVRHI/TextureNVRHI.h"

#include "Implementation/NVRHI/LowLevelGraphicsNVRHI.h"
#include "Implementation/SDLBitmap2D.h"
#include "Math/Math.h"
#include "System/LowLevelSystem.h"

#include <algorithm>
#include <cstring>

namespace hpl {

	static int GetMipLevelNum(unsigned int alWidth, unsigned int alHeight)
	{
		int lLevels = 1;
		for(unsigned int lSize = std::max(alWidth, alHeight); lSize > 1; lSize /= 2) ++lLevels;
		return lLevels;
	}

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cTextureNVRHI::cTextureNVRHI(const tString &asName, iPixelFormat *apPxlFmt, cLowLevelGraphicsNVRHI *apGraphics,
									eTextureType aType, bool abUseMipMaps, eTextureTarget aTarget)
		: iTexture(asName, "NVRHI", apPxlFmt, apGraphics, aType, abUseMipMaps, aTarget)
	{
		mpGraphics = apGraphics;

		if(aTarget == eTextureTarget_CubeMap) mbUseMipMaps = false;

		mlWidth = 0;
		mlHeight = 0;
		mlDepth = 1;
		mlBpp = 0;

		mfTimeCount = 0;
		mfTimeDir = 1;

		SetDefaultWrap();
	}

	//-----------------------------------------------------------------------

	cTextureNVRHI::~cTextureNVRHI()
	{
		mpGraphics->OnTextureDestroyed(this);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cTextureNVRHI::CreateFromBitmap(iBitmap2D* pBmp)
	{
		if(mvFrames.empty()) mvFrames.resize(1);
		return CreateFrameFromBitmap(pBmp, 0);
	}

	//-----------------------------------------------------------------------

	bool cTextureNVRHI::CreateAnimFromBitmapVec(tBitmap2DVec *avBitmaps)
	{
		mvFrames.assign(avBitmaps->size(), nullptr);
		for(size_t i=0; i<mvFrames.size(); ++i)
			if(!CreateFrameFromBitmap((*avBitmaps)[i], i)) return false;
		return true;
	}

	//-----------------------------------------------------------------------

	bool cTextureNVRHI::CreateCubeFromBitmapVec(tBitmap2DVec *avBitmaps)
	{
		if(mType == eTextureType_RenderTarget || mTarget != eTextureTarget_CubeMap) return false;

		if(avBitmaps->size() < 6)
		{
			Error("Only %d bitmaps supplied for creation of cube map, 6 needed.\n", (int)avBitmaps->size());
			return false;
		}

		mvFrames.assign(1, nullptr);
		for(int i=0; i<6; ++i)
		{
			SDL_Surface *pSurface = static_cast<cSDLBitmap2D*>((*avBitmaps)[i])->GetSurface();
			if(i == 0)
			{
				mlWidth = pSurface->w;
				mlHeight = pSurface->h;
				mvFrames[0] = CreateTexture(mlWidth, mlHeight, 1, 1);
				if(!mvFrames[0]) return false;
			}
			else if(pSurface->w != (int)mlWidth || pSurface->h != (int)mlHeight)
			{
				Error("The sides of the cube map '%s' have different sizes\n", msName.c_str());
				return false;
			}

			int lChannels = 0;
			ePixelLayout layout = GetSurfaceLayout(pSurface, lChannels);
			mlBpp = lChannels * 8;
			tPixels vPixels = ConvertPixels((unsigned char*)pSurface->pixels, layout, lChannels * mlWidth, mlWidth, mlHeight);
			Upload(mvFrames[0], i, vPixels, mlWidth, mlHeight, 1);
		}

		SetDefaultWrap();
		return true;
	}

	//-----------------------------------------------------------------------

	bool cTextureNVRHI::Create(unsigned int alWidth, unsigned int alHeight, cColor aCol)
	{
		// The game draws to the screen and copies from there, it never uses these.
		Error("Render target textures are not supported by the Vulkan backend\n");
		return false;
	}

	//-----------------------------------------------------------------------

	bool cTextureNVRHI::CreateFromArray(unsigned char *apPixelData, int alChannels, const cVector3l &avSize)
	{
		const ePixelLayout vLayouts[] = { ePixelLayout_Luminance, ePixelLayout_LuminanceAlpha, ePixelLayout_RGB, ePixelLayout_RGBA };
		if(alChannels < 1 || alChannels > 4) return false;

		mlWidth = avSize.x;
		mlHeight = mTarget == eTextureTarget_1D ? 1 : avSize.y;
		mlDepth = mTarget == eTextureTarget_3D ? avSize.z : 1;
		mlBpp = alChannels * 8;

		if(!cMath::IsPow2(mlHeight) || !cMath::IsPow2(mlWidth) || !cMath::IsPow2(mlDepth))
			Warning("Texture '%s' does not have a pow2 size!\n", msName.c_str());

		const int lMipLevels = (mbUseMipMaps && mTarget != eTextureTarget_Rect && mTarget != eTextureTarget_3D) ?
								GetMipLevelNum(mlWidth, mlHeight) : 1;

		mvFrames.assign(1, CreateTexture(mlWidth, mlHeight, mlDepth, lMipLevels));
		if(!mvFrames[0]) return false;

		tPixels vPixels = ConvertPixels(apPixelData, vLayouts[alChannels-1], alChannels * mlWidth, mlWidth, mlHeight * mlDepth);
		if(mlDepth > 1)
		{
			mpGraphics->GetCommandList()->writeTexture(mvFrames[0], 0, 0, vPixels.data(), mlWidth*4, mlWidth*mlHeight*4);
			mpGraphics->OnTextureChanged(mvFrames[0]);
			mpGraphics->OnUpload(vPixels.size());
		}
		else
		{
			Upload(mvFrames[0], 0, vPixels, mlWidth, mlHeight, lMipLevels);
		}

		SetDefaultWrap();
		return true;
	}

	//-----------------------------------------------------------------------

	void cTextureNVRHI::SetPixels2D(int alLevel, const cVector2l& avOffset, const cVector2l& avSize,
									eColorDataFormat aDataFormat, void *apPixelData)
	{
		if(mTarget != eTextureTarget_2D && mTarget != eTextureTarget_Rect) return;
		if(aDataFormat == eColorDataFormat_ALPHA) return;
		nvrhi::ITexture *pTexture = GetCurrentTexture();
		if(pTexture == NULL || avSize.x <= 0 || avSize.y <= 0) return;

		const nvrhi::TextureDesc &texDesc = pTexture->getDesc();
		if(avOffset.x < 0 || avOffset.y < 0 || alLevel >= (int)texDesc.mipLevels ||
			avOffset.x + avSize.x > (int)std::max(texDesc.width >> alLevel, 1u) ||
			avOffset.y + avSize.y > (int)std::max(texDesc.height >> alLevel, 1u)) return;

		ePixelLayout layout = ePixelLayout_RGBA;
		switch(aDataFormat)
		{
		case eColorDataFormat_RGB:		layout = ePixelLayout_RGB; break;
		case eColorDataFormat_BGR:		layout = ePixelLayout_BGR; break;
		case eColorDataFormat_BGRA:		layout = ePixelLayout_BGRA; break;
		default: break;
		}
		tPixels vPixels = ConvertPixels((unsigned char*)apPixelData, layout, avSize.x * GetLayoutSize(layout), avSize.x, avSize.y);

		// Only whole levels can be written directly.
		nvrhi::TextureDesc desc;
		desc.width = avSize.x;
		desc.height = avSize.y;
		desc.format = nvrhi::Format::RGBA8_UNORM;
		desc.debugName = "Texture update";
		nvrhi::IDevice *pDevice = mpGraphics->GetDevice();
		nvrhi::StagingTextureHandle pStaging = pDevice->createStagingTexture(desc, nvrhi::CpuAccessMode::Write);
		size_t lPitch = 0;
		unsigned char *pDest = pStaging ? (unsigned char*)pDevice->mapStagingTexture(pStaging, nvrhi::TextureSlice(),
																nvrhi::CpuAccessMode::Write, &lPitch) : NULL;
		if(pDest == NULL) return;
		for(int y=0; y<avSize.y; ++y) memcpy(pDest + lPitch*y, &vPixels[avSize.x*4*y], avSize.x*4);
		pDevice->unmapStagingTexture(pStaging);

		nvrhi::TextureSlice destSlice;
		destSlice.x = avOffset.x;
		destSlice.y = avOffset.y;
		destSlice.width = avSize.x;
		destSlice.height = avSize.y;
		destSlice.mipLevel = alLevel;
		nvrhi::TextureSlice srcSlice;
		srcSlice.width = avSize.x;
		srcSlice.height = avSize.y;
		mpGraphics->GetCommandList()->copyTexture(pTexture, destSlice, pStaging, srcSlice);
		mpGraphics->OnTextureChanged(pTexture);
		mpGraphics->OnUpload(vPixels.size());
	}

	//-----------------------------------------------------------------------

	void cTextureNVRHI::SetFilter(eTextureFilter aFilter)
	{
		if(mFilter == aFilter) return;
		mFilter = aFilter;
		mpSampler = nullptr;
	}

	void cTextureNVRHI::SetAnisotropyDegree(float afX)
	{
		if(afX < 1.0f || afX > (float)mpGraphics->GetCaps(eGraphicCaps_MaxAnisotropicFiltering)) return;
		mfAnisotropyDegree = afX;
		mpSampler = nullptr;
	}

	//-----------------------------------------------------------------------

	void cTextureNVRHI::SetWrapS(eTextureWrap aMode)
	{
		// Rectangle textures can not repeat
		if(mvFrames.empty() || (mTarget == eTextureTarget_Rect && aMode == eTextureWrap_Repeat)) return;
		mvWrap[0] = aMode;
		mpSampler = nullptr;
	}

	void cTextureNVRHI::SetWrapT(eTextureWrap aMode)
	{
		if(mvFrames.empty() || (mTarget == eTextureTarget_Rect && aMode == eTextureWrap_Repeat)) return;
		mvWrap[1] = aMode;
		mpSampler = nullptr;
	}

	void cTextureNVRHI::SetWrapR(eTextureWrap aMode)
	{
		if(mvFrames.empty() || (mTarget == eTextureTarget_Rect && aMode == eTextureWrap_Repeat)) return;
		mvWrap[2] = aMode;
		mpSampler = nullptr;
	}

	//-----------------------------------------------------------------------

	void cTextureNVRHI::Update(float afTimeStep)
	{
		if(mvFrames.size() > 1) AdvanceFrame(afTimeStep * (1.0f/mfFrameTime) * mfTimeDir, mfTimeDir > 0);
	}

	void cTextureNVRHI::NextFrame()
	{
		AdvanceFrame(mfTimeDir, mfTimeDir > 0);
	}

	void cTextureNVRHI::PrevFrame()
	{
		AdvanceFrame(-mfTimeDir, mfTimeDir < 0);
	}

	float cTextureNVRHI::GetT()
	{
		return cMath::Modulus(mfTimeCount, 1.0f);
	}

	//-----------------------------------------------------------------------

	nvrhi::ITexture* cTextureNVRHI::GetCurrentTexture()
	{
		if(mvFrames.empty()) return NULL;
		if(mvFrames.size() == 1) return mvFrames[0];
		return mvFrames[std::min(std::max((int)mfTimeCount, 0), (int)mvFrames.size()-1)];
	}

	nvrhi::ITexture* cTextureNVRHI::UseFormat(nvrhi::Format aFormat)
	{
		nvrhi::ITexture *pTexture = GetCurrentTexture();
		if(pTexture == NULL || pTexture->getDesc().format == aFormat) return pTexture;

		nvrhi::TextureDesc desc = pTexture->getDesc();
		desc.format = aFormat;
		nvrhi::TextureHandle pNew = mpGraphics->GetDevice()->createTexture(desc);
		if(!pNew) return NULL;
		for(nvrhi::TextureHandle &pFrame : mvFrames) if(pFrame == pTexture) pFrame = pNew;
		return pNew;
	}

	//-----------------------------------------------------------------------

	nvrhi::ISampler* cTextureNVRHI::GetSampler()
	{
		if(!mpSampler)
		{
			nvrhi::SamplerAddressMode vModes[3];
			for(int i=0; i<3; ++i)
			{
				switch(mvWrap[i])
				{
				case eTextureWrap_Repeat:			vModes[i] = nvrhi::SamplerAddressMode::Repeat; break;
				case eTextureWrap_ClampToBorder:	vModes[i] = nvrhi::SamplerAddressMode::ClampToBorder; break;
				// GL_CLAMP blends with the border color at the edge, Vulkan has no such mode.
				default:							vModes[i] = nvrhi::SamplerAddressMode::ClampToEdge; break;
				}
			}

			nvrhi::SamplerDesc desc;
			desc.addressU = vModes[0];
			desc.addressV = vModes[1];
			desc.addressW = vModes[2];
			desc.borderColor = nvrhi::Color(0.0f);
			desc.minFilter = true;
			desc.magFilter = true;
			desc.mipFilter = mFilter != eTextureFilter_Bilinear;
			desc.maxAnisotropy = mfAnisotropyDegree;
			mpSampler = mpGraphics->GetCachedSampler(desc);
		}
		return mpSampler;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	int cTextureNVRHI::GetLayoutSize(ePixelLayout aLayout)
	{
		switch(aLayout)
		{
		case ePixelLayout_RGBA:
		case ePixelLayout_BGRA:				return 4;
		case ePixelLayout_RGB:
		case ePixelLayout_BGR:				return 3;
		case ePixelLayout_LuminanceAlpha:	return 2;
		default:							return 1;
		}
	}

	//-----------------------------------------------------------------------

	cTextureNVRHI::tPixels cTextureNVRHI::ConvertPixels(const unsigned char *apSrc, ePixelLayout aLayout, size_t alPitch,
														int alWidth, int alHeight)
	{
		tPixels vDest((size_t)alWidth * alHeight * 4);
		if(apSrc == NULL) return vDest;

		const int lStep = GetLayoutSize(aLayout);
		unsigned char *pDest = vDest.data();
		for(int y=0; y<alHeight; ++y)
		{
			const unsigned char *pSrc = apSrc + alPitch * y;
			if(aLayout == ePixelLayout_RGBA)
			{
				memcpy(pDest, pSrc, (size_t)alWidth * 4);
				pDest += (size_t)alWidth * 4;
				continue;
			}
			for(int x=0; x<alWidth; ++x, pSrc += lStep, pDest += 4)
			{
				switch(aLayout)
				{
				case ePixelLayout_BGRA:	pDest[0]=pSrc[2]; pDest[1]=pSrc[1]; pDest[2]=pSrc[0]; pDest[3]=pSrc[3]; break;
				case ePixelLayout_RGB:	pDest[0]=pSrc[0]; pDest[1]=pSrc[1]; pDest[2]=pSrc[2]; pDest[3]=255; break;
				case ePixelLayout_BGR:	pDest[0]=pSrc[2]; pDest[1]=pSrc[1]; pDest[2]=pSrc[0]; pDest[3]=255; break;
				case ePixelLayout_LuminanceAlpha: pDest[0]=pDest[1]=pDest[2]=pSrc[0]; pDest[3]=pSrc[1]; break;
				case ePixelLayout_Luminance: pDest[0]=pDest[1]=pDest[2]=pSrc[0]; pDest[3]=255; break;
				default:				pDest[0]=pDest[1]=pDest[2]=0; pDest[3]=255; break;
				}
			}
		}
		return vDest;
	}

	//-----------------------------------------------------------------------

	cTextureNVRHI::ePixelLayout cTextureNVRHI::GetSurfaceLayout(SDL_Surface *apSurface, int &alChannels)
	{
		const SDL_PixelFormatDetails *pDetails = SDL_GetPixelFormatDetails(apSurface->format);
		alChannels = pDetails ? pDetails->bytes_per_pixel : 4;

		if(apSurface->format == SDL_PIXELFORMAT_BGRA32)	return ePixelLayout_BGRA;
		if(apSurface->format == SDL_PIXELFORMAT_BGR24)	return ePixelLayout_BGR;
		switch(alChannels)
		{
		// The OpenGL backend uploads these as alpha only data to a texture without alpha.
		case 1: return ePixelLayout_Black;
		case 2: return ePixelLayout_LuminanceAlpha;
		case 3: return ePixelLayout_RGB;
		}
		return ePixelLayout_RGBA;
	}

	//-----------------------------------------------------------------------

	bool cTextureNVRHI::CreateFrameFromBitmap(iBitmap2D *apBmp, size_t alFrame)
	{
		if(mType == eTextureType_RenderTarget)
		{
			Error("Rendertarget cannot be created from bitmap\n");
			return false;
		}

		SDL_Surface *pSurface = static_cast<cSDLBitmap2D*>(apBmp)->GetSurface();
		mlWidth = pSurface->w;
		mlHeight = pSurface->h;

		if((!cMath::IsPow2(mlHeight) || !cMath::IsPow2(mlWidth)) && mTarget != eTextureTarget_Rect)
			Warning("Texture '%s' does not have a pow2 size!\n", msName.c_str());

		int lChannels = 0;
		ePixelLayout layout = GetSurfaceLayout(pSurface, lChannels);
		mlBpp = lChannels * 8;

		// The surfaces are read without their pitch, as the OpenGL backend does.
		tPixels vPixels = ConvertPixels((unsigned char*)pSurface->pixels, layout, lChannels * mlWidth, mlWidth, mlHeight);

		// Lower texture quality skips pixels.
		if(mlSizeLevel > 0 && (int)mlWidth > mvMinLevelSize.x*2)
		{
			const int lOldW = mlWidth;
			int lDiv = 1 << mlSizeLevel;
			mlWidth /= lDiv;
			mlHeight /= lDiv;
			while(mlWidth < (unsigned int)mvMinLevelSize.x)
			{
				mlWidth *= 2;
				mlHeight *= 2;
				lDiv /= 2;
			}

			tPixels vSmall((size_t)mlWidth * mlHeight * 4);
			for(unsigned int y=0; y<mlHeight; ++y)
				for(unsigned int x=0; x<mlWidth; ++x)
					memcpy(&vSmall[(y*mlWidth + x)*4], &vPixels[((size_t)y*lDiv*lOldW + x*lDiv)*4], 4);
			vPixels.swap(vSmall);
		}

		const int lMipLevels = (mbUseMipMaps && mTarget != eTextureTarget_Rect) ?
								GetMipLevelNum(mlWidth, mlHeight) : 1;
		mvFrames[alFrame] = CreateTexture(mlWidth, mlHeight, 1, lMipLevels);
		if(!mvFrames[alFrame]) return false;
		Upload(mvFrames[alFrame], 0, vPixels, mlWidth, mlHeight, lMipLevels);

		SetDefaultWrap();
		return true;
	}

	//-----------------------------------------------------------------------

	nvrhi::TextureHandle cTextureNVRHI::CreateTexture(int alWidth, int alHeight, int alDepth, int alMipLevels)
	{
		nvrhi::TextureDesc desc;
		desc.width = alWidth;
		desc.height = alHeight;
		desc.depth = alDepth;
		desc.mipLevels = alMipLevels;
		desc.format = nvrhi::Format::RGBA8_UNORM;
		desc.debugName = msName;
		desc.initialState = nvrhi::ResourceStates::ShaderResource;
		desc.keepInitialState = true;
		if(mTarget == eTextureTarget_CubeMap)
		{
			desc.dimension = nvrhi::TextureDimension::TextureCube;
			desc.arraySize = 6;
		}
		else if(mTarget == eTextureTarget_3D)
		{
			desc.dimension = nvrhi::TextureDimension::Texture3D;
		}

		nvrhi::TextureHandle pTexture = mpGraphics->GetDevice()->createTexture(desc);
		if(!pTexture) Error("Could not create the texture '%s' (%d x %d)\n", msName.c_str(), alWidth, alHeight);
		return pTexture;
	}

	//-----------------------------------------------------------------------

	void cTextureNVRHI::Upload(nvrhi::ITexture *apTexture, int alSlice, tPixels &avPixels, int alWidth, int alHeight, int alMipLevels)
	{
		size_t lTotal = 0;
		for(int lLevel=0; lLevel<alMipLevels; ++lLevel)
		{
			if(lLevel > 0)
			{
				// Same rounding as gluBuild2DMipmaps
				const int lW = std::max(alWidth/2, 1), lH = std::max(alHeight/2, 1);
				const int lNextX = alWidth > 1 ? 4 : 0, lNextY = alHeight > 1 ? alWidth*4 : 0;
				unsigned char *pDest = avPixels.data();
				for(int y=0; y<lH; ++y)
				{
					const unsigned char *pRow = &avPixels[(size_t)y*2*alWidth*4 * (alHeight > 1 ? 1 : 0)];
					for(int x=0; x<lW; ++x)
					{
						const unsigned char *pSrc = pRow + (alWidth > 1 ? x*8 : 0);
						unsigned char vPixel[4];
						for(int c=0; c<4; ++c)
							vPixel[c] = (unsigned char)((pSrc[c] + pSrc[c+lNextX] + pSrc[c+lNextY] + pSrc[c+lNextX+lNextY] + 2) >> 2);
						memcpy(pDest, vPixel, 4);
						pDest += 4;
					}
				}
				alWidth = lW;
				alHeight = lH;
			}
			mpGraphics->GetCommandList()->writeTexture(apTexture, alSlice, lLevel, avPixels.data(), (size_t)alWidth*4);
			lTotal += (size_t)alWidth * alHeight * 4;
		}
		mpGraphics->OnTextureChanged(apTexture);
		mpGraphics->OnUpload(lTotal);
	}

	//-----------------------------------------------------------------------

	void cTextureNVRHI::SetDefaultWrap()
	{
		for(int i=0; i<3; ++i)
			mvWrap[i] = mTarget == eTextureTarget_Rect ? eTextureWrap_ClampToEdge : eTextureWrap_Repeat;
		mpSampler = nullptr;
	}

	//-----------------------------------------------------------------------

	void cTextureNVRHI::AdvanceFrame(float afStep, bool abForward)
	{
		mfTimeCount += afStep;

		const float fMax = (float)mvFrames.size();
		if(abForward)
		{
			if(mfTimeCount >= fMax)
			{
				if(mAnimMode == eTextureAnimMode_Loop)
				{
					mfTimeCount = 0;
				}
				else
				{
					mfTimeCount = fMax - 1.0f;
					mfTimeDir = -1.0f;
				}
			}
		}
		else if(mfTimeCount < 0)
		{
			mfTimeCount = 1;
			mfTimeDir = 1.0f;
		}
	}

	//-----------------------------------------------------------------------

}
