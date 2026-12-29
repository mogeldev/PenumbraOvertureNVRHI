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
#include "Implementation/NVRHI/GeometryHeapNVRHI.h"
#include "Implementation/NVRHI/GpuProgramNVRHI.h"

#include <nvrhi/nvrhi.h>

#include <deque>
#include <unordered_map>
#include <vector>

namespace hpl {

	class cLowLevelGraphicsNVRHI;
	class cSubMeshEntity;
	class iMaterial;

	//---------------------------------------------------

	/** The triangles of a vertex buffer in the form that rays need */
	struct cRayMeshNVRHI
	{
		nvrhi::rt::AccelStructHandle mpAccelStruct;
		int mlVertexNum = 0;
		int mlIndexNum = 0;
		/** The positions or indices changed since the last build. */
		bool mbOutdated = true;

		// Place in the memory of the acceleration structures
		int mlPage = -1;
		uint64_t mlOffset = 0;
		uint64_t mlSize = 0;
	};

	/** Where shaders find the vertices of a mesh, only valid during the current frame */
	struct cRayGeometryNVRHI
	{
		cGeometrySlice mPositions;
		cGeometrySlice mNormals;
		cGeometrySlice mTexCoords;
		/** Not valid if the mesh has no tangents */
		cGeometrySlice mTangents;
		cGeometrySlice mIndices;
		int mlVertexNum = 0;
		int mlIndexNum = 0;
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
		 * \param apPictures The two pictures that the shader reads
		 * \param abKeepAlpha Some materials use the alpha channel of the real picture later.
		 */
		bool Draw(const cRayPassContextNVRHI &aContext, nvrhi::IFramebuffer *apTarget, nvrhi::IBindingSet *apPictures,
					bool abKeepAlpha=false);

	private:
		cShaderStageNVRHI mStage;
		nvrhi::GraphicsPipelineHandle mpPipeline;
	};

	//---------------------------------------------------

	/**
	 * The pictures with the indirect light. They have half the size of the real
	 * one. Two sets take turns, because every picture continues the last one.
	 */
	class cIndirectLightNVRHI
	{
	public:
		cIndirectLightNVRHI();

		bool Init(nvrhi::IDevice *apDevice);

		/** Has to be called before the constants are written. \return false if there are no pictures */
		bool BeginFrame(const cRayPassContextNVRHI &aContext, const cVector2f &avScreenSize, unsigned int alFrame);
		/** Is there a last picture that the next one can continue? */
		bool HasLast() const { return mbHasLast; }
		int GetWidth() const { return mlWidth; }
		int GetHeight() const { return mlHeight; }

		static const int klFilterPasses = 3;
		void Trace(const cRayPassContextNVRHI &aContext);
		void Filter(const cRayPassContextNVRHI &aContext, int alPass);

		/** What the shaders need to read the finished light */
		nvrhi::IBindingSet* GetResult(){ return mvInputs[mlCurrent][1]; }

	private:
		bool CreatePictures(const cRayPassContextNVRHI &aContext);

		cRayPassNVRHI mTracePass;
		cRayPassNVRHI mFilterPass;

		nvrhi::FramebufferHandle mvTraced[2];
		nvrhi::FramebufferHandle mvFiltered[2];
		// The surfaces of set i with 0: its traced light, 1 and 2: the filtered light
		nvrhi::BindingSetHandle mvInputs[2][3];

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
	 * Ray tracing on top of the normal renderer. In every frame it collects all
	 * objects and lights of the world, also the ones the camera does not see.
	 * The shaders are in RayScene.glsl, RayLights.glsl and the other files with Ray in their name.
	 */
	class cRayTracingNVRHI : public iRayTracing
	{
	public:
		explicit cRayTracingNVRHI(cLowLevelGraphicsNVRHI *apGraphics);

		bool Init();

		bool DrawLitObjects(cWorld3D *apWorld, cRenderSettings *apSettings);
		void BeginWorld();
		void EndWorld();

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
			eRayInstanceFlag_SpecularMap = 8
		};

