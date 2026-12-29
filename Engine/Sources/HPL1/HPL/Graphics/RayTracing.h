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
#ifndef HPL_RAY_TRACING_H
#define HPL_RAY_TRACING_H

namespace hpl {

	class cRenderSettings;
	class cWorld3D;

	/** What a render backend offers if the GPU can trace rays, see iLowLevelGraphics::GetRayTracing. */
	class iRayTracing
	{
	public:
		iRayTracing() : mbSoftShadows(false), mbIndirectLight(false), mbModernLight(false), mbAntiAliasing(false), mbReflections(false) {}
		virtual ~iRayTracing(){}

		// The effects are off by default, then the picture is the same as without rays.

		/** Lights have a size, so shadows get softer with the distance to their caster. */
		void SetSoftShadows(bool abX){ mbSoftShadows = abX;}
		bool GetSoftShadows() const { return mbSoftShadows;}

		/** Lit surfaces light the surfaces around them, with one bounce. */
		void SetIndirectLight(bool abX){ mbIndirectLight = abX;}
		bool GetIndirectLight() const { return mbIndirectLight;}

		/**
		 * A look of its own instead of the one of the game: light without a limit, an
		 * exposure that follows the brightness, and no flat ambient light. It always
		 * has indirect light.
		 */
		void SetModernLight(bool abX){ mbModernLight = abX;}
		bool GetModernLight() const { return mbModernLight;}

		/** Smooths edges by putting several pictures together. Works for everything in the world. */
		void SetAntiAliasing(bool abX){ mbAntiAliasing = abX;}
		bool GetAntiAliasing() const { return mbAntiAliasing;}

		/** Shiny materials and water reflect what is around them. */
		void SetReflections(bool abX){ mbReflections = abX;}
		bool GetReflections() const { return mbReflections;}

		/** Has to be called before anything of the world is drawn. */
		virtual void BeginWorld()=0;
		/** Has to be called when the world is finished, before post effects and menus. */
		virtual void EndWorld()=0;

		/**
		 * Draws the solid objects with ambient light, lights and shadows over the
		 * current picture. Materials that do not use lights are left as they are.
		 * The depth buffer does not change.
		 * \param apSettings The camera, the ambient color and the shadows are used.
		 * \return false if nothing was drawn
		 */
		virtual bool DrawLitObjects(cWorld3D *apWorld, cRenderSettings *apSettings)=0;

	private:
		bool mbSoftShadows;
		bool mbIndirectLight;
		bool mbModernLight;
		bool mbAntiAliasing;
		bool mbReflections;
	};

};
#endif // HPL_RAY_TRACING_H
