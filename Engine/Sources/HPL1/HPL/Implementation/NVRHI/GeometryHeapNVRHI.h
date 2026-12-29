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
#ifndef HPL_GEOMETRY_HEAP_NVRHI_H
#define HPL_GEOMETRY_HEAP_NVRHI_H

#include <nvrhi/nvrhi.h>

#include <deque>
#include <list>
#include <map>
#include <memory>
#include <vector>

namespace hpl {

	class cVulkanContext;

	/** Keeps track of the free blocks in a piece of memory. */
	class cBlockListNVRHI
	{
	public:
		explicit cBlockListNVRHI(uint64_t alSize){ m_mapFree[0] = alSize; }

		/** \return false if no block is big enough */
		bool Alloc(uint64_t alSize, uint64_t alAlignment, uint64_t &alOffset);
		/** \param alSize the same as for Alloc */
		void Free(uint64_t alOffset, uint64_t alSize);

	private:
		// Offset and size
		std::map<uint64_t, uint64_t> m_mapFree;
	};

	/** A part of a GPU buffer that is used for vertices or indices. */
	struct cGeometrySlice
	{
		nvrhi::IBuffer *mpBuffer = nullptr;
		uint64_t mlOffset = 0;
		uint64_t mlSize = 0;
		int mlPage = -1;

		bool IsValid() const { return mpBuffer != nullptr; }
	};

	/**
	 * Memory for vertices and indices. NVRHI makes one Vulkan memory allocation
	 * per buffer and drivers only allow about 4096 of them, which is not enough
	 * for the many small arrays of a level. So they share big buffers.
	 */
	class cGeometryHeapNVRHI
	{
	public:
		cGeometryHeapNVRHI(cVulkanContext *apContext);

		/** Memory on the GPU that stays until it is freed. */
		cGeometrySlice Alloc(uint64_t alSize);
		/** The memory is used again when the GPU is done with the current frame. */
		void Free(cGeometrySlice &aSlice);

		/** Memory that the CPU writes to directly. It is only valid during the current frame. */
		void* AllocTransient(uint64_t alSize, cGeometrySlice &aSlice);

		/** Call before shaders read the memory through its address, needs ray tracing. */
		void PrepareForShaders(nvrhi::ICommandList *apCommandList);

		/** \param alSubmission The last submission of the frame. */
		void EndFrame(uint64_t alSubmission);

	private:
		struct cPage
		{
			nvrhi::BufferHandle mpBuffer;
			cBlockListNVRHI mBlocks;
		};

		struct cChunk
		{
			nvrhi::BufferHandle mpBuffer;
			unsigned char *mpMemory;
			uint64_t mlSize;
			uint64_t mlUsed;
			uint64_t mlSubmission;
		};

		struct cPendingFree
		{
			cGeometrySlice mSlice;
			uint64_t mlSubmission;
		};

		cVulkanContext *mpContext;

		std::vector<cPage> mvPages;
		std::vector<cGeometrySlice> mvFreedThisFrame;
		std::deque<cPendingFree> mvPendingFrees;

		std::list<cChunk> mlstChunksInUse;
		std::list<cChunk> mlstChunksInFlight;
	};

};
#endif // HPL_GEOMETRY_HEAP_NVRHI_H
