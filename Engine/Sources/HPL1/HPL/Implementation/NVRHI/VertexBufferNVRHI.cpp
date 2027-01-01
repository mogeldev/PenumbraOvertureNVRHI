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
#include "Implementation/NVRHI/VertexBufferNVRHI.h"

#include "Implementation/NVRHI/LowLevelGraphicsNVRHI.h"
#include "Math/Math.h"

#include <algorithm>

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cVertexBufferNVRHI::cVertexBufferNVRHI(cLowLevelGraphicsNVRHI* apGraphics,tVertexFlag aFlags,
		eVertexBufferDrawType aDrawType,eVertexBufferUsageType aUsageType,
		int alReserveVtxSize,int alReserveIdxSize) :
	iVertexBufferData(apGraphics, aFlags, aDrawType,aUsageType, alReserveVtxSize, alReserveIdxSize)
	{
		mpGraphics = apGraphics;
	}

	//-----------------------------------------------------------------------

	cVertexBufferNVRHI::~cVertexBufferNVRHI()
	{
		mpGraphics->OnVertexBufferDestroyed(this);
		if(mpGraphics->GetRayTracingNVRHI()) mpGraphics->GetRayTracingNVRHI()->ReleaseMesh(mRayMesh);
		if(IsDynamic()) return;
		for(int i=0; i<klNumOfVertexFlags; ++i) mpGraphics->GetGeometryHeap()->Free(mvArrays[i].mSlice);
		mpGraphics->GetGeometryHeap()->Free(mIndices.mSlice);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cVertexBufferNVRHI::UpdateData(tVertexFlag aTypes, bool abIndices)
	{
		if(abIndices)
		{
			if(mDrawType == eVertexBufferDrawType_Quad)
				cLowLevelGraphicsNVRHI::QuadsToTriangles(mvIndexArray.data(), (int)mvIndexArray.size(), mvDrawIndices);
			else
				mvDrawIndices = mvIndexArray;
		}

		for(int i=0; i<klNumOfVertexFlags; ++i)
		{
			if((mVertexFlags & kvVertexFlags[i]) == 0 || (aTypes & kvVertexFlags[i]) == 0) continue;
			if(IsDynamic())	mvArrays[i].mlFrame = 0;
			else			UploadStatic(mvArrays[i], mvVertexArray[i].data(), mvVertexArray[i].size()*sizeof(float));
		}

		if(abIndices)
		{
			if(IsDynamic())	mIndices.mlFrame = 0;
			else			UploadStatic(mIndices, mvDrawIndices.data(), mvDrawIndices.size()*sizeof(unsigned int));
		}

		if(abIndices || (aTypes & eVertexFlag_Position)) mRayMesh.mbOutdated = true;
		mpGraphics->OnVertexBufferChanged(this);
	}

	//-----------------------------------------------------------------------

	void cVertexBufferNVRHI::Draw(eVertexBufferDrawType aDrawType)
	{
		const eVertexBufferDrawType drawType = aDrawType == eVertexBufferDrawType_LastEnum ? mDrawType : aDrawType;
		int lCount = mlElementNum < 0 ? GetIndexNum() : mlElementNum;

		if((drawType == eVertexBufferDrawType_Quad) != (mDrawType == eVertexBufferDrawType_Quad))
		{
			// The indices on the GPU are for another kind of primitive.
			DrawIndices(mvIndexArray.data(), lCount, drawType);
			return;
		}

		if(drawType == eVertexBufferDrawType_Quad) lCount = lCount / 4 * 6;
		if(lCount <= 0 || lCount > (int)mvDrawIndices.size()) return;

		mpGraphics->DrawBoundArrays(drawType == eVertexBufferDrawType_Lines ? nvrhi::PrimitiveType::LineStrip :
									nvrhi::PrimitiveType::TriangleList,
									GetSlice(mIndices, mvDrawIndices.data(), mvDrawIndices.size()*sizeof(unsigned int)), lCount);
	}

	//-----------------------------------------------------------------------

	void cVertexBufferNVRHI::DrawIndices(unsigned int *apIndices, int alCount, eVertexBufferDrawType aDrawType)
	{
		const eVertexBufferDrawType drawType = aDrawType == eVertexBufferDrawType_LastEnum ? mDrawType : aDrawType;
		mpGraphics->DrawBoundArrays(drawType, apIndices, alCount);
	}

	//-----------------------------------------------------------------------

	void cVertexBufferNVRHI::Bind()
	{
		cVertexArraysNVRHI arrays;

		// Place of the arrays in the shaders, the second color is not used.
		static const int vAttributes[klNumOfVertexFlags] = {
			eVertexAttributeNVRHI_Normal, eVertexAttributeNVRHI_Position, eVertexAttributeNVRHI_Color, -1,
			eVertexAttributeNVRHI_TexCoord0, eVertexAttributeNVRHI_TexCoord0+1, eVertexAttributeNVRHI_TexCoord0+2,
			eVertexAttributeNVRHI_TexCoord0+3, eVertexAttributeNVRHI_TexCoord0+4
		};

		for(int i=0; i<klNumOfVertexFlags; ++i)
		{
			if((mVertexFlags & kvVertexFlags[i]) == 0 || vAttributes[i] < 0) continue;

			const cGeometrySlice &slice = GetSlice(mvArrays[i], mvVertexArray[i].data(), mvVertexArray[i].size()*sizeof(float));
			if(!slice.IsValid()) continue;

			int lElements = kvVertexElements[i];
			if(mbTangents && kvVertexFlags[i] == eVertexFlag_Texture1) lElements = 4;
			arrays.Set(vAttributes[i], slice, lElements);
		}

		mpGraphics->BindVertexArrays(this, arrays);
	}

	//-----------------------------------------------------------------------

	bool cVertexBufferNVRHI::GetRayGeometry(cRayGeometryNVRHI &aGeometry)
	{
		if(!mbCompiled || mDrawType == eVertexBufferDrawType_Lines || mvDrawIndices.size() < 3) return false;

		cGeometrySlice* vSlices[klNumOfVertexFlags] = { &aGeometry.mNormals, &aGeometry.mPositions, &aGeometry.mColors, NULL,
														&aGeometry.mTexCoords, mbTangents ? &aGeometry.mTangents : NULL };
		for(int i=0; i<klNumOfVertexFlags; ++i)
		{
			if((mVertexFlags & kvVertexFlags[i]) == 0 || vSlices[i] == NULL) continue;
			*vSlices[i] = GetSlice(mvArrays[i], mvVertexArray[i].data(), mvVertexArray[i].size()*sizeof(float));
		}
		if(IsDynamic()) aGeometry.mLastPositions = UpdateLastPositions();
		aGeometry.mIndices = GetSlice(mIndices, mvDrawIndices.data(), mvDrawIndices.size()*sizeof(unsigned int));
		aGeometry.mlVertexNum = GetVertexNum();
		aGeometry.mlMaxIndexNum = (int)(mvDrawIndices.size() / 3 * 3);
		// Particle systems only use the first part.
		const int lUsed = mDrawType == eVertexBufferDrawType_Quad ? mlElementNum / 4 * 6 : mlElementNum;
		aGeometry.mlIndexNum = mlElementNum < 0 ? aGeometry.mlMaxIndexNum : std::min(lUsed / 3 * 3, aGeometry.mlMaxIndexNum);
		return aGeometry.mlIndexNum > 0 && aGeometry.mPositions.IsValid() && aGeometry.mTexCoords.IsValid() && aGeometry.mIndices.IsValid();
	}

	//-----------------------------------------------------------------------

	void cVertexBufferNVRHI::SetLightRow(int alRow)
	{
		mlLightRow = alRow;
		mlLightFrame = mpGraphics->GetFrame();
	}

	int cVertexBufferNVRHI::GetLightRow() const
	{
		return mlLightFrame == mpGraphics->GetFrame() ? mlLightRow : -1;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cVertexBufferNVRHI::CreateGpuData()
	{
		UpdateData(mVertexFlags, true);
	}

	//-----------------------------------------------------------------------

	iVertexBufferData* cVertexBufferNVRHI::CreateEmptyCopy(eVertexBufferUsageType aUsageType,
															int alReserveVtxSize, int alReserveIdxSize)
	{
		return hplNew( cVertexBufferNVRHI, (mpGraphics, mVertexFlags,mDrawType,aUsageType,
											alReserveVtxSize,alReserveIdxSize) );
	}

	//-----------------------------------------------------------------------

	void cVertexBufferNVRHI::UploadStatic(cGpuArray &aArray, const void *apData, size_t alSize)
	{
		if(aArray.mSlice.mlSize < alSize)
		{
			mpGraphics->GetGeometryHeap()->Free(aArray.mSlice);
			aArray.mSlice = mpGraphics->GetGeometryHeap()->Alloc(alSize);
		}
		if(alSize == 0 || !aArray.mSlice.IsValid()) return;

		// Two uploads in a row would not wait for each other, and the place may be the same.
		mpGraphics->GetCommandList()->setBufferState(aArray.mSlice.mpBuffer, nvrhi::ResourceStates::VertexBuffer | nvrhi::ResourceStates::IndexBuffer);
		mpGraphics->GetCommandList()->commitBarriers();
		mpGraphics->GetCommandList()->writeBuffer(aArray.mSlice.mpBuffer, apData, alSize, aArray.mSlice.mlOffset);
		mpGraphics->OnUpload(alSize);
	}

	//-----------------------------------------------------------------------

	const cGeometrySlice& cVertexBufferNVRHI::UpdateLastPositions()
	{
		const unsigned int lFrame = mpGraphics->GetFrame();
		if(mLastPositions.mlFrame == lFrame) return mLastPositions.mSlice;

		// Without the copy for the shadow volumes
		const float *pPositions = GetArray(eVertexFlag_Position);
		const size_t lFloats = (size_t)GetVertexNum() * kvVertexElements[cMath::Log2ToInt(eVertexFlag_Position)];
		const size_t lSize = lFloats * sizeof(float);

		mLastPositions.mSlice = cGeometrySlice();
		const bool bHasLast = mLastPositions.mlFrame + 1 == lFrame && mvLastPositions.size() == lFloats;
		if(!bHasLast || memcmp(mvLastPositions.data(), pPositions, lSize) != 0)
		{
			if(bHasLast && lSize > 0)
				memcpy(mpGraphics->GetGeometryHeap()->AllocTransient(lSize, mLastPositions.mSlice), mvLastPositions.data(), lSize);
			mvLastPositions.assign(pPositions, pPositions + lFloats);
		}
		mLastPositions.mlFrame = lFrame;
		return mLastPositions.mSlice;
	}

	//-----------------------------------------------------------------------

	const cGeometrySlice& cVertexBufferNVRHI::GetSlice(cGpuArray &aArray, const void *apData, size_t alSize)
	{
		if(IsDynamic() && aArray.mlFrame != mpGraphics->GetFrame())
		{
			aArray.mSlice = cGeometrySlice();
			if(alSize > 0) memcpy(mpGraphics->GetGeometryHeap()->AllocTransient(alSize, aArray.mSlice), apData, alSize);
			aArray.mlFrame = mpGraphics->GetFrame();
		}
		return aArray.mSlice;
	}

	//-----------------------------------------------------------------------

}
