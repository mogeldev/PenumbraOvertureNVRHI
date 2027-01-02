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
		mlLastFrame = 0;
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
		for(const cPendingQuery &pending : mvPending)
		{
			if(pending.mlFrame == 0 || pending.mlCommandListId != mpGraphics->GetCommandListId()) continue;
			mpGraphics->Submit();
			break;
		}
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
		// The object was not in the picture for a while, so the last result says nothing about it now.
		const unsigned int lFrame = mpGraphics->GetFrame();
		if(mlLastFrame != lFrame && mlLastFrame + 1 != lFrame) mlLastSampleCount = 0;
		mlLastFrame = lFrame;

		mlQuery = (mlQuery + 1) % klQueryNum;
		// Only if there are several in one frame
		if(mvPending[mlQuery].mlFrame != 0) Read(mlQuery);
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
		mvPending[mlQuery].mlFrame = mpGraphics->GetFrame();
		mvPending[mlQuery].mlCommandListId = mpGraphics->GetCommandListId();
	}

	//-----------------------------------------------------------------------

	bool cOcclusionQueryNVRHI::FetchResults()
	{
		// The renderer asks after every frame, and GetFrame is already the next one then. Always the same
		// age, because halos compare two queries and those have to be from the same picture.
		const unsigned int lFrame = mpGraphics->GetFrame();
		for(uint32_t i=1; i<=klQueryNum; ++i)
		{
			const uint32_t lQuery = (mlQuery + i) % klQueryNum;
			if(mvPending[lQuery].mlFrame != 0 && lFrame - mvPending[lQuery].mlFrame >= 2) Read(lQuery);
		}
		return true;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cOcclusionQueryNVRHI::Read(uint32_t alQuery)
	{
		cPendingQuery &pending = mvPending[alQuery];
		if(pending.mlCommandListId == mpGraphics->GetCommandListId()) mpGraphics->Submit();
		cVulkanContext *pContext = mpGraphics->GetContext();
		uint32_t lSamples = 0;
		VkResult result = pContext->vkGetQueryPoolResults(pContext->GetVkDevice(), mPool, alQuery, 1, sizeof(lSamples), &lSamples,
															sizeof(lSamples), VK_QUERY_RESULT_WAIT_BIT);
		if(result != VK_SUCCESS) Error("Could not read an occlusion query: %s\n", nvrhi::vulkan::resultToString(result));
		mlLastSampleCount = lSamples;
		pending = cPendingQuery();
	}

	//-----------------------------------------------------------------------

}
