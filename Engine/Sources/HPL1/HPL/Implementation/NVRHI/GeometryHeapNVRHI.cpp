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
#include "Implementation/NVRHI/GeometryHeapNVRHI.h"

#include "Implementation/NVRHI/VulkanContext.h"
#include "System/LowLevelSystem.h"

#include <algorithm>

namespace hpl {

	static const uint64_t klAlignment = 16;
	static const uint64_t klPageSize = 16 * 1024 * 1024;
	static const uint64_t klChunkSize = 4 * 1024 * 1024;

	static uint64_t Align(uint64_t alX) { return (alX + klAlignment - 1) & ~(klAlignment - 1); }

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cGeometryHeapNVRHI::cGeometryHeapNVRHI(cVulkanContext *apContext) : mpContext(apContext)
	{
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cGeometrySlice cGeometryHeapNVRHI::Alloc(uint64_t alSize)
	{
		cGeometrySlice slice;
		if(alSize == 0) return slice;
		alSize = Align(alSize);

		for(int lAttempt=0; lAttempt<2; ++lAttempt)
		{
			for(size_t i=0; i<mvPages.size(); ++i)
			{
				cPage &page = mvPages[i];
				for(auto it = page.m_mapFree.begin(); it != page.m_mapFree.end(); ++it)
				{
					if(it->second < alSize) continue;

					slice.mpBuffer = page.mpBuffer;
					slice.mlOffset = it->first;
					slice.mlSize = alSize;
					slice.mlPage = (int)i;

					uint64_t lLeft = it->second - alSize;
					uint64_t lEnd = it->first + alSize;
					page.m_mapFree.erase(it);
					if(lLeft > 0) page.m_mapFree[lEnd] = lLeft;
					return slice;
				}
			}

			cPage page;
			page.mlSize = std::max(klPageSize, alSize);
			nvrhi::BufferDesc desc;
			desc.byteSize = page.mlSize;
			desc.isVertexBuffer = true;
			desc.isIndexBuffer = true;
			desc.debugName = "Geometry";
			desc.initialState = nvrhi::ResourceStates::VertexBuffer | nvrhi::ResourceStates::IndexBuffer;
			desc.keepInitialState = true;
			page.mpBuffer = mpContext->GetDevice()->createBuffer(desc);
			if(!page.mpBuffer)
			{
				Error("Out of memory for geometry, %d MB are in use\n", (int)(mvPages.size()*klPageSize >> 20));
				return slice;
			}
			page.m_mapFree[0] = page.mlSize;
			mvPages.push_back(page);
		}
		return slice;
	}

	//-----------------------------------------------------------------------

	void cGeometryHeapNVRHI::Free(cGeometrySlice &aSlice)
	{
		if(aSlice.IsValid()) mvFreedThisFrame.push_back(aSlice);
		aSlice = cGeometrySlice();
	}

	//-----------------------------------------------------------------------

	void* cGeometryHeapNVRHI::AllocTransient(uint64_t alSize, cGeometrySlice &aSlice)
	{
		alSize = Align(std::max<uint64_t>(alSize, 1));

		if(mlstChunksInUse.empty() || mlstChunksInUse.back().mlUsed + alSize > mlstChunksInUse.back().mlSize)
		{
			auto it = mlstChunksInFlight.begin();
			for(; it != mlstChunksInFlight.end(); ++it)
				if(it->mlSize >= alSize && mpContext->IsSubmissionDone(it->mlSubmission)) break;

			if(it != mlstChunksInFlight.end())
			{
				mlstChunksInUse.splice(mlstChunksInUse.end(), mlstChunksInFlight, it);
				mlstChunksInUse.back().mlUsed = 0;
			}
			else
			{
				cChunk chunk;
				chunk.mlSize = std::max(klChunkSize, alSize);
				chunk.mlUsed = 0;
				chunk.mlSubmission = 0;
				nvrhi::BufferDesc desc;
				desc.byteSize = chunk.mlSize;
				desc.isVertexBuffer = true;
				desc.isIndexBuffer = true;
				desc.cpuAccess = nvrhi::CpuAccessMode::Write;
				desc.debugName = "Transient geometry";
				desc.initialState = nvrhi::ResourceStates::VertexBuffer | nvrhi::ResourceStates::IndexBuffer;
				desc.keepInitialState = true;
				chunk.mpBuffer = mpContext->GetDevice()->createBuffer(desc);
				// Stays mapped as long as it exists.
				chunk.mpMemory = chunk.mpBuffer ? (unsigned char*)mpContext->GetDevice()->mapBuffer(chunk.mpBuffer,
													nvrhi::CpuAccessMode::Write) : NULL;
				if(chunk.mpMemory == NULL) FatalError("Out of memory for dynamic geometry\n");
				mlstChunksInUse.push_back(chunk);
			}
		}

		cChunk &chunk = mlstChunksInUse.back();
		aSlice.mpBuffer = chunk.mpBuffer;
		aSlice.mlOffset = chunk.mlUsed;
		aSlice.mlSize = alSize;
		aSlice.mlPage = -1;
		chunk.mlUsed += alSize;
		return chunk.mpMemory + aSlice.mlOffset;
	}

	//-----------------------------------------------------------------------

	void cGeometryHeapNVRHI::EndFrame(uint64_t alSubmission)
	{
		for(cChunk &chunk : mlstChunksInUse) chunk.mlSubmission = alSubmission;
		mlstChunksInFlight.splice(mlstChunksInFlight.end(), mlstChunksInUse);

		for(const cGeometrySlice &slice : mvFreedThisFrame) mvPendingFrees.push_back({slice, alSubmission});
		mvFreedThisFrame.clear();

		while(!mvPendingFrees.empty() && mpContext->IsSubmissionDone(mvPendingFrees.front().mlSubmission))
		{
			ReleaseBlock(mvPendingFrees.front().mSlice);
			mvPendingFrees.pop_front();
		}
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cGeometryHeapNVRHI::ReleaseBlock(const cGeometrySlice &aSlice)
	{
		std::map<uint64_t, uint64_t> &mapFree = mvPages[aSlice.mlPage].m_mapFree;
		auto it = mapFree.insert(std::make_pair(aSlice.mlOffset, aSlice.mlSize)).first;

		// Merge with the free neighbours
		auto next = std::next(it);
		if(next != mapFree.end() && it->first + it->second == next->first)
		{
			it->second += next->second;
			mapFree.erase(next);
		}
		if(it != mapFree.begin())
		{
			auto prev = std::prev(it);
			if(prev->first + prev->second == it->first)
			{
				prev->second += it->second;
				mapFree.erase(it);
			}
		}
	}

	//-----------------------------------------------------------------------

}
