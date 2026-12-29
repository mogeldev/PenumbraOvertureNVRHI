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
#include "Implementation/ATIFragmentProgram.h"

#include "Graphics/Material.h"
#include "System/LowLevelSystem.h"

#include <GL/GLee.h>

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// SHADER SETUP
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	static void SetUpDiffuse()
	{
		glSampleMapATI(GL_REG_0_ATI, GL_TEXTURE0_ARB, GL_SWIZZLE_STR_ATI);
		glSampleMapATI(GL_REG_2_ATI, GL_TEXTURE2_ARB, GL_SWIZZLE_STR_ATI);

		//Reg0 = NormlizedVec dot3 Vector(0,0,1)
		float vConst[4] = {0,0,1,0};
		glSetFragmentShaderConstantATI( GL_CON_0_ATI,vConst);
		glColorFragmentOp2ATI(	GL_DOT3_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE,
								GL_REG_0_ATI, GL_NONE, GL_2X_BIT_ATI|GL_BIAS_BIT_ATI,
								GL_CON_0_ATI, GL_NONE, GL_NONE);
		glAlphaFragmentOp2ATI(	GL_DOT3_ATI, GL_REG_0_ATI, GL_NONE,
								GL_REG_0_ATI, GL_NONE, GL_2X_BIT_ATI|GL_BIAS_BIT_ATI,
								GL_CON_0_ATI, GL_NONE, GL_NONE);

		//Reg0 = Light * Attenuation
		glAlphaFragmentOp2ATI(	GL_MUL_ATI, GL_REG_0_ATI, GL_NONE,
								GL_REG_0_ATI, GL_NONE, GL_NONE,
								GL_REG_2_ATI, GL_NONE, GL_NONE);
	}

	//-----------------------------------------------------------------------

	static void SetUpDiffuseTwoUnits()
	{
		glSampleMapATI(GL_REG_0_ATI, GL_TEXTURE0_ARB, GL_SWIZZLE_STR_ATI);
		glSampleMapATI(GL_REG_1_ATI, GL_TEXTURE1_ARB, GL_SWIZZLE_STR_ATI);

		//Reg0 = NormlizedVec dot3 Vector(0,0,1)
		float vConst[4] = {0,0,1,0};
		glSetFragmentShaderConstantATI( GL_CON_0_ATI,vConst);
		glColorFragmentOp2ATI(	GL_DOT3_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE,
								GL_REG_0_ATI, GL_NONE, GL_2X_BIT_ATI|GL_BIAS_BIT_ATI,
								GL_CON_0_ATI, GL_NONE, GL_NONE);
		glAlphaFragmentOp2ATI(	GL_DOT3_ATI, GL_REG_0_ATI, GL_NONE,
								GL_REG_0_ATI, GL_NONE, GL_2X_BIT_ATI|GL_BIAS_BIT_ATI,
								GL_CON_0_ATI, GL_NONE, GL_NONE);

		//Reg0 = Light * Attenuation
		glAlphaFragmentOp2ATI(	GL_MUL_ATI, GL_REG_0_ATI, GL_NONE,
								GL_REG_0_ATI, GL_NONE, GL_NONE,
								GL_REG_1_ATI, GL_NONE, GL_NONE);
	}

	//-----------------------------------------------------------------------

	static void SetUpBump()
	{
		glSampleMapATI(GL_REG_0_ATI, GL_TEXTURE0_ARB, GL_SWIZZLE_STR_ATI);
		glSampleMapATI(GL_REG_1_ATI, GL_TEXTURE1_ARB, GL_SWIZZLE_STR_ATI);
		glSampleMapATI(GL_REG_2_ATI, GL_TEXTURE2_ARB, GL_SWIZZLE_STR_ATI);

		//Reg0 = NormlizedVec dot3 NormalMap
		glColorFragmentOp2ATI(	GL_DOT3_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE,
								GL_REG_1_ATI, GL_NONE, GL_2X_BIT_ATI|GL_BIAS_BIT_ATI,
								GL_REG_0_ATI, GL_NONE, GL_2X_BIT_ATI|GL_BIAS_BIT_ATI);
		glAlphaFragmentOp2ATI(	GL_DOT3_ATI, GL_REG_0_ATI, GL_NONE,
								GL_REG_1_ATI, GL_NONE, GL_2X_BIT_ATI|GL_BIAS_BIT_ATI,
								GL_REG_0_ATI, GL_NONE, GL_2X_BIT_ATI|GL_BIAS_BIT_ATI);

		//Reg0 = Light * Attenuation
		glAlphaFragmentOp2ATI(	GL_MUL_ATI, GL_REG_0_ATI, GL_NONE,
								GL_REG_0_ATI, GL_NONE, GL_NONE,
								GL_REG_2_ATI, GL_NONE, GL_NONE);
	}

	//-----------------------------------------------------------------------

	static void SetUpSpot()
	{
		glSampleMapATI(GL_REG_0_ATI, GL_TEXTURE0_ARB, GL_SWIZZLE_STR_ATI);
		glSampleMapATI(GL_REG_1_ATI, GL_TEXTURE1_ARB, GL_SWIZZLE_STR_DR_ATI);
		glSampleMapATI(GL_REG_2_ATI, GL_TEXTURE2_ARB, GL_SWIZZLE_STR_ATI);

		//Reg0 = Diffuse * Spot
		glColorFragmentOp2ATI(GL_MUL_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE,
			GL_REG_0_ATI, GL_NONE, GL_NONE,
			GL_REG_1_ATI, GL_NONE, GL_NONE);

		//Reg0 = NegRejection * Reg0
		glColorFragmentOp2ATI(GL_MUL_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE,
			GL_REG_0_ATI, GL_NONE, GL_NONE,
			GL_REG_2_ATI, GL_NONE, GL_NONE);

		//Reg0 = LightColor * Reg0
		glColorFragmentOp2ATI(GL_MUL_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE,
			GL_REG_0_ATI, GL_NONE, GL_NONE,
			GL_PRIMARY_COLOR_ARB, GL_NONE, GL_NONE);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PROGRAM
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	class cATIFragmentProgram : public iGLStateProgram
	{
	public:
		cATIFragmentProgram(const tString &asName, const char *apLabel, void (*apSetUpFunc)())
			: iGLStateProgram(asName), mlBind(0), mpLabel(apLabel), mpSetUpFunc(apSetUpFunc)
		{
		}

		~cATIFragmentProgram()
		{
			Log("Deleting ATI shader to %d\n",mlBind);
			if (mlBind) glDeleteFragmentShaderATI(mlBind);
		}

		void Bind()
		{
			glEnable(GL_FRAGMENT_SHADER_ATI);
			glBindFragmentShaderATI(mlBind);
		}

		void UnBind()
		{
			glDisable(GL_FRAGMENT_SHADER_ATI);
		}

	private:
		void InitData()
		{
			mlBind = glGenFragmentShadersATI(1);

			Log("Creating and binding ATI %s shader to %d\n",mpLabel,mlBind);
			glBindFragmentShaderATI(mlBind);

			glBeginFragmentShaderATI();
			mpSetUpFunc();
			glEndFragmentShaderATI();
		}

		int mlBind;
		const char *mpLabel;
		void (*mpSetUpFunc)();
	};

	//-----------------------------------------------------------------------

	iGpuProgram* CreateATIFragmentProgram(eBuiltinFragmentProgram aProgram, iLowLevelGraphics *apLowLevelGraphics)
	{
		cATIFragmentProgram *pProgram = NULL;
		switch(aProgram)
		{
		case eBuiltinFragmentProgram_Diffuse:
			pProgram = hplNew( cATIFragmentProgram, ("Internal_ATIDiffuse","diffuse",SetUpDiffuse) );
			break;
		case eBuiltinFragmentProgram_DiffuseTwoUnits:
			pProgram = hplNew( cATIFragmentProgram, ("Internal_TwoUnit_ATIDiffuse","two unit diffuse",SetUpDiffuseTwoUnits) );
			break;
		case eBuiltinFragmentProgram_Bump:
			pProgram = hplNew( cATIFragmentProgram, ("Internal_ATIBump","bump",SetUpBump) );
			break;
		case eBuiltinFragmentProgram_Spot:
			pProgram = hplNew( cATIFragmentProgram, ("Internal_ATISpot","spot",SetUpSpot) );
			break;
		default:
			return NULL;
		}

		pProgram->SetUp(apLowLevelGraphics);
		return pProgram;
	}

	//-----------------------------------------------------------------------
}
