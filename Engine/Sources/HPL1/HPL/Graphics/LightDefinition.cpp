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
#include "Graphics/LightDefinition.h"

#include "Graphics/Renderable.h"
#include "Graphics/Texture.h"
#include "Math/Math.h"
#include "Scene/Light3DSpot.h"
#include "Scene/PortalContainer.h"
#include "Scene/World3D.h"
#include "System/LowLevelSystem.h"

#include <cmath>

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// LIGHT DEFINITION
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	eLightState cLightDefinition::GetState(iLight3D *apLight)
	{
		if(!apLight->IsRendered()) return eLightState_Hidden;
		if(apLight->GetFarAttenuation() <= 0) return eLightState_NoRange;
		// The only other reason for iLight3D::IsVisible
		if(!apLight->IsVisible()) return eLightState_NoColor;
		if(apLight->GetLightType() == eLight3DType_Spot && static_cast<cLight3DSpot*>(apLight)->GetTexture() == NULL)
			return eLightState_NoProjectionMap;
		return eLightState_On;
	}

	const char* cLightDefinition::GetStateName(eLightState aState)
	{
		switch(aState)
		{
		case eLightState_On:				return "on";
		case eLightState_Hidden:			return "off (hidden)";
		case eLightState_NoColor:			return "off (black)";
		case eLightState_NoRange:			return "off (no range)";
		case eLightState_NoProjectionMap:	return "off (no projection map)";
		default:							return "";
		}
	}

	//-----------------------------------------------------------------------

	cLightDefinition::cLightDefinition(iLight3D *apLight)
	{
		mpSource = apLight;
		mType = apLight->GetLightType();
		mvPosition = apLight->GetLightPosition();
		// Fading and flickering are part of these two.
		mfRange = apLight->GetFarAttenuation();
		// About the size of the lamps in the game
		mfSize = cMath::Min(mfRange * 0.01f, 0.08f);
		mColor = apLight->GetDiffuseColor();
		mfSpecular = mColor.a;
		mbCastShadows = apLight->GetCastShadows();
		mpFalloffMap = apLight->GetFalloffMap();
		mbOnlyInSector = apLight->GetOnlyAffectInSector();
		mpSector = apLight->GetCurrentSector();

		mvDirection = cVector3f(0,0,-1);
		mfCosMaxAngle = -1;
		mpProjectionMap = NULL;
		m_mtxWorldToProjection = cMatrixf::Identity;

		if(mType == eLight3DType_Spot)
		{
			cLight3DSpot *pSpot = static_cast<cLight3DSpot*>(apLight);

			// Lights shine along the negative z axis.
			const cMatrixf &mtxWorld = pSpot->GetWorldMatrix();
			mvDirection = cVector3f(-mtxWorld.m[0][2], -mtxWorld.m[1][2], -mtxWorld.m[2][2]);
			mvDirection.Normalise();

			const float fTop = std::tan(pSpot->GetFOV() * 0.5f);
			const float fRight = fTop * pSpot->GetAspect();
			mfCosMaxAngle = 1.0f / std::sqrt(1.0f + fTop*fTop + fRight*fRight);

			mpProjectionMap = pSpot->GetTexture();
			m_mtxWorldToProjection = pSpot->GetViewProjMatrix();
		}
	}

	//-----------------------------------------------------------------------

	void CollectLights(cWorld3D *apWorld, tLightDefinitionVec &avLights)
	{
		avLights.clear();
		tLight3DList *pLights = apWorld->GetLightList();
		for(tLight3DListIt it = pLights->begin(); it != pLights->end(); ++it)
			if(cLightDefinition::GetState(*it) == eLightState_On) avLights.push_back(cLightDefinition(*it));
	}

	//-----------------------------------------------------------------------

	void LogLights(cWorld3D *apWorld)
	{
		tLight3DList *pLights = apWorld->GetLightList();
		Log("LIGHTS of '%s': %d\n", apWorld->GetName().c_str(), (int)pLights->size());

		for(tLight3DListIt it = pLights->begin(); it != pLights->end(); ++it)
		{
			iLight3D *pLight = *it;
			const eLightState state = cLightDefinition::GetState(pLight);
			const cLightDefinition light(pLight);

			tString sSpot;
			if(light.mType == eLight3DType_Spot)
			{
				cLight3DSpot *pSpot = static_cast<cLight3DSpot*>(pLight);
				sSpot = " direction=(" + light.mvDirection.ToString() + ") fov=" + cString::ToString(cMath::ToDeg(pSpot->GetFOV())) +
						" aspect=" + cString::ToString(pSpot->GetAspect()) +
						" projection='" + (light.mpProjectionMap ? light.mpProjectionMap->GetName() : tString("")) + "'";
			}

			Log(" %s '%s' %s position=(%s) range=%.3f size=%.3f color=(%.3f, %.3f, %.3f) specular=%.3f shadows=%d%s sector='%s'%s "
				"falloff='%s'%s\n",
				light.mType == eLight3DType_Spot ? "spot" : "point", pLight->GetName().c_str(),
				cLightDefinition::GetStateName(state), light.mvPosition.ToString().c_str(), light.mfRange, light.mfSize,
				light.mColor.r, light.mColor.g, light.mColor.b, light.mfSpecular, light.mbCastShadows ? 1 : 0,
				pLight->GetFlickerActive() ? " flickers" : "",
				light.mpSector ? light.mpSector->GetId().c_str() : "", light.mbOnlyInSector ? " (only there)" : "",
				light.mpFalloffMap ? light.mpFalloffMap->GetName().c_str() : "", sSpot.c_str());
		}
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// SECTOR NUMBERS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cSectorNumbers::Update(cWorld3D *apWorld)
	{
		m_mapNumbers.clear();
		tSectorMap *pSectors = apWorld->GetPortalContainer()->GetSectorMap();
		int lNumber = 0;
		for(tSectorMapIt it = pSectors->begin(); it != pSectors->end(); ++it) m_mapNumbers[it->second] = ++lNumber;
	}

	//-----------------------------------------------------------------------

	int cSectorNumbers::GetNumber(cSector *apSector) const
	{
		std::map<cSector*, int>::const_iterator it = m_mapNumbers.find(apSector);
		return it == m_mapNumbers.end() ? 0 : it->second;
	}

	//-----------------------------------------------------------------------

	void cSectorNumbers::GetSectorBits(iRenderable *apObject, unsigned int *apWords) const
	{
		const int lCurrent = GetNumber(apObject->GetCurrentSector());
		apWords[lCurrent / 32] |= 1u << (lCurrent % 32);

		tRenderContainerDataList *pList = apObject->GetRenderContainerDataList();
		for(tRenderContainerDataListIt it = pList->begin(); it != pList->end(); ++it)
		{
			const int lNumber = GetNumber(static_cast<cSector*>(*it));
			if(lNumber > 0) apWords[lNumber / 32] |= 1u << (lNumber % 32);
		}
	}

	//-----------------------------------------------------------------------

}
