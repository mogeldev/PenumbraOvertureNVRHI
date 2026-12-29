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
#include "Implementation/NVRHI/OcclusionQueryNVRHI.h"

#include "Implementation/NVRHI/LowLevelGraphicsNVRHI.h"
#include "System/LowLevelSystem.h"

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cOcclusionQueryNVRHI::cOcclusionQueryNVRHI(cLowLevelGraphicsNVRHI *apGraphics)
	{
		mpGraphics = apGraphics;
		mPool = VK_NULL_HANDLE;
		mlQuery = 0;
		mlCommandListId = 0;
		mlLastSampleCount = 0;

		VkQueryPoolCreateInfo info = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
		info.queryType = VK_QUERY_TYPE_OCCLUSION;
		info.queryCount = klQueryNum;
		cVulkanContext *pContext = mpGraphics->GetContext();
		if(pContext->vkCreateQueryPool(pContext->GetVkDevice(), &info, NULL, &mPool) != VK_SUCCESS)
		{
			Error("Could not create an occlusion query\n");
			mPool = VK_NULL_HANDLE;
		}
	}

	//-----------------------------------------------------------------------

	cOcclusionQueryNVRHI::~cOcclusionQueryNVRHI()
	{
		if(mPool == VK_NULL_HANDLE) return;

		// It may still be used by recorded or running commands. This is rare, so
		// just wait for them.
		cVulkanContext *pContext = mpGraphics->GetContext();
		if(mlCommandListId == mpGraphics->GetCommandListId()) mpGraphics->Submit();
		pContext->WaitIdle();
		pContext->vkDestroyQueryPool(pContext->GetVkDevice(), mPool, NULL);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cOcclusionQueryNVRHI::Begin()
	{
		if(mPool == VK_NULL_HANDLE) return;

		FetchResults();
		mlQuery = (mlQuery + 1) % klQueryNum;
		// Not with a command: until the GPU gets there, the query still counts as done from
		// the frame before. Reading it at that moment gave 0 now and then, and halos blinked.
		cVulkanContext *pContext = mpGraphics->GetContext();
		pContext->vkResetQueryPool(pContext->GetVkDevice(), mPool, mlQuery, 1);
		mpGraphics->BeginQuery(mPool, mlQuery);
	}

	void cOcclusionQueryNVRHI::End()
	{
		if(mPool == VK_NULL_HANDLE) return;
		mpGraphics->EndQuery(mPool, mlQuery);
		mlCommandListId = mpGraphics->GetCommandListId();
	}

	//-----------------------------------------------------------------------

	bool cOcclusionQueryNVRHI::FetchResults()
	{
		if(mlCommandListId == 0) return true;

		// The renderer asks again and again until there is a result, so wait for it here.
		if(mlCommandListId == mpGraphics->GetCommandListId()) mpGraphics->Submit();
		cVulkanContext *pContext = mpGraphics->GetContext();
		uint32_t lSamples = 0;
		VkResult result = pContext->vkGetQueryPoolResults(pContext->GetVkDevice(), mPool, mlQuery, 1, sizeof(lSamples), &lSamples,
															sizeof(lSamples), VK_QUERY_RESULT_WAIT_BIT);
		if(result != VK_SUCCESS) Error("Could not read an occlusion query: %s\n", nvrhi::vulkan::resultToString(result));
		mlLastSampleCount = lSamples;
		mlCommandListId = 0;
		return true;
	}

	//-----------------------------------------------------------------------

}
