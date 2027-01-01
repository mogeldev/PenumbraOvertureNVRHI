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
#ifndef HPL_LOWLEVELGRAPHICS_WINDOW_SDL_H
#define HPL_LOWLEVELGRAPHICS_WINDOW_SDL_H

#include <SDL3/SDL.h>

#include "Graphics/LowLevelGraphics.h"
#include "Implementation/SDLPixelFormat.h"
#include "Math/MathTypes.h"

namespace hpl {

	/**
	 * Everything a render backend shares with the rest of the SDL layer: the
	 * window, fullscreen and mouse handling, and CPU side bitmaps and fonts.
	 * It must stay free of any graphics API, input and resource code only
	 * know this class and not the backend behind it.
	 */
	class iLowLevelGraphicsWindowSDL : public iLowLevelGraphics
	{
	public:
		iLowLevelGraphicsWindowSDL();
		virtual ~iLowLevelGraphicsWindowSDL();

		void ShowCursor(bool abX);

		cVector2f GetScreenSize();
		// SDL mouse event coordinates are in window space, which can differ from
		// the drawable size on high-DPI displays.
		cVector2f GetWindowSize();
		void RefreshScreenSize();
		cVector2f GetVirtualSize();
		void SetVirtualSize(cVector2f avSize);

		iBitmap2D* CreateBitmap2D(const cVector2l &avSize, unsigned int alBpp);
		iBitmap2D* CreateBitmap2DFromSurface(SDL_Surface* apSurface,const tString& asType);
		iFontData* CreateFontData(const tString &asName);

		iPixelFormat* GetPixelFormat();

		void SetMouseGrab(bool abGrab);
		void SynchronizeMouseGrab();
		// Toggle between the selected kind of fullscreen and a normal window.
		// The drawable size and the backend are refreshed after the transition.
		bool ToggleFullscreen();
		SDL_Window* GetWindow() const { return mpWindow; }

	protected:
		/**
		 * Creates the window and enters fullscreen if wanted and possible.
		 * \param aBackendFlags The window flag for the graphics API, SDL_WINDOW_OPENGL for example.
		 */
		bool CreateSDLWindow(int alWidth, int alHeight, int alBpp, int alWindowMode,
							const tString& asWindowCaption, SDL_WindowFlags aBackendFlags);
		void DestroySDLWindow();

		/**
		 * Called after a switch between fullscreen and windowed, mvScreenSize is up to date.
		 * \return true if the backend can render to the window again.
		 */
		virtual bool OnWindowModeChanged()=0;
		/**
		 * Called when the drawable has a new size, mvScreenSize is up to date.
		 */
		virtual void OnDrawableResized()=0;

		SDL_Window *mpWindow;
		cVector2l mvScreenSize;

		cSDLPixelFormat *mpPixelFormat;

	private:
		void ApplyMouseGrabState(bool abWarpAfterUnlock);

		cVector2f mvVirtualSize;

		bool mbMouseGrabDesired;
		bool mbFullscreenActive;
		bool mbBorderless;
		int mlSelectedWidth;
		int mlSelectedHeight;
		int mlWindowedWidth;
		int mlWindowedHeight;
	};
};
#endif // HPL_LOWLEVELGRAPHICS_WINDOW_SDL_H