		/** What rays can look for */
		enum eRayMask
		{
			eRayMask_Visible = 1,
			eRayMask_StaticShadow = 2,
			eRayMask_DynamicShadow = 4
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
			uint32_t mlSectorWord;
			uint32_t mlDiffuseMap;
			uint32_t mlNormalMap;
			uint32_t mlSpecularMap;
			uint32_t mlPadding;
			float mvAmbient[4];
			// The first rows of the matrix in the last picture
			float mvLastTransform[12];
		};
		static_assert(sizeof(cRayInstance) == 128, "Must match RayScene.glsl");

		struct cRayMaterial
		{
			uint32_t mlFlags = 0;
			uint32_t mlDiffuseMap = 0;
			uint32_t mlNormalMap = 0;
			uint32_t mlSpecularMap = 0;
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
			float mvPadding[3];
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

		cRayPassContextNVRHI GetContext(nvrhi::IDescriptorTable *apTextures);
		/** Writes the constants and makes everything readable that shaders find through addresses and arrays. */
		void PrepareShaders();
		void CollectObjects(cWorld3D *apWorld, cRenderSettings *apSettings);
		void CollectLightData(cWorld3D *apWorld);
		const cRayMaterial& GetMaterial(iMaterial *apMaterial);
		bool UpdateMesh(cRayMeshNVRHI &aMesh, const cRayGeometryNVRHI &aGeometry);
		bool AllocMemory(cRayMeshNVRHI &aMesh);
		bool BuildScene();
		bool Upload(cDataBuffer &aBuffer, const void *apData, size_t alSize);
		uint32_t GetTextureNumber(iTexture *apTexture);

		cLowLevelGraphicsNVRHI *mpGraphics;

		cShaderStageNVRHI mVertexStage;
		// One for every kind of target
		cRayPassNVRHI mLitPass;
		cRayPassNVRHI mModernLitPass;
		nvrhi::BindingLayoutHandle mpLayout;
		nvrhi::BindingLayoutHandle mpPictureLayout;
		nvrhi::BindingSetHandle mpBindings;
		nvrhi::BindingSetHandle mpNoPictures;
		nvrhi::BufferHandle mpConstants;

		cIndirectLightNVRHI mIndirectLight;
		cModernLightNVRHI mModernLight;
		cAntiAliasingNVRHI mAntiAliasing;
		cRayCamera mLastCamera;
		cRayConstants mConstants;
		cVector2f mvJitter;
		/** DrawLitObjects has drawn the current world. */
		bool mbDrawn;

		cTextureArrayNVRHI mTextures;
		// The backend keeps them until the end.
		std::vector<nvrhi::ISampler*> mvSamplers;

		nvrhi::rt::AccelStructHandle mpScene;
		size_t mlSceneCapacity;
		cDataBuffer mInstanceBuffer;
		cDataBuffer mLightBuffer;
		cDataBuffer mSectorBuffer;

		// The current frame
		cSectorNumbers mSectors;
		tLightDefinitionVec mvLightDefinitions;
		std::vector<nvrhi::rt::InstanceDesc> mvSceneInstances;
		std::vector<cRayInstance> mvInstances;
		std::vector<cRayLight> mvLights;
		std::vector<unsigned int> mvSectorBits;
		std::unordered_map<iMaterial*, cRayMaterial> m_mapMaterials;
		std::unordered_map<cSubMeshEntity*, cMatrixf> m_mapTransforms;
		std::unordered_map<cSubMeshEntity*, cMatrixf> m_mapLastTransforms;

		std::vector<cMemoryPage> mvPages;
		std::vector<nvrhi::ResourceHandle> mvReleasedResources;
		std::vector<cRayMeshNVRHI> mvReleasedMeshes;
		std::deque<cPendingRelease> mvPendingReleases;

		bool mbLogged;
	};

};
#endif // HPL_RAY_TRACING_NVRHI_H
