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
#include "Implementation/NVRHI/GpuProgramNVRHI.h"

#include "Implementation/NVRHI/LowLevelGraphicsNVRHI.h"
#include "System/LowLevelSystem.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <set>

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// SHADER STAGE
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cShaderStageNVRHI::Create(nvrhi::IDevice *apDevice, const std::string &asName, eGpuProgramType aType)
	{
		const cEmbeddedShader *pEmbedded = FindEmbeddedShader(asName);
		if(pEmbedded == NULL)
		{
			Error("The shader '%s' is not part of the Vulkan backend\n", asName.c_str());
			return false;
		}

		nvrhi::ShaderDesc desc;
		desc.shaderType = aType == eGpuProgramType_Vertex ? nvrhi::ShaderType::Vertex : nvrhi::ShaderType::Pixel;
		desc.debugName = asName;
		desc.entryName = "main";
		mpShader = apDevice->createShader(desc, pEmbedded->mpCode, pEmbedded->mlSize);
		if(!mpShader) return false;

		if(aType == eGpuProgramType_Fragment)
		{
			nvrhi::ShaderSpecialization constant = nvrhi::ShaderSpecialization::UInt32(0, 1);
			mpAlphaTestShader = apDevice->createShaderSpecialization(mpShader, &constant, 1);
		}

		Reflect(pEmbedded->mpCode, pEmbedded->mlSize / 4);
		if(mlUniformSize > klMaxUniformSize)
		{
			Error("The shader '%s' has too many uniforms (%d bytes)\n", asName.c_str(), (int)mlUniformSize);
			return false;
		}
		return true;
	}

	//-----------------------------------------------------------------------

	int cShaderStageNVRHI::GetUniformOffset(const std::string &asName, int alFloatNum) const
	{
		auto it = m_mapUniforms.find(asName);
		if(it == m_mapUniforms.end() || it->second.mlFloatNum != alFloatNum) return -1;
		return it->second.mlOffset;
	}

	//-----------------------------------------------------------------------

	void cShaderStageNVRHI::Reflect(const uint32_t *apCode, size_t alWords)
	{
		// The names are debug information that glslang always writes.
		const uint32_t klOpName = 5, klOpMemberName = 6, klOpMemberDecorate = 72;
		const uint32_t klOpTypeFloat = 22, klOpTypeVector = 23, klOpTypeMatrix = 24, klOpTypeStruct = 30;
		const uint32_t klDecorationOffset = 35;

		std::map<uint32_t, std::string> mapNames;
		std::map<std::pair<uint32_t,uint32_t>, std::string> mapMemberNames;
		std::map<std::pair<uint32_t,uint32_t>, uint32_t> mapOffsets;
		std::map<std::pair<uint32_t,uint32_t>, uint32_t> mapMemberTypes;
		std::map<uint32_t, int> mapFloatNums;

		for(size_t i=5; i<alWords; )
		{
			const uint32_t lOp = apCode[i] & 0xFFFF;
			const uint32_t lCount = apCode[i] >> 16;
			if(lCount == 0) break;
			if(lOp == klOpName)
				mapNames[apCode[i+1]] = (const char*)&apCode[i+2];
			else if(lOp == klOpMemberName)
				mapMemberNames[std::make_pair(apCode[i+1], apCode[i+2])] = (const char*)&apCode[i+3];
			else if(lOp == klOpMemberDecorate && apCode[i+3] == klDecorationOffset)
				mapOffsets[std::make_pair(apCode[i+1], apCode[i+2])] = apCode[i+4];
			else if(lOp == klOpTypeFloat)
				mapFloatNums[apCode[i+1]] = 1;
			else if(lOp == klOpTypeVector || lOp == klOpTypeMatrix)
				mapFloatNums[apCode[i+1]] = mapFloatNums[apCode[i+2]] * (int)apCode[i+3];
			else if(lOp == klOpTypeStruct)
				for(uint32_t j=2; j<lCount; ++j) mapMemberTypes[std::make_pair(apCode[i+1], j-2)] = apCode[i+j];
			i += lCount;
		}

		for(const auto &offset : mapOffsets)
		{
			if(mapNames[offset.first.first] != "hplUniforms") continue;
			cUniform uniform;
			uniform.mlOffset = (int)offset.second;
			uniform.mlFloatNum = mapFloatNums[mapMemberTypes[offset.first]];
			m_mapUniforms[mapMemberNames[offset.first]] = uniform;
			mlUniformSize = std::max(mlUniformSize, uniform.mlOffset + sizeof(float)*uniform.mlFloatNum);
		}

		// The translator puts the texture target in the name of the texture and
		// the texture unit is the number at the end.
		const struct { const char *mpPrefix; eTextureTarget mTarget; } vKinds[] = {
			{"hplTex1D_", eTextureTarget_1D}, {"hplTex2D_", eTextureTarget_2D},
			{"hplTexRect_", eTextureTarget_Rect}, {"hplTexCube_", eTextureTarget_CubeMap}
		};
		std::set<std::string> setDone;
		for(const auto &name : mapNames)
		{
			for(const auto &kind : vKinds)
			{
				if(name.second.compare(0, strlen(kind.mpPrefix), kind.mpPrefix) != 0) continue;
				if(!setDone.insert(name.second).second) continue;

				size_t lDigit = name.second.find_last_not_of("0123456789") + 1;
				cSampler sampler;
				sampler.mlUnit = atoi(name.second.c_str() + lDigit);
				sampler.mTarget = kind.mTarget;
				if(sampler.mlUnit < MAX_TEXTUREUNITS) mvSamplers.push_back(sampler);
			}
		}
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cGpuProgramNVRHI::cGpuProgramNVRHI(tString asName, eGpuProgramType aType, cLowLevelGraphicsNVRHI *apGraphics)
		: iGpuProgram(asName, aType), mbUniformsDirty(true), mpGraphics(apGraphics)
	{
		mpGraphics->OnProgramCreated(this);
	}

	//-----------------------------------------------------------------------

	cGpuProgramNVRHI::~cGpuProgramNVRHI()
	{
		mpGraphics->OnProgramDestroyed(this);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cGpuProgramNVRHI::CreateFromFile(const tString& asFile, const tString& asEntry)
	{
		size_t lSlash = asFile.find_last_of("/\\");
		std::string sName = lSlash == tString::npos ? asFile : asFile.substr(lSlash + 1);

		if(!mStage.Create(mpGraphics->GetDevice(), sName, mProgramType)) return false;

		mvUniformData.assign(klMaxUniformSize, 0);
		mbUniformsDirty = true;
		return true;
	}

	//-----------------------------------------------------------------------

	void cGpuProgramNVRHI::Bind()
	{
		mpGraphics->BindProgram(this);
	}

	void cGpuProgramNVRHI::UnBind()
	{
		mpGraphics->UnBindProgram(this);
	}

	//-----------------------------------------------------------------------

	bool cGpuProgramNVRHI::SetFloat(const tString& asName, float afX)
	{
		cValue value;
		value.mlFloatNum = 1;
		value.mvData[0] = afX;
		return Store(asName, value);
	}

	bool cGpuProgramNVRHI::SetVec2f(const tString& asName, float afX, float afY)
	{
		cValue value;
		value.mlFloatNum = 2;
		value.mvData[0] = afX; value.mvData[1] = afY;
		return Store(asName, value);
	}

	bool cGpuProgramNVRHI::SetVec3f(const tString& asName, float afX, float afY, float afZ)
	{
		cValue value;
		value.mlFloatNum = 3;
		value.mvData[0] = afX; value.mvData[1] = afY; value.mvData[2] = afZ;
		return Store(asName, value);
	}

	bool cGpuProgramNVRHI::SetVec4f(const tString& asName, float afX, float afY, float afZ, float afW)
	{
		cValue value;
		value.mlFloatNum = 4;
		value.mvData[0] = afX; value.mvData[1] = afY; value.mvData[2] = afZ; value.mvData[3] = afW;
		return Store(asName, value);
	}

	//-----------------------------------------------------------------------

	bool cGpuProgramNVRHI::SetMatrixf(const tString& asName, const cMatrixf& mMtx)
	{
		// Rows in the engine, columns in the shader.
		cValue value;
		value.mlFloatNum = 16;
		for(int row=0; row<4; ++row)
			for(int col=0; col<4; ++col)
				value.mvData[col*4 + row] = mMtx.m[row][col];
		return Store(asName, value);
	}

	bool cGpuProgramNVRHI::SetMatrixf(const tString& asName, eGpuProgramMatrix mType, eGpuProgramMatrixOp mOp)
	{
		cValue value;
		value.mlFloatNum = 16;
		value.mbStateMatrix = true;
		value.mMatrixType = mType;
		value.mMatrixOp = mOp;
		return Store(asName, value);
	}

	//-----------------------------------------------------------------------

	bool cGpuProgramNVRHI::SetTexture(const tString& asName, iTexture* apTexture, bool abAutoDisable)
	{
		size_t lDigit = asName.find_last_not_of("0123456789");
		lDigit = lDigit == tString::npos ? 0 : lDigit + 1;

		cValue value;
		value.mpTexture = apTexture;
		value.mlTextureUnit = lDigit < asName.size() ? atoi(asName.c_str() + lDigit) : 0;
		if(value.mlTextureUnit >= MAX_TEXTUREUNITS) return false;
		return Store(asName, value);
	}

	bool cGpuProgramNVRHI::SetTextureToUnit(int alUnit, iTexture* apTexture)
	{
		if(alUnit < 0 || alUnit >= MAX_TEXTUREUNITS) return false;

		m_mapTextureUnits[alUnit] = apTexture;
		if(mpGraphics->IsProgramActive(this)) mpGraphics->ApplyProgramTextures(this);
		return true;
	}

	//-----------------------------------------------------------------------

	void cGpuProgramNVRHI::ApplyValues()
	{
		for(const auto &value : m_mapValues) Apply(value.first, value.second);
	}

	//-----------------------------------------------------------------------

	void cGpuProgramNVRHI::ApplyTextureUnits(const cShaderStageNVRHI &aStage)
	{
		if(m_mapTextureUnits.empty()) return;

		for(const cShaderStageNVRHI::cSampler &sampler : aStage.mvSamplers)
		{
			auto it = m_mapTextureUnits.find(sampler.mlUnit);
			if(it != m_mapTextureUnits.end() && it->second) mpGraphics->BindTextureForProgram(it->first, it->second);
		}
	}

	//-----------------------------------------------------------------------

	void cGpuProgramNVRHI::OnTextureDestroyed(iTexture *apTexture)
	{
		for(auto &value : m_mapValues) if(value.second.mpTexture == apTexture) value.second.mpTexture = NULL;
		for(auto &unit : m_mapTextureUnits) if(unit.second == apTexture) unit.second = NULL;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cGpuProgramNVRHI::Store(const tString& asName, cValue &aValue)
	{
		aValue.mlOffset = mStage.GetUniformOffset(asName, aValue.mlFloatNum);
		m_mapValues[asName] = aValue;
		if(mpGraphics->IsProgramActive(this)) Apply(asName, aValue);
		return true;
	}

	//-----------------------------------------------------------------------

	void cGpuProgramNVRHI::Apply(const std::string &asName, const cValue &aValue)
	{
		if(aValue.mlTextureUnit >= 0)
		{
			if(aValue.mpTexture) mpGraphics->BindTextureForProgram(aValue.mlTextureUnit, aValue.mpTexture);
			return;
		}

		float vMatrix[16];
		const float *pData = aValue.mvData;
		if(aValue.mbStateMatrix)
		{
			mpGraphics->GetStateMatrix(aValue.mMatrixType, aValue.mMatrixOp, vMatrix);
			pData = vMatrix;
		}

		if(aValue.mlOffset >= 0)
		{
			Write(aValue.mlOffset, pData, aValue.mlFloatNum);
			return;
		}

		// OpenGL looks for the name in both stages of the active pair.
		cGpuProgramNVRHI *pOther = mpGraphics->GetOtherActiveProgram(this);
		if(pOther)
		{
			int lOffset = pOther->mStage.GetUniformOffset(asName, aValue.mlFloatNum);
			if(lOffset >= 0) pOther->Write(lOffset, pData, aValue.mlFloatNum);
		}
	}

	//-----------------------------------------------------------------------

	void cGpuProgramNVRHI::Write(int alOffset, const float *apData, int alFloatNum)
	{
		const size_t lSize = sizeof(float) * alFloatNum;
		if(memcmp(&mvUniformData[alOffset], apData, lSize) == 0) return;
		memcpy(&mvUniformData[alOffset], apData, lSize);
		mbUniformsDirty = true;
	}

	//-----------------------------------------------------------------------

}
