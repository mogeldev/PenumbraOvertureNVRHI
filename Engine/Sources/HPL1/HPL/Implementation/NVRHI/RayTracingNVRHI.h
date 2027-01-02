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
#ifndef HPL_RAY_TRACING_NVRHI_H
#define HPL_RAY_TRACING_NVRHI_H

#include "Graphics/LightDefinition.h"
#include "Graphics/RayTracing.h"
#include "Implementation/NVRHI/DlssNVRHI.h"
#include "Implementation/NVRHI/FsrNVRHI.h"
#include "Implementation/NVRHI/GeometryHeapNVRHI.h"
#include "Implementation/NVRHI/GpuProgramNVRHI.h"

#include <nvrhi/nvrhi.h>

#include <array>
#include <deque>
#include <map>
#include <unordered_map>
#include <vector>

namespace hpl {

	class cLowLevelGraphicsNVRHI;
	class cSubMeshEntity;
	class iMaterial;

	/** Also in RayScene.glsl */
	const int klRayTracingChangedLights = 8;
	/** The light of particles is a picture with a pixel for every corner. Every emitter starts with a new row. */
	const int klRayTracingParticleRowSize = 256;
	const int klRayTracingParticleRows = 256;

	//---------------------------------------------------

	/** The triangles of a vertex buffer in the form that rays need */
	struct cRayMeshNVRHI
	{
		nvrhi::rt::AccelStructHandle mpAccelStruct;
		int mlVertexNum = 0;
		int mlMaxIndexNum = 0;
		/** The positions or indices changed since the last build. */
		bool mbOutdated = true;
		cVector3f mvCenter, mvHalfSize;

		// Place in the memory of the acceleration structures
		int mlPage = -1;
		uint64_t mlOffset = 0;
		uint64_t mlSize = 0;
	};

	/** Where shaders find the vertices of a mesh, only valid during the current frame */
	struct cRayGeometryNVRHI
	{
		cGeometrySlice mPositions;
		/** From the last frame, not valid if the shape has not changed */
		cGeometrySlice mLastPositions;
		cGeometrySlice mNormals;
		cGeometrySlice mTexCoords;
		/** Not valid if the mesh has no tangents */
		cGeometrySlice mTangents;
		cGeometrySlice mIndices;
		/** Not valid if the vertices have no colors */
		cGeometrySlice mColors;
		int mlVertexNum = 0;
		int mlIndexNum = 0;
		/** There can be up to this many later. */
		int mlMaxIndexNum = 0;
	};

	//---------------------------------------------------

	/** An array of textures that shaders index freely. */
	class cTextureArrayNVRHI
	{
	public:
		bool Init(nvrhi::IDevice *apDevice);

		nvrhi::IBindingLayout* GetLayout(){ return mpLayout; }
		int GetNumber(nvrhi::ITexture *apTexture);
		/** Makes a new table if there are new textures, because the GPU may still read the old one. */
		nvrhi::IDescriptorTable* GetTable(std::vector<nvrhi::ResourceHandle> &avReleased);
		/** Lets go of all textures, the ones still in use have to be added again. */
		void Clear(std::vector<nvrhi::ResourceHandle> &avReleased);

		const std::vector<nvrhi::TextureHandle>& GetTextures() const { return mvTextures; }

	private:
		nvrhi::IDevice *mpDevice = nullptr;
		nvrhi::BindingLayoutHandle mpLayout;
		nvrhi::DescriptorTableHandle mpTable;
		bool mbOutdated = true;
		std::vector<nvrhi::TextureHandle> mvTextures;
		std::unordered_map<nvrhi::ITexture*, int> m_mapNumbers;
	};

	//---------------------------------------------------

