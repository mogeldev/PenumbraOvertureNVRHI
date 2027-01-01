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
#ifndef HPL_TEXTURE_NVRHI_H
#define HPL_TEXTURE_NVRHI_H

#include "Graphics/Texture.h"

#include <nvrhi/nvrhi.h>

#include <vector>

struct SDL_Surface;

namespace hpl {

	class cLowLevelGraphicsNVRHI;

	class cTextureNVRHI : public iTexture
	{
	public:
		cTextureNVRHI(const tString &asName, iPixelFormat *apPxlFmt, cLowLevelGraphicsNVRHI *apGraphics,
						eTextureType aType, bool abUseMipMaps, eTextureTarget aTarget);
		~cTextureNVRHI();

		bool CreateFromBitmap(iBitmap2D* pBmp);
		bool CreateAnimFromBitmapVec(tBitmap2DVec *avBitmaps);
		bool CreateCubeFromBitmapVec(tBitmap2DVec *avBitmaps);
		bool Create(unsigned int alWidth, unsigned int alHeight, cColor aCol);
		bool CreateFromArray(unsigned char *apPixelData, int alChannels, const cVector3l &avSize);

		void SetPixels2D(int alLevel, const cVector2l& avOffset, const cVector2l& avSize,
						eColorDataFormat aDataFormat, void *apPixelData);

		float GetGamma(){ return 0; }
		void SetGamma(float afGamma){}
		int GetHandle(){ return 0; }
		int GetCurrentLowlevelHandle(){ return 0; }

		void SetFilter(eTextureFilter aFilter);
		void SetAnisotropyDegree(float afX);
		void SetWrapS(eTextureWrap aMode);
		void SetWrapT(eTextureWrap aMode);
		void SetWrapR(eTextureWrap aMode);

		void Update(float afTimeStep);
		bool HasAnimation(){ return mvFrames.size() > 1; }
		void NextFrame();
		void PrevFrame();
		float GetT();
		float GetTimeCount(){ return mfTimeCount; }
		void SetTimeCount(float afX){ mfTimeCount = afX; }

		/// NVRHI Specific ///////////

		/** The picture to show now, NULL if there is no data yet. */
		nvrhi::ITexture* GetCurrentTexture();
		/** For copies of the screen. Makes a new, empty picture if the format is another one. \return NULL if that fails */
		nvrhi::ITexture* UseFormat(nvrhi::Format aFormat);
		nvrhi::ISampler* GetSampler();

	private:
		/** Order of the channels in the source data */
		enum ePixelLayout
		{
			ePixelLayout_RGBA, ePixelLayout_BGRA, ePixelLayout_RGB, ePixelLayout_BGR,
			ePixelLayout_LuminanceAlpha, ePixelLayout_Luminance, ePixelLayout_Black
		};

		typedef std::vector<unsigned char> tPixels;

		static tPixels ConvertPixels(const unsigned char *apSrc, ePixelLayout aLayout, size_t alPitch,
									int alWidth, int alHeight);
		static ePixelLayout GetSurfaceLayout(SDL_Surface *apSurface, int &alChannels);
		static int GetLayoutSize(ePixelLayout aLayout);

		bool CreateFrameFromBitmap(iBitmap2D *apBmp, size_t alFrame);
		nvrhi::TextureHandle CreateTexture(int alWidth, int alHeight, int alDepth, int alMipLevels);
		/** \param avPixels RGBA data, is used as scratch memory for the mip maps. */
		void Upload(nvrhi::ITexture *apTexture, int alSlice, tPixels &avPixels, int alWidth, int alHeight, int alMipLevels);

		void SetDefaultWrap();
		void AdvanceFrame(float afStep, bool abForward);

		cLowLevelGraphicsNVRHI *mpGraphics;

		std::vector<nvrhi::TextureHandle> mvFrames;
		nvrhi::SamplerHandle mpSampler;
		eTextureWrap mvWrap[3];

		float mfTimeCount;
		float mfTimeDir;
	};

};
#endif // HPL_TEXTURE_NVRHI_H
