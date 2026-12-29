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
#ifndef HPL_GPU_PROGRAM_NVRHI_H
#define HPL_GPU_PROGRAM_NVRHI_H

#include "Graphics/GPUProgram.h"
#include "Graphics/Texture.h"

#include <nvrhi/nvrhi.h>

#include <map>
#include <string>
#include <vector>

namespace hpl {

	class cLowLevelGraphicsNVRHI;

	/** The SPIR-V stages that are compiled into the game, see PenumbraVulkanShaders.cmake */
	struct cEmbeddedShader
	{
		const char *mpName;
		const uint32_t *mpCode;
		size_t mlSize;
	};
	const cEmbeddedShader* FindEmbeddedShader(const std::string &asName);

	//---------------------------------------------------

	/** Room for the uniforms of one stage */
	const size_t klMaxUniformSize = 512;

	/**
	 * One stage in the format of the backend, with the names and places of its
	 * uniforms and textures.
	 */
	class cShaderStageNVRHI
	{
	public:
		struct cSampler
		{
			int mlUnit;
			eTextureTarget mTarget;
		};

		bool Create(nvrhi::IDevice *apDevice, const std::string &asName, eGpuProgramType aType);

		/**
		 * \return The offset in the uniform block, -1 if there is none with that name
		 * and size. OpenGL ignores values of the wrong size too.
		 */
		int GetUniformOffset(const std::string &asName, int alFloatNum) const;

		nvrhi::ShaderHandle mpShader;
		/** Fragment stages only, the same with alpha test. */
		nvrhi::ShaderHandle mpAlphaTestShader;
		std::vector<cSampler> mvSamplers;
		size_t mlUniformSize = 0;

	private:
		void Reflect(const uint32_t *apCode, size_t alWords);

		struct cUniform
		{
			int mlOffset;
			int mlFloatNum;
		};
		std::map<std::string, cUniform> m_mapUniforms;
	};

	//---------------------------------------------------

	class cGpuProgramNVRHI : public iGpuProgram
	{
	public:
		cGpuProgramNVRHI(tString asName, eGpuProgramType aType, cLowLevelGraphicsNVRHI *apGraphics);
		~cGpuProgramNVRHI();

		bool Reload(){ return false; }
		void Unload(){}
		void Destroy(){}

		tString GetProgramName(){ return msName; }

		/**
		 * \param asFile The GLSL file. Only its name is used, the code itself is part of the game.
		 */
		bool CreateFromFile(const tString& asFile, const tString& asEntry);

		void Bind();
		void UnBind();

		bool SetFloat(const tString& asName, float afX);
		bool SetVec2f(const tString& asName, float afX, float afY);
		bool SetVec3f(const tString& asName, float afX, float afY, float afZ);
		bool SetVec4f(const tString& asName, float afX, float afY, float afZ, float afW);
		bool SetMatrixf(const tString& asName, const cMatrixf& mMtx);
		bool SetMatrixf(const tString& asName, eGpuProgramMatrix mType, eGpuProgramMatrixOp mOp);
		bool SetTexture(const tString& asName, iTexture* apTexture, bool abAutoDisable=true);
		bool SetTextureToUnit(int alUnit, iTexture* apTexture);

		/// NVRHI Specific ///////////

		/** Write all stored values, matrices have their current value. */
		void ApplyValues();
		void ApplyTextureUnits(const cShaderStageNVRHI &aStage);
		void OnTextureDestroyed(iTexture *apTexture);

		const cShaderStageNVRHI& GetStage() const { return mStage; }
		const unsigned char* GetUniformData() const { return mvUniformData.data(); }

		/** Set when the uniform data changed since the last draw. */
		bool mbUniformsDirty;

	private:
		struct cValue
		{
			int mlFloatNum = 0;
			float mvData[16] = {};
			bool mbStateMatrix = false;
			eGpuProgramMatrix mMatrixType = eGpuProgramMatrix_LastEnum;
			eGpuProgramMatrixOp mMatrixOp = eGpuProgramMatrixOp_LastEnum;
			iTexture *mpTexture = NULL;
			int mlTextureUnit = -1;
			int mlOffset = -1;
		};

		bool Store(const tString& asName, cValue &aValue);
		void Apply(const std::string &asName, const cValue &aValue);
		void Write(int alOffset, const float *apData, int alFloatNum);

		cLowLevelGraphicsNVRHI *mpGraphics;
		cShaderStageNVRHI mStage;
		std::map<std::string, cValue> m_mapValues;
		std::map<int, iTexture*> m_mapTextureUnits;
		std::vector<unsigned char> mvUniformData;
	};

};
#endif // HPL_GPU_PROGRAM_NVRHI_H