	/** What all passes that trace rays or read their pictures have in common */
	struct cRayPassContextNVRHI
	{
		nvrhi::IDevice *mpDevice;
		nvrhi::ICommandList *mpCommandList;
		nvrhi::IShader *mpVertexShader;
		nvrhi::IBindingLayout *mpSceneLayout;
		nvrhi::IBindingLayout *mpTextureLayout;
		nvrhi::IBindingLayout *mpPictureLayout;
		nvrhi::IBindingSet *mpScene;
		nvrhi::IDescriptorTable *mpTextures;
	};

	/** A fragment shader for all pixels of a picture */
	class cRayPassNVRHI
	{
	public:
		bool Create(nvrhi::IDevice *apDevice, const char *apShader);
		/**
		 * \param apPictures The pictures that the shader reads
		 * \param abKeepAlpha Some materials use the alpha channel of the real picture later.
		 * \param abBlend The alpha of the shader says how much of its color there is.
		 * \param apPart Only these pixels, NULL for all
		 */
		bool Draw(const cRayPassContextNVRHI &aContext, nvrhi::IFramebuffer *apTarget, nvrhi::IBindingSet *apPictures,
					bool abKeepAlpha=false, bool abBlend=false, const nvrhi::Rect *apPart=nullptr);

	private:
		cShaderStageNVRHI mStage;
		nvrhi::GraphicsPipelineHandle mpPipeline;
	};

	//---------------------------------------------------

	/**
	 * The pictures with the indirect light, or with the reflections. They have half
	 * the size of the real one. Two sets take turns, because every picture continues
	 * the last one.
	 */
	class cIndirectLightNVRHI
	{
	public:
		cIndirectLightNVRHI();

		/** \param alFilterPasses Has to be odd */
		bool Init(nvrhi::IDevice *apDevice, const char *apTraceShader, int alFilterPasses);

		/** Has to be called before the constants are written. \return false if there are no pictures */
		bool BeginFrame(const cRayPassContextNVRHI &aContext, const cVector2f &avScreenSize, unsigned int alFrame);
		/** Is there a last picture that the next one can continue? */
		bool HasLast() const { return mbHasLast; }
		int GetWidth() const { return mlWidth; }
		int GetHeight() const { return mlHeight; }

		int GetFilterPasses() const { return mlFilterPasses; }
		/** \param apPictures The last light and its surfaces, and more if the shader needs it */
		void Trace(const cRayPassContextNVRHI &aContext, nvrhi::IBindingSet *apPictures);
		void Filter(const cRayPassContextNVRHI &aContext, int alPass);

		/** From the last picture, before the filter */
		nvrhi::ITexture* GetLastLight() const { return mvTraced[1 - mlCurrent]->getDesc().colorAttachments[0].texture; }
		nvrhi::ITexture* GetLastSurfaces() const { return mvTraced[1 - mlCurrent]->getDesc().colorAttachments[1].texture; }
		/** The finished light and the surfaces that belong to it */
		nvrhi::ITexture* GetLight() const { return mvFiltered[0]->getDesc().colorAttachments[0].texture; }
		nvrhi::ITexture* GetSurfaces() const { return mvTraced[mlCurrent]->getDesc().colorAttachments[1].texture; }

	private:
		bool CreatePictures(const cRayPassContextNVRHI &aContext);

		cRayPassNVRHI mTracePass;
		cRayPassNVRHI mFilterPass;

		nvrhi::FramebufferHandle mvTraced[2];
		nvrhi::FramebufferHandle mvFiltered[2];
		// The surfaces of set i with 0: its traced light, 1 and 2: the filtered light
		nvrhi::BindingSetHandle mvInputs[2][3];

		int mlFilterPasses;
		int mlWidth, mlHeight;
		int mlCurrent;
		unsigned int mlLastFrame;
		bool mbHasLast;
	};

	//---------------------------------------------------

	/** The picture without a limit for the modern light, and its exposure */
	class cModernLightNVRHI
	{
	public:
		cModernLightNVRHI();

		bool Init(nvrhi::IDevice *apDevice);

