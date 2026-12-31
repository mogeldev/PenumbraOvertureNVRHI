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
#ifndef HPL_DLSS_NVRHI_H
#define HPL_DLSS_NVRHI_H

#include "Graphics/RayTracing.h"
#include "Implementation/NVRHI/VulkanContext.h"
#include "Math/MathTypes.h"

#include <nvrhi/nvrhi.h>

namespace hpl {

	class iNgxParameters;

	/**
	 * DLSS makes a picture with the size of the screen out of smaller ones.
	 *
	 * The NVIDIA driver has everything that is needed besides the model, which is in
	 * nvngx_dlss.dll next to the game. The interface of the driver is declared in the
	 * cpp file, so nothing of the SDK is needed to build the game.
	 */
	class cDlssNVRHI
	{
	public:
		explicit cDlssNVRHI(cVulkanContext *apContext);
		/** The GPU must be done with all pictures. */
		~cDlssNVRHI();

		/** Loads DLSS if that did not happen yet. \return false if it is not possible */
		bool Load();

		/**
		 * Has to be called before the world is drawn, without anything to do if nothing changed.
		 * \param alModel see iRayTracing::SetDlssModel
		 * eturn false if DLSS is not possible
		 */
		bool Prepare(nvrhi::ICommandList *apCommandList, const cVector2l &avScreenSize, eDlssMode aMode, int alModel, bool abReconstruction);
		bool IsReconstructing() const { return mbReconstruction; }
		const cVector2l& GetInputSize() const { return mvSize; }

		/** Where the world has to be drawn, smaller than the screen */
		nvrhi::IFramebuffer* GetWorldTarget(){ return mpWorld; }
		/** Depth from 0 to 1, and the way of every pixel to its last place in pixels */
		nvrhi::IFramebuffer* GetMotionTarget(){ return mpMotion; }
		/** HDR lighting, depth, motion and material guides, in RayReconstruction.frag order. */
		nvrhi::IFramebuffer* GetReconstructionTarget(){ return mpReconstruction; }
		/** Part of the width of the screen */
		float GetScale() const { return (float)mvSize.x / (float)mvScreenSize.x; }

		/**
		 * \param avJitter How far the world was moved in pixels
		 * \param abReset The picture has nothing to do with the last one.
		 * eturn The finished picture, NULL if something went wrong
		 */
		nvrhi::ITexture* Draw(nvrhi::ICommandList *apCommandList, const cVector2f &avJitter, bool abReset,
							const cMatrixf *apView = nullptr, const cMatrixf *apProjection = nullptr);

	private:
		bool CreateFeature(nvrhi::ICommandList *apCommandList);
		bool CreatePictures(nvrhi::Format aDepthFormat);
		void DestroyFeature();

		cVulkanContext *mpContext;
		/** Loading was tried, and it worked if there are parameters. */
		bool mbLoaded;
		bool mbInitialized;
		bool mbFailed;
		bool mbReconstruction = false;
		bool mbReconstructionFailed = false;
		bool mbReset = true;
		iNgxParameters *mpParameters;
		void *mpFeature;

		cVector2l mvScreenSize;
		cVector2l mvSize;
		eDlssMode mMode;
		int mlModel;

		nvrhi::FramebufferHandle mpWorld;
		nvrhi::FramebufferHandle mpMotion;
		nvrhi::FramebufferHandle mpReconstruction;
		nvrhi::TextureHandle mpResult;
	};

};
#endif // HPL_DLSS_NVRHI_H
