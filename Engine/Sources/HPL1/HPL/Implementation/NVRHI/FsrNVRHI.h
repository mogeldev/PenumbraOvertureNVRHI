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
#ifndef HPL_FSR_NVRHI_H
#define HPL_FSR_NVRHI_H

#include "Implementation/NVRHI/UpscalerNVRHI.h"

namespace hpl {

	/**
	 * FSR of AMD. Its files choose the version: FSR 4 for the cards that can run it, FSR 3.1
	 * for all others. They are next to the game, amd_fidelityfx_loader_vk.dll and
	 * amd_fidelityfx_upscaler_vk.dll. Their interface is declared in the cpp file, so nothing
	 * of the SDK is needed to build the game.
	 */
	class cFsrNVRHI : public cUpscalerNVRHI
	{
	public:
		explicit cFsrNVRHI(cVulkanContext *apContext);
		~cFsrNVRHI();

		/** The files are there. */
		static bool IsInstalled();

		bool Load() override;
		/** With the version */
		const std::string& GetName() const override { return msName; }

		/**
		 * Has to be called before the world is drawn, without anything to do if nothing changed.
		 * \return false if FSR is not possible
		 */
		bool Prepare(const cVector2l &avScreenSize, eDlssMode aMode);
		nvrhi::ITexture* Draw(nvrhi::ICommandList *apCommandList, const cUpscalerFrame &aFrame) override;

	private:
		bool CreateContext();
		void DestroyContext();

		/** Loading was tried. */
		bool mbLoaded = false;
		bool mbFailed = false;
		bool mbReset = true;
		void *mpFsr = nullptr;
		/** Of the last picture, in nanoseconds */
		uint64_t mlLastTime = 0;
		std::string msName = "FSR";

		/** The world in a format that FSR knows, only if the one of the screen is not */
		nvrhi::TextureHandle mpColor;
	};

};
#endif // HPL_FSR_NVRHI_H