		/** \return false if there is no picture */
		bool BeginFrame(const cRayPassContextNVRHI &aContext, const cVector2f &avScreenSize, unsigned int alFrame);
		/** Part of the new exposure in the next one, 1 if there is no last one */
		float GetAdaptation() const { return mfAdaptation; }

		nvrhi::IFramebuffer* GetTarget(){ return mpLight; }
		nvrhi::ITexture* GetExposure() const { return mvExposure[mlCurrent]->getDesc().colorAttachments[0].texture; }
		/** Finds the exposure and draws the light into the real picture. */
		bool Finish(const cRayPassContextNVRHI &aContext, nvrhi::IFramebuffer *apFramebuffer);

	private:
		bool CreatePictures(const cRayPassContextNVRHI &aContext);

		cRayPassNVRHI mExposurePass;
		cRayPassNVRHI mToneMappingPass;

		nvrhi::FramebufferHandle mpLight;
		nvrhi::FramebufferHandle mvExposure[2];
		// The light with exposure i
		nvrhi::BindingSetHandle mvInputs[2];

		int mlWidth, mlHeight;
		int mlCurrent;
		unsigned int mlLastFrame;
		unsigned long mlLastTime;
		float mfAdaptation;
	};

	//---------------------------------------------------

	/**
	 * The light that dust in the air sends to the camera, in pictures with half the size.
	 * Every picture continues the last one, like the indirect light.
	 */
	class cLightBeamsNVRHI
	{
	public:
		bool Init(nvrhi::IDevice *apDevice);

		/** \return false if there are no pictures */
		bool BeginFrame(const cRayPassContextNVRHI &aContext, int alWidth, int alHeight, unsigned int alFrame);
		bool HasLast() const { return mbHasLast; }

		bool Trace(const cRayPassContextNVRHI &aContext, nvrhi::IBindingSet *apPictures){ return mTracePass.Draw(aContext, mvTraced[mlCurrent], apPictures); }
		bool Filter(const cRayPassContextNVRHI &aContext, nvrhi::IBindingSet *apPictures){ return mFilterPass.Draw(aContext, mpFiltered, apPictures); }
		/** Adds the light to the picture of the world. */
		bool Draw(const cRayPassContextNVRHI &aContext, nvrhi::IFramebuffer *apTarget, nvrhi::IBindingSet *apPictures){ return mDrawPass.Draw(aContext, apTarget, apPictures, true); }
		/** A copy, because a pass can not read the picture that it draws into. */
		nvrhi::ITexture* CopyPicture(const cRayPassContextNVRHI &aContext, nvrhi::ITexture *apPicture);

		/** \param alPicture 0 is the light, 1 the depth */
		nvrhi::ITexture* GetTraced(int alPicture) const { return mvTraced[mlCurrent]->getDesc().colorAttachments[alPicture].texture; }
		nvrhi::ITexture* GetLastTraced(int alPicture) const { return mvTraced[1 - mlCurrent]->getDesc().colorAttachments[alPicture].texture; }
		nvrhi::ITexture* GetLight() const { return mpFiltered->getDesc().colorAttachments[0].texture; }

	private:
		bool CreatePictures(const cRayPassContextNVRHI &aContext);

		cRayPassNVRHI mTracePass;
		cRayPassNVRHI mFilterPass;
		cRayPassNVRHI mDrawPass;

		nvrhi::FramebufferHandle mvTraced[2];
		nvrhi::FramebufferHandle mpFiltered;
		nvrhi::TextureHandle mpCopy;

		int mlWidth = 0, mlHeight = 0;
		int mlCurrent = 0;
		unsigned int mlLastFrame = 0;
		bool mbHasLast = false;
	};

	//---------------------------------------------------

	/** Puts several pictures together, each of them drawn a part of a pixel further. */
	class cAntiAliasingNVRHI
	{
	public:
		cAntiAliasingNVRHI();

		bool Init(nvrhi::IDevice *apDevice);

