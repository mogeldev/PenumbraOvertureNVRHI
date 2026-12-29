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
	// BLOCK LIST
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cBlockListNVRHI::Alloc(uint64_t alSize, uint64_t alAlignment, uint64_t &alOffset)
	{
		for(auto it = m_mapFree.begin(); it != m_mapFree.end(); ++it)
		{
			const uint64_t lBlock = it->first, lBlockEnd = it->first + it->second;
			const uint64_t lStart = (lBlock + alAlignment - 1) / alAlignment * alAlignment;
			const uint64_t lEnd = lStart + alSize;
			if(lEnd > lBlockEnd) continue;

			m_mapFree.erase(it);
			if(lStart > lBlock) m_mapFree[lBlock] = lStart - lBlock;
			if(lEnd < lBlockEnd) m_mapFree[lEnd] = lBlockEnd - lEnd;
			alOffset = lStart;
			return true;
		}
		return false;
	}

	//-----------------------------------------------------------------------

	void cBlockListNVRHI::Free(uint64_t alOffset, uint64_t alSize)
	{
		auto it = m_mapFree.insert(std::make_pair(alOffset, alSize)).first;

		// Merge with the free neighbours
		auto next = std::next(it);
		if(next != m_mapFree.end() && it->first + it->second == next->first)
		{
			it->second += next->second;
			m_mapFree.erase(next);
		}
		if(it != m_mapFree.begin())
		{
			auto prev = std::prev(it);
			if(prev->first + prev->second == it->first)
			{
				prev->second += it->second;
				m_mapFree.erase(it);
			}
		}
	}

	//-----------------------------------------------------------------------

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
				if(!mvPages[i].mBlocks.Alloc(alSize, klAlignment, slice.mlOffset)) continue;
				slice.mpBuffer = mvPages[i].mpBuffer;
				slice.mlSize = alSize;
				slice.mlPage = (int)i;
				return slice;
			}

			nvrhi::BufferDesc desc;
			desc.byteSize = std::max(klPageSize, alSize);
			desc.isVertexBuffer = true;
			desc.isIndexBuffer = true;
			desc.isAccelStructBuildInput = mpContext->HasRayTracing();
			desc.debugName = "Geometry";
			desc.initialState = nvrhi::ResourceStates::VertexBuffer | nvrhi::ResourceStates::IndexBuffer;
			desc.keepInitialState = true;
			cPage page = { mpContext->GetDevice()->createBuffer(desc), cBlockListNVRHI(desc.byteSize) };
			if(!page.mpBuffer)
			{
				Error("Out of memory for geometry, %d MB are in use\n", (int)(mvPages.size()*klPageSize >> 20));
				return slice;
			}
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
				desc.isAccelStructBuildInput = mpContext->HasRayTracing();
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

	void cGeometryHeapNVRHI::PrepareForShaders(nvrhi::ICommandList *apCommandList)
	{
		// The transient buffers belong to the CPU and never change their state.
		for(cPage &page : mvPages) apCommandList->setBufferState(page.mpBuffer, nvrhi::ResourceStates::ShaderResource);
		apCommandList->commitBarriers();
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
			const cGeometrySlice &slice = mvPendingFrees.front().mSlice;
			mvPages[slice.mlPage].mBlocks.Free(slice.mlOffset, slice.mlSize);
			mvPendingFrees.pop_front();
		}
	}

	//-----------------------------------------------------------------------

	//-----------------------------------------------------------------------

}
