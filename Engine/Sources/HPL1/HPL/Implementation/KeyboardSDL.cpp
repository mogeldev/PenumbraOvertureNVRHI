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
#include "Implementation/KeyboardSDL.h"

#include <SDL3/SDL.h>

#include "Implementation/LowLevelInputSDL.h"
#include "Implementation/KeySDL.h"

#ifdef WIN32
#include <conio.h>
#endif

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cKeyboardSDL::cKeyboardSDL(cLowLevelInputSDL *apLowLevelInputSDL) : iKeyboard("SDL Portable Keyboard")
	{
		mpLowLevelInputSDL = apLowLevelInputSDL;

		mvKeyArray.resize(eKey_LastEnum);
		ClearKeyList();

	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	void cKeyboardSDL::Update()
	{
		mlstKeysPressed.clear();
		std::list<SDL_Event>::iterator it = mpLowLevelInputSDL->mlstEvents.begin();
		for(; it != mpLowLevelInputSDL->mlstEvents.end(); ++it)
		{
			SDL_Event *pEvent = &(*it);

			if(pEvent->type != SDL_EVENT_KEY_DOWN && pEvent->type != SDL_EVENT_KEY_UP)
			{
				continue;
			}

			eKey key = SDLToKey(pEvent->key.key);
			mvKeyArray[key] = pEvent->type == SDL_EVENT_KEY_DOWN?true:false;

			if(pEvent->type == SDL_EVENT_KEY_DOWN)
			{
				int sdl_mod = pEvent->key.mod;
				mModifier = eKeyModifier_NONE;

				if(sdl_mod & SDL_KMOD_CTRL)		mModifier |= eKeyModifier_CTRL;
				if(sdl_mod & SDL_KMOD_SHIFT)	mModifier |= eKeyModifier_SHIFT;
				if(sdl_mod & SDL_KMOD_ALT)		mModifier |= eKeyModifier_ALT;
				if(sdl_mod & SDL_KMOD_GUI)		mModifier |= eKeyModifier_META;

				mlstKeysPressed.push_back(cKeyPress(key,(pEvent->key.key >= 32 && pEvent->key.key < 127 ? (unsigned short)pEvent->key.key : 0),mModifier));

				//if(mlstKeysPressed.size()>MAX_KEY_PRESSES) mlstKeysPressed.pop_front();
			}
		}
	}

	//-----------------------------------------------------------------------

	bool cKeyboardSDL::KeyIsDown(eKey aKey)
	{
		return mvKeyArray[aKey];
	}

	//-----------------------------------------------------------------------


	cKeyPress cKeyboardSDL::GetKey()
	{
		cKeyPress key = mlstKeysPressed.front();
		mlstKeysPressed.pop_front();
		return key;
	}

	//-----------------------------------------------------------------------

	bool cKeyboardSDL::KeyIsPressed()
	{
		return mlstKeysPressed.empty()==false;
	}

	//-----------------------------------------------------------------------

	eKeyModifier cKeyboardSDL::GetModifier()
	{
		return mModifier;
	}

	//-----------------------------------------------------------------------

	tString cKeyboardSDL::KeyToString(eKey)
	{
		return "None";
	}

	//-----------------------------------------------------------------------

	eKey cKeyboardSDL::StringToKey(tString)
	{
		return eKey_NONE;
	}

	//-----------------------------------------------------------------------

	/////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	/////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	eKey cKeyboardSDL::SDLToKey(int alKey)
	{
		return SDLKeyToKey(alKey);
	}

	//-----------------------------------------------------------------------

	void cKeyboardSDL::ClearKeyList()
	{
		mvKeyArray.assign(mvKeyArray.size(),false);
	}

	//-----------------------------------------------------------------------

}