		/** \param apPicture The current picture. \return false if there are no pictures */
		bool BeginFrame(const cRayPassContextNVRHI &aContext, nvrhi::ITexture *apPicture, unsigned int alFrame);
		bool HasLast() const { return mbHasLast; }
		bool Draw(const cRayPassContextNVRHI &aContext, nvrhi::IFramebuffer *apFramebuffer);

	private:
		bool CreatePictures(const cRayPassContextNVRHI &aContext);

		cRayPassNVRHI mMixPass;
		cRayPassNVRHI mCopyPass;

		nvrhi::TextureHandle mpPicture;
		nvrhi::FramebufferHandle mvMixed[2];
		// The current picture with result i
		nvrhi::BindingSetHandle mvInputs[2];

		int mlCurrent;
		unsigned int mlLastFrame;
		bool mbHasLast;
	};

	//---------------------------------------------------

	/**
	 * Light that bright things spread around them. The picture of the world gets smaller
	 * step by step, and then the steps are put together again, from the smallest one on.
	 */
	class cBloomNVRHI
	{
	public:
		bool Init(nvrhi::IDevice *apDevice);

		/** \param apPicture The finished picture of apFramebuffer. \return false if nothing was drawn */
		bool Draw(const cRayPassContextNVRHI &aContext, nvrhi::ITexture *apPicture, nvrhi::IFramebuffer *apFramebuffer);

	private:
		bool CreatePictures(const cRayPassContextNVRHI &aContext);

		cRayPassNVRHI mStartPass;
		cRayPassNVRHI mDownPass;
		cRayPassNVRHI mUpPass;
		cRayPassNVRHI mDrawPass;

		nvrhi::TextureHandle mpCopy;
		// The first ones have half the size of the screen.
		std::vector<nvrhi::FramebufferHandle> mvDown;
		std::vector<nvrhi::FramebufferHandle> mvUp;
		std::vector<nvrhi::BindingSetHandle> mvDownInputs;
		std::vector<nvrhi::BindingSetHandle> mvUpInputs;
		nvrhi::BindingSetHandle mpDrawInputs;
	};

	//---------------------------------------------------

	/**
	 * Ray tracing on top of the normal renderer. In every frame it collects all
	 * objects and lights of the world, also the ones the camera does not see.
	 * The shaders are in RayScene.glsl, RayLights.glsl and the other files with Ray in their name.
	 */
	class cRayTracingNVRHI : public iRayTracing
	{
	public:
		explicit cRayTracingNVRHI(cLowLevelGraphicsNVRHI *apGraphics);

		bool Init();

		void SetDlss(eDlssMode aMode, int alModel);
		bool DrawLitObjects(cWorld3D *apWorld, cRenderSettings *apSettings);
		bool BeforeTransparentDrawn(iRenderable *apObject, cCamera3D *apCamera);
		void OnTransparentDrawn(iRenderable *apObject, cCamera3D *apCamera);
		void BeginWorld(bool abNeedsDepth, bool abNeedsSize);
		bool EndWorld(bool abBloom);

		void ReleaseMesh(cRayMeshNVRHI &aMesh);
		void OnTextureDestroyed();
		/** \param alSubmission The last submission of the frame. */
		void EndFrame(uint64_t alSubmission);

	private:
		// The structs and constants are also in the shaders.

		enum eRayInstanceFlag
		{
			eRayInstanceFlag_Lit = 1,
			eRayInstanceFlag_NormalMap = 2,
			eRayInstanceFlag_Specular = 4,
			eRayInstanceFlag_SpecularMap = 8,
			eRayInstanceFlag_Metal = 16,
			// The shadow has the holes of the texture
			eRayInstanceFlag_HoleShadow = 32,
			eRayInstanceFlag_LitParticles = 64,
			// The second byte is the roughness.
			eRayInstanceFlag_RoughnessShift = 8,
			// 3 bits, one of eRayBlend
			eRayInstanceFlag_BlendShift = 16
		};

