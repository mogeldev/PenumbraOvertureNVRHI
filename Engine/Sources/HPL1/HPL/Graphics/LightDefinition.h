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
#ifndef HPL_LIGHT_DEFINITION_H
#define HPL_LIGHT_DEFINITION_H

#include "Graphics/GraphicsTypes.h"
#include "Math/MathTypes.h"
#include "Scene/Light3D.h"
#include "System/SystemTypes.h"

#include <map>
#include <vector>

namespace hpl {

	class cSector;
	class cWorld3D;
	class iRenderable;
	class iTexture;

	//---------------------------------------------------

	/** Why a light of the world gives light or not */
	enum eLightState
	{
		eLightState_On,
		eLightState_Hidden,
		eLightState_NoColor,
		eLightState_NoRange,
		/** A spotlight only shines through its projection map. */
		eLightState_NoProjectionMap,
		eLightState_LastEnum
	};

	//---------------------------------------------------

	/**
	 * Everything that decides how a light looks, with all values in world space.
	 * It gives the same light as the shaders in core/programs, docs/RayTracing.md
	 * has the formula. A renderer needs nothing else from iLight3D.
	 */
	class cLightDefinition
	{
	public:
		static eLightState GetState(iLight3D *apLight);
		static const char* GetStateName(eLightState aState);

		/** \param apLight must have the state eLightState_On */
		explicit cLightDefinition(iLight3D *apLight);

		/** Only to recognize the light in the next frame, it may be deleted by then. */
		const iLight3D *mpSource;
		eLight3DType mType;

		cVector3f mvPosition;
		/** No light from here on. The falloff map covers the way until there. */
		float mfRange;
		/** Radius of the part that shines. The game has no value for it, so it follows the range. */
		float mfSize;
		/** Can be above 1. The values are display values, not linear ones. */
		cColor mColor;
		/** Strength of the highlight, it is white and does not use the color. */
		float mfSpecular;
		bool mbCastShadows;
		/** Brightness, the coordinate is the square of (distance / range). */
		iTexture *mpFalloffMap;

		/** The light only reaches objects in mpSector. */
		bool mbOnlyInSector;
		cSector *mpSector;

		// Spotlights only
		cVector3f mvDirection;
		/** Cosine of the angle between the direction and the corners of the projection map */
		float mfCosMaxAngle;
		/** Color of the light in its picture plane, black outside of the map */
		iTexture *mpProjectionMap;
		/**
		 * World space to the coordinates of the projection map. The map is read at
		 * xy / z. That is z and not w, because the shaders of the game do it like that.
		 * Points with z < 0 are behind the light.
		 */
		cMatrixf m_mtxWorldToProjection;
	};

	typedef std::vector<cLightDefinition> tLightDefinitionVec;

	//---------------------------------------------------

	/**
	 * All lights of the world that are on, also the ones that the camera does not
	 * see. The order is the order in which they were created and there is no limit,
	 * while the render list has room for MAX_NUM_OF_LIGHTS.
	 */
	void CollectLights(cWorld3D *apWorld, tLightDefinitionVec &avLights);

	/** Writes all lights to the log, with the reason for the ones that are off. */
	void LogLights(cWorld3D *apWorld);

	//---------------------------------------------------

	/** Gives the sectors of a world numbers, for the lights that only reach one sector. */
	class cSectorNumbers
	{
	public:
		void Update(cWorld3D *apWorld);

		/** Number of 32 bit words with one bit per sector */
		int GetWordNum() const { return (int)(m_mapNumbers.size() + 1 + 31) / 32; }
		/** 0 for objects outside of all sectors */
		int GetNumber(cSector *apSector) const;
		/** Sets the bits of the sectors for which IsInSector is true. */
		void GetSectorBits(iRenderable *apObject, unsigned int *apWords) const;

	private:
		std::map<cSector*, int> m_mapNumbers;
	};

};
#endif // HPL_LIGHT_DEFINITION_H
