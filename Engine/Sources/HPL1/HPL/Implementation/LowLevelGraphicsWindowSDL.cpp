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
#include "Implementation/LowLevelGraphicsWindowSDL.h"

#include "Implementation/SDLBitmap2D.h"
#include "Implementation/SDLFontData.h"
#include "System/LowLevelSystem.h"

#include <SDL3_ttf/SDL_ttf.h>

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	iLowLevelGraphicsWindowSDL::iLowLevelGraphicsWindowSDL()
	{
		mvVirtualSize.x = 800;
		mvVirtualSize.y = 600;

		mpWindow = NULL;
		mbMouseGrabDesired = false;
		mbFullscreenActive = false;
		mbBorderless = false;
		mlSelectedWidth = 800;
		mlSelectedHeight = 600;
		mlWindowedWidth = 800;
		mlWindowedHeight = 600;

		mpPixelFormat = hplNew(cSDLPixelFormat, () );

		// SDL_ttf 3 is initialized by the graphics backend after SDL itself.
		if (!TTF_Init())
			Log("SDL3_ttf initialization failed: %s\n", SDL_GetError());
	}

	//-----------------------------------------------------------------------

	iLowLevelGraphicsWindowSDL::~iLowLevelGraphicsWindowSDL()
	{
		hplDelete(mpPixelFormat);
		TTF_Quit();
		DestroySDLWindow();
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void iLowLevelGraphicsWindowSDL::SetMouseGrab(bool abGrab)
	{
		const bool changed = (mbMouseGrabDesired != abGrab);
		mbMouseGrabDesired = abGrab;
		// Keep the desired mode even if input is initialized before the window.
		// The next frame's SynchronizeMouseGrab() applies it once a window exists.
		if (mpWindow == NULL) return;
		ApplyMouseGrabState(changed && !abGrab);
	}

	//-----------------------------------------------------------------------

	void iLowLevelGraphicsWindowSDL::SynchronizeMouseGrab()
	{
		// SDL3 can defer relative mode while focus is changing (e.g. opening the
		// pause menu after Escape). Re-assert the requested state on input frames,
		// but never warp the cursor here; only the actual mode transition may warp.
		ApplyMouseGrabState(false);
	}

	//-----------------------------------------------------------------------

	bool iLowLevelGraphicsWindowSDL::ToggleFullscreen()
	{
		if (!mpWindow) return false;

		const bool currentlyFullscreen =
			(SDL_GetWindowFlags(mpWindow) & SDL_WINDOW_FULLSCREEN) != 0;

		if (currentlyFullscreen)
		{
			// Capture the current windowed dimensions only when we have a valid
			// windowed size; don't accidentally save the fullscreen desktop size.
			if (!SDL_SetWindowFullscreen(mpWindow, false))
			{
				Log("Alt+Enter: could not leave fullscreen: %s\n", SDL_GetError());
				return false;
			}
			SDL_SetWindowFullscreenMode(mpWindow, NULL);
			if (!SDL_SetWindowSize(mpWindow, mlWindowedWidth, mlWindowedHeight))
				Log("Alt+Enter: could not restore windowed size %dx%d: %s\n",
					mlWindowedWidth, mlWindowedHeight, SDL_GetError());
			SDL_SetWindowPosition(mpWindow, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
			if (!SDL_SyncWindow(mpWindow))
				Log("Alt+Enter: could not synchronise windowed mode: %s\n", SDL_GetError());
			mbFullscreenActive = false;
		}
		else
		{
			int currentW = 0, currentH = 0;
			if (SDL_GetWindowSize(mpWindow, &currentW, &currentH) && currentW > 0 && currentH > 0)
			{
				mlWindowedWidth = currentW;
				mlWindowedHeight = currentH;
			}

			SDL_DisplayID displayID = SDL_GetDisplayForWindow(mpWindow);
			if (displayID == 0) displayID = SDL_GetPrimaryDisplay();
			int modeCount = 0;
			SDL_DisplayMode **availableModes = SDL_GetFullscreenDisplayModes(displayID, &modeCount);
			const SDL_DisplayMode *requestedMode = NULL;
			for (int i = 0; !mbBorderless && availableModes && i < modeCount; ++i)
			{
				const SDL_DisplayMode *mode = availableModes[i];
				if (mode && mode->w == mlSelectedWidth && mode->h == mlSelectedHeight)
				{
					requestedMode = mode;
					break;
				}
			}

			bool entered = false;
			if (requestedMode && SDL_SetWindowFullscreenMode(mpWindow, requestedMode))
				entered = SDL_SetWindowFullscreen(mpWindow, true);

			// If borderless is selected or the exclusive mode is unavailable, don't make Alt+Enter
			// a dead key: use SDL3 desktop fullscreen, then refresh to the actual
			// drawable size so the viewport stays aligned with the output.
			if (!entered)
			{
				SDL_SetWindowFullscreenMode(mpWindow, NULL);
				entered = SDL_SetWindowFullscreen(mpWindow, true);
			}
			if (availableModes) SDL_free(availableModes);
			if (!entered)
			{
				SDL_SetWindowFullscreenMode(mpWindow, NULL);
				Log("Alt+Enter: unable to enter fullscreen: %s\n", SDL_GetError());
				return false;
			}
			if (!SDL_SyncWindow(mpWindow))
				Log("Alt+Enter: could not synchronise fullscreen mode: %s\n", SDL_GetError());
			mbFullscreenActive = true;
		}

		RefreshScreenSize();
		if (OnWindowModeChanged())
		{
			// SDL may temporarily release mouse grab while changing display modes.
			// Reapply the existing desired state without changing menu/game policy.
			ApplyMouseGrabState(false);
		}
		Log("Alt+Enter: %s; window=%dx%d drawable=%dx%d\n",
			mbFullscreenActive ? "fullscreen" : "windowed",
			(int)GetWindowSize().x, (int)GetWindowSize().y,
			(int)mvScreenSize.x, (int)mvScreenSize.y);
		return true;
	}

	//-----------------------------------------------------------------------

	void iLowLevelGraphicsWindowSDL::ShowCursor(bool abX)
	{
		if (abX) SDL_ShowCursor();
		else SDL_HideCursor();
	}

	//-----------------------------------------------------------------------

	cVector2f iLowLevelGraphicsWindowSDL::GetScreenSize()
	{
		return cVector2f((float)mvScreenSize.x, (float)mvScreenSize.y);
	}

	//-----------------------------------------------------------------------

	cVector2f iLowLevelGraphicsWindowSDL::GetWindowSize()
	{
		if (mpWindow)
		{
			int width = 0, height = 0;
			if (SDL_GetWindowSize(mpWindow, &width, &height) && width > 0 && height > 0)
				return cVector2f((float)width, (float)height);
		}
		return GetScreenSize();
	}

	//-----------------------------------------------------------------------

	void iLowLevelGraphicsWindowSDL::RefreshScreenSize()
	{
		if (!mpWindow) return;

		int width = 0, height = 0;
		if (!SDL_GetWindowSizeInPixels(mpWindow, &width, &height) || width <= 0 || height <= 0) return;
		if (mvScreenSize.x == width && mvScreenSize.y == height) return;

		mvScreenSize = cVector2l(width, height);
		Log("SDL3 drawable resized to %dx%d\n", width, height);
		OnDrawableResized();
	}

	//-----------------------------------------------------------------------

	cVector2f iLowLevelGraphicsWindowSDL::GetVirtualSize()
	{
		return mvVirtualSize;
	}

	//-----------------------------------------------------------------------

	void iLowLevelGraphicsWindowSDL::SetVirtualSize(cVector2f avSize)
	{
		mvVirtualSize = avSize;
	}

	//-----------------------------------------------------------------------

	iPixelFormat* iLowLevelGraphicsWindowSDL::GetPixelFormat()
	{
		return mpPixelFormat;
	}

	//-----------------------------------------------------------------------

	iBitmap2D* iLowLevelGraphicsWindowSDL::CreateBitmap2D(const cVector2l &avSize, unsigned int alBpp)
	{
		cSDLBitmap2D *pBmp = hplNew( cSDLBitmap2D, (mpPixelFormat) );
		pBmp->Create(avSize,alBpp);

		return pBmp;
	}

	//-----------------------------------------------------------------------

	iBitmap2D* iLowLevelGraphicsWindowSDL::CreateBitmap2DFromSurface(SDL_Surface* apSurface,const tString& asType)
	{
		cSDLBitmap2D *pBmp = hplNew( cSDLBitmap2D, (apSurface,mpPixelFormat,asType) );

		pBmp->msType = asType;

		return pBmp;
	}

	//-----------------------------------------------------------------------

	iFontData* iLowLevelGraphicsWindowSDL::CreateFontData(const tString &asName)
	{
		return hplNew( cSDLFontData, (asName, this) );
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PROTECTED METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool iLowLevelGraphicsWindowSDL::CreateSDLWindow(int alWidth, int alHeight, int alBpp, int alWindowMode,
									const tString& asWindowCaption, SDL_WindowFlags aBackendFlags)
	{
		mvScreenSize.x = alWidth;
		mvScreenSize.y = alHeight;

		// SDL3's SDL_WINDOW_FULLSCREEN means borderless desktop fullscreen by
		// default; it does not switch to the requested width/height. Create the
		// window first, select the requested display mode explicitly, and only
		// then enter fullscreen. Otherwise a 1920x1080 request can render into a
		// smaller stored viewport on a 4K desktop, which also constrains the
		// engine's virtual mouse to a small part of the screen.
		SDL_WindowFlags windowFlags = aBackendFlags | SDL_WINDOW_RESIZABLE;

		Log(" Setting video mode: %d x %d - %d bpp\n", alWidth, alHeight, alBpp);
		mpWindow = SDL_CreateWindow(asWindowCaption.c_str(), alWidth, alHeight, windowFlags);
		if (mpWindow == NULL)
		{
			Error("Could not create the requested display window; trying 640x480.\n");
			mvScreenSize = cVector2l(640, 480);
			alWidth = 640;
			alHeight = 480;
			mpWindow = SDL_CreateWindow(asWindowCaption.c_str(), (int)mvScreenSize.x,
				(int)mvScreenSize.y, windowFlags);
			if (mpWindow == NULL)
			{
				FatalError("Unable to initialize display: %s\n", SDL_GetError());
				return false;
			}
		}

		// Remember the selected pixel resolution independently of the currently
		// active drawable. Alt+Enter uses these values when choosing an exclusive
		// fullscreen mode, while windowed sizes are stored in SDL logical units.
		mlSelectedWidth = alWidth;
		mlSelectedHeight = alHeight;
		int initialLogicalW = 0, initialLogicalH = 0;
		int initialPixelW = 0, initialPixelH = 0;
		if (SDL_GetWindowSize(mpWindow, &initialLogicalW, &initialLogicalH) &&
			SDL_GetWindowSizeInPixels(mpWindow, &initialPixelW, &initialPixelH) &&
			initialLogicalW > 0 && initialLogicalH > 0 && initialPixelW > 0 && initialPixelH > 0)
		{
			mlWindowedWidth = (initialLogicalW * alWidth + initialPixelW / 2) / initialPixelW;
			mlWindowedHeight = (initialLogicalH * alHeight + initialPixelH / 2) / initialPixelH;
		}
		else
		{
			mlWindowedWidth = alWidth;
			mlWindowedHeight = alHeight;
		}
		if (mlWindowedWidth < 320) mlWindowedWidth = 320;
		if (mlWindowedHeight < 200) mlWindowedHeight = 200;

		bool fullscreenEntered = false;
		mbBorderless = alWindowMode == eWindowMode_Borderless;
		if (mbBorderless)
		{
			// Without a mode SDL covers the desktop and does not change the resolution.
			fullscreenEntered = SDL_SetWindowFullscreenMode(mpWindow, NULL) && SDL_SetWindowFullscreen(mpWindow, true);
			if (!fullscreenEntered || !SDL_SyncWindow(mpWindow))
				Log("SDL3 could not enter borderless fullscreen: %s\n", SDL_GetError());
		}
		else if (alWindowMode)
		{
			SDL_DisplayID displayID = SDL_GetDisplayForWindow(mpWindow);
			if (displayID == 0) displayID = SDL_GetPrimaryDisplay();

			int modeCount = 0;
			SDL_DisplayMode **availableModes = SDL_GetFullscreenDisplayModes(displayID, &modeCount);
			const SDL_DisplayMode *requestedMode = NULL;
			for (int i = 0; availableModes && i < modeCount; ++i)
			{
				const SDL_DisplayMode *mode = availableModes[i];
				if (mode && mode->w == alWidth && mode->h == alHeight)
				{
					requestedMode = mode;
					break;
				}
			}

			// Only use fullscreen when SDL can actually apply the requested mode.
			// SDL3's NULL fullscreen mode means desktop-sized borderless fullscreen,
			// which would desynchronise the selected resolution from the GL drawable.
			if (requestedMode != NULL && SDL_SetWindowFullscreenMode(mpWindow, requestedMode))
			{
				if (SDL_SetWindowFullscreen(mpWindow, true))
				{
					if (SDL_SyncWindow(mpWindow))
					{
						int modeWindowW = 0, modeWindowH = 0;
						int modePixelW = 0, modePixelH = 0;
						const bool gotModeWindow = SDL_GetWindowSize(mpWindow, &modeWindowW, &modeWindowH);
						const bool gotModePixels = SDL_GetWindowSizeInPixels(mpWindow, &modePixelW, &modePixelH);
						// SDL3 logical window coordinates can differ from physical drawable
						// pixels on high-DPI displays. The chosen display mode is correct if
						// the actual OpenGL drawable matches the requested resolution; mouse
						// coordinates are scaled separately from logical window coordinates.
						fullscreenEntered = gotModeWindow && gotModePixels &&
							modeWindowW > 0 && modeWindowH > 0 &&
							modePixelW == alWidth && modePixelH == alHeight;
						if (!fullscreenEntered)
							Log("SDL3 fullscreen returned window %dx%d / drawable %dx%d for requested drawable %dx%d; using a corrected windowed mode.\n",
								modeWindowW, modeWindowH, modePixelW, modePixelH, alWidth, alHeight);
					}
					else
						Log("SDL3 could not synchronise fullscreen mode: %s\n", SDL_GetError());
				}
				else
					Log("SDL3 could not enter exclusive fullscreen: %s\n", SDL_GetError());
			}
			else
			{
				Log("Requested fullscreen mode %dx%d is unavailable; preserving the selected resolution in windowed mode.\n",
					alWidth, alHeight);
			}

			if (availableModes) SDL_free(availableModes);
		}

		mbFullscreenActive = fullscreenEntered;
		if (!fullscreenEntered)
		{
			// If exclusive fullscreen could not provide an exact pixel-sized
			// drawable, do not silently switch to desktop fullscreen. A centered
			// window keeps the user's selected resolution and framebuffer aligned.
			if ((SDL_GetWindowFlags(mpWindow) & SDL_WINDOW_FULLSCREEN) != 0)
				SDL_SetWindowFullscreen(mpWindow, false);
			SDL_SetWindowFullscreenMode(mpWindow, NULL);
			if (!SDL_SetWindowSize(mpWindow, alWidth, alHeight))
				Log("SDL3 could not apply requested window size %dx%d: %s\n", alWidth, alHeight, SDL_GetError());
			SDL_SetWindowPosition(mpWindow, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
			SDL_SyncWindow(mpWindow);

			// If Windows DPI scaling makes the initial window's drawable larger or
			// smaller than the selected resolution, calibrate the logical window
			// size against the actual pixel size. Retry a few times because native
			// window size changes are asynchronous on some SDL3 backends.
			for (int attempt = 0; attempt < 3; ++attempt)
			{
				int logicalW = 0, logicalH = 0, pixelW = 0, pixelH = 0;
				if (!SDL_GetWindowSize(mpWindow, &logicalW, &logicalH) ||
					!SDL_GetWindowSizeInPixels(mpWindow, &pixelW, &pixelH) ||
					logicalW <= 0 || logicalH <= 0 || pixelW <= 0 || pixelH <= 0 ||
					(pixelW == alWidth && pixelH == alHeight))
					break;

				int correctedW = (logicalW * alWidth + pixelW / 2) / pixelW;
				int correctedH = (logicalH * alHeight + pixelH / 2) / pixelH;
				if (correctedW < 1) correctedW = 1;
				if (correctedH < 1) correctedH = 1;
				if (correctedW == logicalW && correctedH == logicalH) break;
				if (!SDL_SetWindowSize(mpWindow, correctedW, correctedH))
					break;
				SDL_SyncWindow(mpWindow);
			}
			int finalWindowedW = 0, finalWindowedH = 0;
			if (SDL_GetWindowSize(mpWindow, &finalWindowedW, &finalWindowedH) &&
				finalWindowedW > 0 && finalWindowedH > 0)
			{
				mlWindowedWidth = finalWindowedW;
				mlWindowedHeight = finalWindowedH;
			}
		}

		// Store the effective drawable size, not merely the requested mode.
		// This also keeps rendering and mouse scaling correct if the display
		// falls back to a corrected windowed size or uses a different pixel density.
		int windowWidth = 0, windowHeight = 0;
		int drawableWidth = 0, drawableHeight = 0;
		const bool gotWindowSize = SDL_GetWindowSize(mpWindow, &windowWidth, &windowHeight);
		const bool gotDrawableSize = SDL_GetWindowSizeInPixels(mpWindow, &drawableWidth, &drawableHeight);
		if (gotDrawableSize && drawableWidth > 0 && drawableHeight > 0)
			mvScreenSize = cVector2l(drawableWidth, drawableHeight);
		else if (gotWindowSize && windowWidth > 0 && windowHeight > 0)
			mvScreenSize = cVector2l(windowWidth, windowHeight);
		Log(" Effective SDL3 window size: %dx%d; drawable: %dx%d (requested: %dx%d)\n",
			windowWidth, windowHeight, (int)mvScreenSize.x, (int)mvScreenSize.y, alWidth, alHeight);
		if (!(mbBorderless && fullscreenEntered) && drawableWidth > 0 && drawableHeight > 0 &&
			(drawableWidth != alWidth || drawableHeight != alHeight))
			Warning("SDL3 drawable is %dx%d instead of selected %dx%d; OpenGL viewport will follow the actual drawable.\n",
				drawableWidth, drawableHeight, alWidth, alHeight);
		if (windowWidth != drawableWidth || windowHeight != drawableHeight)
			Log("SDL3 logical window size differs from drawable size; input coordinates will be scaled between these spaces.\n");

		return true;
	}

	//-----------------------------------------------------------------------

	void iLowLevelGraphicsWindowSDL::DestroySDLWindow()
	{
		if (mpWindow) SDL_DestroyWindow(mpWindow);
		mpWindow = NULL;
	}

	//-----------------------------------------------------------------------

	void iLowLevelGraphicsWindowSDL::ApplyMouseGrabState(bool abWarpAfterUnlock)
	{
		if (mpWindow == NULL) return;

		if (mbMouseGrabDesired)
		{
			// Relative mode already confines the cursor for gameplay. Clear any
			// leftover absolute confinement only when repairing a partial mode.
			const bool mouseGrabbed = SDL_GetWindowMouseGrab(mpWindow);
			const bool relativeMode = SDL_GetWindowRelativeMouseMode(mpWindow);
			if (!mouseGrabbed || !relativeMode)
			{
				if (!SDL_SetWindowMouseRect(mpWindow, NULL))
					Log("SDL3 could not clear mouse confinement rectangle: %s\n", SDL_GetError());
			}

			// Relative mode needs a focused window on some backends. If it is not
			// focused yet, leave the requested state pending and retry next frame.
			if ((SDL_GetWindowFlags(mpWindow) & SDL_WINDOW_INPUT_FOCUS) != 0)
			{
				if (!mouseGrabbed && !SDL_SetWindowMouseGrab(mpWindow, true))
					Log("SDL3 could not grab the gameplay mouse: %s\n", SDL_GetError());
				if (!relativeMode && !SDL_SetWindowRelativeMouseMode(mpWindow, true))
					Log("SDL3 could not enable relative mouse mode: %s\n", SDL_GetError());
			}
		}
		else
		{
			const bool relativeMode = SDL_GetWindowRelativeMouseMode(mpWindow);
			const bool mouseGrabbed = SDL_GetWindowMouseGrab(mpWindow);

			// SDL3 documents warping before leaving relative mode when the caller
			// wants a predictable absolute cursor position. Doing it afterward can
			// race the platform's relative-mode recenter operation on ESC.
			if (abWarpAfterUnlock && (relativeMode || mouseGrabbed) &&
				SDL_GetMouseFocus() == mpWindow)
			{
				int width = 0, height = 0;
				if (SDL_GetWindowSize(mpWindow, &width, &height) && width > 0 && height > 0)
					SDL_WarpMouseInWindow(mpWindow, (float)width * 0.5f, (float)height * 0.5f);
			}

			if (relativeMode && !SDL_SetWindowRelativeMouseMode(mpWindow, false))
				Log("SDL3 could not disable relative mouse mode: %s\n", SDL_GetError());
			if (mouseGrabbed && !SDL_SetWindowMouseGrab(mpWindow, false))
				Log("SDL3 could not release the mouse grab: %s\n", SDL_GetError());
			// Clear confinement only during a mode transition/repair. Calling the
			// SDL setter every menu frame is unnecessary and can itself race cursor
			// updates on some Windows SDL3 backends.
			if (relativeMode || mouseGrabbed || abWarpAfterUnlock)
			{
				if (!SDL_SetWindowMouseRect(mpWindow, NULL))
					Log("SDL3 could not clear mouse confinement rectangle: %s\n", SDL_GetError());
			}
		}
	}

	//-----------------------------------------------------------------------
}