		/** How transparent objects change the picture */
		enum eRayBlend
		{
			eRayBlend_None = 0,
			eRayBlend_Add = 1,
			eRayBlend_Alpha = 2,
			eRayBlend_Mul = 3,
			eRayBlend_MulX2 = 4
		};

		/** What rays can look for */
		enum eRayMask
		{
			eRayMask_Visible = 1,
			eRayMask_StaticShadow = 2,
			eRayMask_DynamicShadow = 4,
			eRayMask_Water = 8,
			/** Can be seen in reflections */
			eRayMask_Transparent = 16,
			/** Shadows with the holes of the texture, only for direct light */
			eRayMask_HoleShadow = 32
		};

		enum eRayLightFlag
		{
			eRayLightFlag_Spot = 1,
			eRayLightFlag_Shadows = 2,
			eRayLightFlag_OnlyInSector = 4
		};

		struct cRayInstance
		{
			uint64_t mlPositions;
			uint64_t mlNormals;
			uint64_t mlTexCoords;
			uint64_t mlTangents;
			uint64_t mlIndices;
			uint32_t mlFlags;
			uint32_t mlLightList;
			uint32_t mlDiffuseMap;
			/** For lit particles the first row of their light */
			uint32_t mlNormalMap;
			uint32_t mlSpecularMap;
			/** 0xFFFFFFFF if there is none */
			uint32_t mlIlluminationMap;
			float mvAmbient[4];
			// The first rows of the matrix in the last picture
			float mvLastTransform[12];
			/** 0 if the shape has not changed since the last picture */
			uint64_t mlLastPositions;
			/** 0 if the vertices have no colors */
			uint64_t mlColors;
		};
		static_assert(sizeof(cRayInstance) == 144, "Must match RayScene.glsl");

		struct cRayMaterial
		{
			uint32_t mlFlags = 0;
			uint32_t mlDiffuseMap = 0;
			uint32_t mlNormalMap = 0;
			uint32_t mlSpecularMap = 0;
			uint32_t mlIlluminationMap = 0xFFFFFFFF;
			bool mbWater = false;
			/** Fences, gratings and chains */
			bool mbFence = false;
		};

		/** What the names of a material say. Looking for words is slow, so this is kept from frame to frame. */
		struct cMaterialNames
		{
			// To see if there is another material at the same address now
			tString msName, msPhysicsMaterial;
			bool mbWater = false;
			bool mbFence = false;
			bool mbMetal = false;
			float mfRoughness = 1;
		};

		struct cRayLight
		{
			float mvPosition[3];
			float mfRange;
			float mvColor[3];
			float mfSpecular;
			float mvDirection[3];
			float mfCosMaxAngle;
			uint32_t mlFlags;
			uint32_t mlFalloffMap;
			uint32_t mlProjectionMap;
			uint32_t mlSector;
			float mfSize;
			/** Linear, of the color */
			float mfBrightness;
			float mvPadding[2];
			// Column major
			float mvWorldToProjection[16];
		};
		static_assert(sizeof(cRayLight) == 144, "Must match RayLights.glsl");

		struct cRayCamera
		{
			float mvPosition[4];
			float mvRight[4];
			float mvUp[4];
			float mvBack[4];
			float mvProjection[4];
		};

		struct cRayConstants
		{
			cRayCamera mCamera;
			float mvView[4];
			uint32_t mvCounts[4];
			cRayCamera mLastCamera;
			uint32_t mvEffects[4];
			uint32_t mvIndirectSize[4];
			float mvLook[4];
			float mvJitter[4];
			float mvMirror[4];
			float mvChangedLights[klRayTracingChangedLights][4];
			float mvLightChanges[klRayTracingChangedLights][4];
			float mvFog[4];
			float mvBeams[4];
			uint32_t mvParticles[4];
			float mvWaterPart[4];
			float mvSky[4];
		};

		/** What is needed to see if a light got brighter or darker */
		struct cLastLight
		{
			cVector3f mvPosition;
			float mfRange;
			float mfBrightness;
		};

