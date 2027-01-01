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
#ifndef HPL_VERTEXBUFFER_NVRHI_H
#define HPL_VERTEXBUFFER_NVRHI_H

#include "Implementation/NVRHI/GeometryHeapNVRHI.h"
#include "Implementation/NVRHI/RayTracingNVRHI.h"
#include "Implementation/VertexBufferData.h"

namespace hpl {

	class cLowLevelGraphicsNVRHI;

	class cVertexBufferNVRHI : public iVertexBufferData
	{
	public:
		cVertexBufferNVRHI(cLowLevelGraphicsNVRHI* apGraphics,tVertexFlag aFlags,
			eVertexBufferDrawType aDrawType,eVertexBufferUsageType aUsageType,
			int alReserveVtxSize,int alReserveIdxSize);
		~cVertexBufferNVRHI();

		void UpdateData(tVertexFlag aTypes, bool abIndices);

		void Draw(eVertexBufferDrawType aDrawType = eVertexBufferDrawType_LastEnum);
		void DrawIndices(unsigned int *apIndices, int alCount,
						eVertexBufferDrawType aDrawType = eVertexBufferDrawType_LastEnum);

		void Bind();
		void UnBind(){}

		///// NVRHI Specific ////////////////////////////

		/** \return false if rays can not hit this, because there are no triangles */
		bool GetRayGeometry(cRayGeometryNVRHI &aGeometry);
		cRayMeshNVRHI& GetRayMesh(){ return mRayMesh; }
		/** The light for the vertices starts there in cLowLevelGraphicsNVRHI::GetParticleLight, only in this frame. */
		void SetLightRow(int alRow);
		/** \return -1 if there is no light for the vertices */
		int GetLightRow() const;

	protected:
		void CreateGpuData();
		iVertexBufferData* CreateEmptyCopy(eVertexBufferUsageType aUsageType,
											int alReserveVtxSize, int alReserveIdxSize);

	private:
		/**
		 * One array on the GPU. Static data stays there. Data that changes often is
		 * written again for every frame in which it is used.
		 */
		struct cGpuArray
		{
			cGeometrySlice mSlice;
			unsigned int mlFrame = 0;
		};

		bool IsDynamic(){ return mUsageType != eVertexBufferUsageType_Static; }
		void UploadStatic(cGpuArray &aArray, const void *apData, size_t alSize);
		const cGeometrySlice& GetSlice(cGpuArray &aArray, const void *apData, size_t alSize);

		cLowLevelGraphicsNVRHI *mpGraphics;

		cGpuArray mvArrays[klNumOfVertexFlags];
		cGpuArray mIndices;
		// The indices as they are drawn, quads are split in triangles.
		tUIntVec mvDrawIndices;

		/** Keeps the positions for the next frame and uploads the ones of the last frame if they were different. */
		const cGeometrySlice& UpdateLastPositions();

		cRayMeshNVRHI mRayMesh;
		int mlLightRow = 0;
		unsigned int mlLightFrame = 0;
		tFloatVec mvLastPositions;
		cGpuArray mLastPositions;
	};

};
#endif // HPL_VERTEXBUFFER_NVRHI_H
