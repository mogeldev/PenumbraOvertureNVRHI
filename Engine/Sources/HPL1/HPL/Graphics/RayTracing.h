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

	class cCamera3D;
	class cRenderSettings;
	class cWorld3D;
	class iRenderable;

	/** What makes the picture of the screen out of smaller ones */
	enum eUpscaler
	{
		/** DLSS if it is possible, otherwise FSR */
		eUpscaler_Auto,
		/** From NVIDIA, for GeForce RTX */
		eUpscaler_DLSS,
		/** From AMD, for all cards. FSR 4 needs a Radeon, others get FSR 3.1. */
		eUpscaler_FSR
	};

	/** How many pixels DLSS and FSR start with. DLAA has as many as the screen and only smooths edges. */
	enum eDlssMode
	{
		eDlssMode_Off,
		eDlssMode_DLAA,
		eDlssMode_Quality,
		eDlssMode_Balanced,
		eDlssMode_Performance,
		eDlssMode_UltraPerformance
	};

	/** What a render backend offers if the GPU can trace rays, see iLowLevelGraphics::GetRayTracing. */
	class iRayTracing
	{
	public:
		iRayTracing() : mbSoftShadows(false), mbIndirectLight(false), mbModernLight(false), mbAntiAliasing(false), mbReflections(false),
						mUpscaler(eUpscaler_Auto), mDlssMode(eDlssMode_Off), mlDlssModel(0) {}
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

		/** Fences and other things with holes cast shadows. Only with the modern light. */
		void SetFenceShadows(bool abX){ mbFenceShadows = abX;}
		bool GetFenceShadows() const { return mbFenceShadows;}

		/** Dust in the air makes the beams of lamps with shadows visible. Only with the modern light. */
		void SetLightBeams(bool abX){ mbLightBeams = abX;}
		bool GetLightBeams() const { return mbLightBeams;}

		/** Smoke, dust and other particles get the light of the lamps and surfaces around them. Only with the modern light. */
		void SetLitParticles(bool abX){ mbLitParticles = abX;}
		bool GetLitParticles() const { return mbLitParticles;}

		/** Water bends the view and gets darker with its depth, and only shines where there is light. Only with the modern light. */
		void SetBetterWater(bool abX){ mbBetterWater = abX;}
		bool GetBetterWater() const { return mbBetterWater;}

		/** Bright things spread light around them, in place of the bloom of the game. Only with the modern light. */
		void SetHdrBloom(bool abX){ mbHdrBloom = abX;}
		bool GetHdrBloom() const { return mbHdrBloom;}

		/** Smooths edges by putting several pictures together. Works for everything in the world. */
		void SetAntiAliasing(bool abX){ mbAntiAliasing = abX;}
		bool GetAntiAliasing() const { return mbAntiAliasing;}

		/** Shiny materials and water reflect what is around them. */
		void SetReflections(bool abX){ mbReflections = abX;}
		bool GetReflections() const { return mbReflections;}

		/** Reflections also show particles and transparent objects. */
		void SetReflectionEffects(bool abX){ mbReflectionEffects = abX;}
		bool GetReflectionEffects() const { return mbReflectionEffects;}

		/** Has to be called before SetDlss. */
		void SetUpscaler(eUpscaler aUpscaler){ mUpscaler = aUpscaler;}
		eUpscaler GetUpscaler() const { return mUpscaler;}
		/**
		 * Draws the world with fewer pixels and lets DLSS or FSR make the picture out of
		 * several of them. Takes the place of the anti aliasing if it is possible.
		 * \param alModel The preset of NVIDIA, 0 lets DLSS choose. FSR does not use it.
		 */
		virtual void SetDlss(eDlssMode aMode, int alModel){ mDlssMode = aMode; mlDlssModel = alModel;}
		eDlssMode GetDlssMode() const { return mDlssMode;}
		int GetDlssModel() const { return mlDlssModel;}
		void SetRayReconstruction(bool abX){ mbRayReconstruction = abX; }
		bool GetRayReconstruction() const { return mbRayReconstruction; }

		/**
		 * Has to be called before anything of the world is drawn, also before the screen is cleared.
		 * The size of the screen can be smaller until EndWorld.
		 * \param abNeedsDepth Something uses the depth buffer after EndWorld, so the picture can not be smoothed.
		 * \param abNeedsSize Something reads the picture of the world while it is drawn, so it needs its full size.
		 */
		virtual void BeginWorld(bool abNeedsDepth, bool abNeedsSize)=0;
		/**
		 * Has to be called when the world is finished, before post effects and menus.
		 * \param abBloom Bloom is wanted.
		 * \return true if the picture has bloom now, so the one of the game has to be left out
		 */
		virtual bool EndWorld(bool abBloom)=0;

		/**
		 * Draws the solid objects with ambient light, lights and shadows over the
		 * current picture. Materials that do not use lights are left as they are.
		 * The depth buffer does not change.
		 * \param apSettings The camera, the ambient color and the shadows are used.
		 * \return false if nothing was drawn
		 */
		virtual bool DrawLitObjects(cWorld3D *apWorld, cRenderSettings *apSettings)=0;

		/**
		 * Has to be called before each transparent object is drawn. Water needs the picture without it.
		 * \return true if OnTransparentDrawn replaces this water. Then it must not move, or it sticks out.
		 */
		virtual bool BeforeTransparentDrawn(iRenderable *apObject, cCamera3D *apCamera)=0;

		/**
		 * Has to be called after each transparent object was drawn, from back to front.
		 * Water gets its reflections here, so that they are behind everything in front of it.
		 */
		virtual void OnTransparentDrawn(iRenderable *apObject, cCamera3D *apCamera)=0;

	private:
		bool mbSoftShadows;
		bool mbIndirectLight;
		bool mbModernLight;
		bool mbFenceShadows = false;
		bool mbLightBeams = false;
		bool mbLitParticles = false;
		bool mbBetterWater = false;
		bool mbHdrBloom = false;
		bool mbAntiAliasing;
		bool mbReflections;
		bool mbReflectionEffects = false;
		bool mbRayReconstruction = false;
		eUpscaler mUpscaler;
		eDlssMode mDlssMode;
		int mlDlssModel;
	};

};
#endif // HPL_RAY_TRACING_H