		/** Grows with the data */
		struct cDataBuffer
		{
			nvrhi::BufferHandle mpBuffer;
			size_t mlStride;
			const char *mpName;
		};

		struct cMemoryPage
		{
			nvrhi::HeapHandle mpHeap;
			cBlockListNVRHI mBlocks;
		};

		struct cPendingRelease
		{
			uint64_t mlSubmission;
			std::vector<nvrhi::ResourceHandle> mvResources;
			std::vector<cRayMeshNVRHI> mvMeshes;
		};

		/** The pictures for a pass, NULL is a black one. The sets are kept as long as the pictures stay the same. */
		nvrhi::IBindingSet* GetPictureSet(nvrhi::ITexture *apFirst, nvrhi::ITexture *apSecond, nvrhi::ITexture *apThird, nvrhi::ITexture *apFourth);
		cRayPassContextNVRHI GetContext(nvrhi::IDescriptorTable *apTextures);
		/** Writes the constants and makes everything readable that shaders find through addresses and arrays. */
		void PrepareShaders();
		/** The pixels that the object can cover and some around them, all if the camera is too close to it. */
		nvrhi::Rect GetScreenPart(iRenderable *apObject, cCamera3D *apCamera, int alBorder);
		/** \param aPart The pixels that the water can cover */
		void DrawWater(uint32_t alInstance, const nvrhi::Rect &aPart);
		void DrawUpscaled();
		/** What the upscaler has to know. \param abReset The last picture has nothing to do with this one. */
		cUpscalerFrame GetUpscalerFrame(bool abReset);
		/** Adds the light in the air to everything that is drawn. */
		void DrawBeams();
		void DrawSmoothEdges();
		bool DrawBloom();
		void CollectObjects(cWorld3D *apWorld, cRenderSettings *apSettings);
		/** Particles, billboards and beams */
		void CollectSprites(cWorld3D *apWorld, cRenderSettings *apSettings);
		/** \param abParticles It can get light from the lamps. */
		void AddSprite(iRenderable *apSprite, cRenderSettings *apSettings, bool abParticles);
		/** Finds the light for the particles. \param apPictures The indirect light */
		void LightParticles(const cRayPassContextNVRHI &aContext, nvrhi::IBindingSet *apPictures);
		/** Fills in where shaders find the vertices. */
		static void SetAddresses(cRayInstance &aInstance, const cRayGeometryNVRHI &aGeometry);
		void CollectLightData(cWorld3D *apWorld);
		/** Adds the list of the lights that can have a beam in the picture. */
		void CollectBeamLights(cCamera3D *apCamera);
		/** Finds the lights that got brighter or darker since the last picture. */
		void FindChangedLights();
		uint32_t SelectLights(cSubMeshEntity *apSub, const cRayMeshNVRHI &aMesh, const cMatrixf *apMatrix);
		/** \param avCenter, avHalfSize A box in the world */
		uint32_t SelectLights(iRenderable *apObject, const cVector3f &avCenter, const cVector3f &avHalfSize);
		const cRayMaterial& GetMaterial(iMaterial *apMaterial);
		const cMaterialNames& GetMaterialNames(iMaterial *apMaterial);
		bool UpdateMesh(cRayMeshNVRHI &aMesh, const cRayGeometryNVRHI &aGeometry, bool abTransparent);
		bool AllocMemory(cRayMeshNVRHI &aMesh);
		bool BuildScene();
		bool Upload(cDataBuffer &aBuffer, const void *apData, size_t alSize);
		uint32_t GetTextureNumber(iTexture *apTexture);
		uint32_t GetSamplerNumber(nvrhi::ISampler *apSampler);
		/** Sets the sky box that reflections show. */
		void SetSky(cRenderSettings *apSettings);

		cLowLevelGraphicsNVRHI *mpGraphics;

