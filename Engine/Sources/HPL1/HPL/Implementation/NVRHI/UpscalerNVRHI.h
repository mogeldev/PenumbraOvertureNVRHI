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
#ifndef HPL_UPSCALER_NVRHI_H
#define HPL_UPSCALER_NVRHI_H

#include "Graphics/RayTracing.h"
#include "Implementation/NVRHI/VulkanContext.h"
#include "Math/MathTypes.h"

#include <nvrhi/nvrhi.h>

namespace hpl {

	/** What an upscaler has to know about the picture that was just drawn */
	struct cUpscalerFrame
	{
		/** How far the world was moved in pixels */
		cVector2f mvJitter;
		/** The picture has nothing to do with the last one. */
		bool mbReset = false;
		float mfNear = 0;
		float mfFar = 0;
		/** The part of the camera's view from top to bottom, in radians */
		float mfFov = 0;
		// Only for Ray Reconstruction
		const cMatrixf *mpView = nullptr;
		const cMatrixf *mpProjection = nullptr;
	};

	/** Makes a picture with the size of the screen out of smaller ones. */
	class cUpscalerNVRHI
	{
	public:
		explicit cUpscalerNVRHI(cVulkanContext *apContext);
		/** The GPU must be done with all pictures. */
		virtual ~cUpscalerNVRHI() = default;

		/** Loads the files if that did not happen yet. \return false if it is not possible */
		virtual bool Load()=0;
		/** For the info on the screen */
		virtual const std::string& GetName() const=0;
		/** \return The finished picture, NULL if something went wrong */
		virtual nvrhi::ITexture* Draw(nvrhi::ICommandList *apCommandList, const cUpscalerFrame &aFrame)=0;

		const cVector2l& GetInputSize() const { return mvSize; }
		/** Part of the width of the screen */
		float GetScale() const { return (float)mvSize.x / (float)mvScreenSize.x; }
		/** Where the world has to be drawn, smaller than the screen */
		nvrhi::IFramebuffer* GetWorldTarget(){ return mpWorld; }
		/** Depth from 0 to 1, and the way of every pixel to its last place in pixels */
		nvrhi::IFramebuffer* GetMotionTarget(){ return mpMotion; }

		/** Copies a whole picture to another one with the same size, they can have different formats. */
		void Copy(nvrhi::ICommandList *apCommandList, nvrhi::ITexture *apSource, nvrhi::ITexture *apTarget);

	protected:
		/** \param aResultFormat The one of the finished picture */
		bool CreatePictures(nvrhi::Format aResultFormat);

		cVulkanContext *mpContext;
		cVector2l mvScreenSize;
		cVector2l mvSize;
		eDlssMode mMode;

		nvrhi::FramebufferHandle mpWorld;
		nvrhi::FramebufferHandle mpMotion;
		nvrhi::TextureHandle mpResult;
	};

};
#endif // HPL_UPSCALER_NVRHI_H
