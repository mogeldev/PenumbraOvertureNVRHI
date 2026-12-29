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
#ifndef HPL_OCCLUSION_QUERY_NVRHI_H
#define HPL_OCCLUSION_QUERY_NVRHI_H

#include "Graphics/OcclusionQuery.h"
#include "Implementation/NVRHI/VulkanContext.h"

namespace hpl {

	class cLowLevelGraphicsNVRHI;

	/** NVRHI has no occlusion queries, so this uses Vulkan directly. */
	class cOcclusionQueryNVRHI : public iOcclusionQuery
	{
	public:
		cOcclusionQueryNVRHI(cLowLevelGraphicsNVRHI *apGraphics);
		~cOcclusionQueryNVRHI();

		void Begin();
		void End();
		bool FetchResults();
		unsigned int GetSampleCount(){ return mlLastSampleCount; }

	private:
		cLowLevelGraphicsNVRHI *mpGraphics;
		// They take turns, so that the next one is always finished when it is reset.
		static const uint32_t klQueryNum = 4;
		VkQueryPool mPool;
		uint32_t mlQuery;
		// The command list with the query, 0 if there is no result to wait for
		uint64_t mlCommandListId;
		unsigned int mlLastSampleCount;
	};

};
#endif // HPL_OCCLUSION_QUERY_NVRHI_H