		cShaderStageNVRHI mVertexStage;
		// One for every kind of target
		cRayPassNVRHI mLitPass;
		cRayPassNVRHI mModernLitPass;
		cRayPassNVRHI mWaterPass;
		cRayPassNVRHI mParticlePass;
		nvrhi::FramebufferHandle mpParticleTarget;
		nvrhi::BindingLayoutHandle mpLayout;
		nvrhi::BindingLayoutHandle mpPictureLayout;
		nvrhi::BindingSetHandle mpBindings;
		nvrhi::BufferHandle mpConstants;

		cIndirectLightNVRHI mIndirectLight;
		cIndirectLightNVRHI mReflections;
		cModernLightNVRHI mModernLight;
		cLightBeamsNVRHI mLightBeams;
		cAntiAliasingNVRHI mAntiAliasing;
		cBloomNVRHI mBloom;
		cDlssNVRHI mDlss;
		cFsrNVRHI mFsr;
		cRayPassNVRHI mMotionPass;
		cRayPassNVRHI mReconstructionPass;
		cRayPassNVRHI mReconstructionResolvePass;
		bool mbReconstructionReady = false;
		cRayCamera mLastCamera;
		cRayConstants mConstants;
		cVector2f mvJitter;
		// What happens with the current world
		/** One of the two above, NULL without */
		cUpscalerNVRHI *mpUpscaler;
		bool mbReconstructing = false;
		bool mbAntiAliasing;
		unsigned int mlLastUpscaledFrame;
		/** DrawLitObjects has drawn the current world. */
		bool mbDrawn;
		/** There is light in the air for the current world. */
		bool mbBeams = false;
		/** The number of the instance for every water surface */
		std::unordered_map<const iRenderable*, uint32_t> m_mapWater;
		/** What is behind the water that is drawn next */
		nvrhi::TextureHandle mpWaterBackground;
		bool mbHasTransparent = false;
		/** A cube map, NULL without a sky box */
		nvrhi::TextureHandle mpSky;
		float mvSky[4] = {};

		cTextureArrayNVRHI mTextures;
		// The backend keeps them until the end.
		std::vector<nvrhi::ISampler*> mvSamplers;

		nvrhi::rt::AccelStructHandle mpScene;
		size_t mlSceneCapacity;
		cDataBuffer mInstanceBuffer;
		cDataBuffer mLightBuffer;
		cDataBuffer mLightListBuffer;

		// The current frame
		cSectorNumbers mSectors;
		tLightDefinitionVec mvLightDefinitions;
		std::vector<nvrhi::rt::InstanceDesc> mvSceneInstances;
		std::vector<cRayInstance> mvInstances;
		std::vector<cRayLight> mvLights;
		std::unordered_map<const iLight3D*, cLastLight> m_mapLastLights;
		/** The light and how much its brightness changed, the biggest changes come first. */
		std::vector<std::pair<cLastLight, float>> mvChangedLights;
		std::vector<unsigned int> mvSectorBits;
		std::vector<uint32_t> mvLightLists;
		/** Three values for every row with the light of particles: instance, first row of it and number of its vertices */
		std::vector<uint32_t> mvParticleRows;
		uint32_t mlBeamLights = 0;
		std::unordered_map<iMaterial*, cRayMaterial> m_mapMaterials;
		std::unordered_map<iMaterial*, cMaterialNames> m_mapMaterialNames;
		std::unordered_map<cSubMeshEntity*, cMatrixf> m_mapTransforms;
		std::unordered_map<cSubMeshEntity*, cMatrixf> m_mapLastTransforms;

		std::map<std::array<nvrhi::ITexture*, 4>, nvrhi::BindingSetHandle> m_mapPictureSets;

		std::vector<cMemoryPage> mvPages;
		std::vector<nvrhi::ResourceHandle> mvReleasedResources;
		std::vector<cRayMeshNVRHI> mvReleasedMeshes;
		std::deque<cPendingRelease> mvPendingReleases;

		bool mbLogged;
	};

};
#endif // HPL_RAY_TRACING_NVRHI_H
