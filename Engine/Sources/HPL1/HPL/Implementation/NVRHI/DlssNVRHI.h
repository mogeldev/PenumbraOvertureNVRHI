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

#include "Implementation/NVRHI/UpscalerNVRHI.h"

namespace hpl {

	class iNgxParameters;

	/**
	 * DLSS makes a picture with the size of the screen out of smaller ones.
	 *
	 * The NVIDIA driver has everything that is needed besides the model, which is in
	 * nvngx_dlss.dll next to the game. The interface of the driver is declared in the
	 * cpp file, so nothing of the SDK is needed to build the game.
	 */
	class cDlssNVRHI : public cUpscalerNVRHI
	{
	public:
		explicit cDlssNVRHI(cVulkanContext *apContext);
		~cDlssNVRHI();

		bool Load() override;
		const std::string& GetName() const override { return msName; }

		/**
		 * Has to be called before the world is drawn, without anything to do if nothing changed.
		 * \param alModel see iRayTracing::SetDlssModel
		 * \return false if DLSS is not possible
		 */
		bool Prepare(nvrhi::ICommandList *apCommandList, const cVector2l &avScreenSize, eDlssMode aMode, int alModel, bool abReconstruction);
		bool IsReconstructing() const { return mbReconstruction; }
		/** HDR lighting, depth, motion and material guides, in RayReconstruction.frag order. */
		nvrhi::IFramebuffer* GetReconstructionTarget(){ return mpReconstruction; }

		nvrhi::ITexture* Draw(nvrhi::ICommandList *apCommandList, const cUpscalerFrame &aFrame) override;

	private:
		bool CreateFeature(nvrhi::ICommandList *apCommandList);
		bool CreateReconstructionPictures();
		void DestroyFeature();

		/** Loading was tried, and it worked if there are parameters. */
		bool mbLoaded;
		bool mbInitialized;
		bool mbFailed;
		bool mbReconstruction = false;
		bool mbReconstructionFailed = false;
		bool mbReset = true;
		iNgxParameters *mpParameters;
		void *mpFeature;
		int mlModel;
		std::string msName = "DLSS";

		nvrhi::FramebufferHandle mpReconstruction;
	};

};
#endif // HPL_DLSS_NVRHI_H
