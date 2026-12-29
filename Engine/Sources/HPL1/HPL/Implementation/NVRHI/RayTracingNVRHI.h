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

	/**
	 * The pictures with the indirect light. They have half the size of the real
	 * one. Two sets take turns, because every picture continues the last one.
	 */
	class cIndirectLightNVRHI
	{
	public:
		explicit cIndirectLightNVRHI(cLowLevelGraphicsNVRHI *apGraphics);

		bool Init(nvrhi::IBindingLayout *apSceneLayout, nvrhi::IBindingLayout *apTextureLayout, nvrhi::IShader *apVertexShader);

		/** Has to be called before the constants are written. \return false if there are no pictures */
		bool BeginFrame();
		/** Is there a last picture that the next one can continue? */
		bool HasLast() const { return mbHasLast; }
		int GetWidth() const { return mlWidth; }
		int GetHeight() const { return mlHeight; }

		static const int klFilterPasses = 3;
		void Trace(nvrhi::IBindingSet *apScene, nvrhi::IDescriptorTable *apTextures);
		void Filter(int alPass, nvrhi::IBindingSet *apScene, nvrhi::IDescriptorTable *apTextures);

		nvrhi::IBindingLayout* GetLayout(){ return mpLayout; }
		/** What the shaders need to read the finished light, also if there is none. */
		nvrhi::IBindingSet* GetResult(bool abActive){ return abActive ? mvInputs[mlCurrent][1] : mpNoInput; }

	private:
		bool CreatePictures();
		nvrhi::BindingSetHandle CreateInput(nvrhi::ITexture *apLight, nvrhi::ITexture *apSurface);
		void Draw(nvrhi::GraphicsPipelineHandle &apPipeline, nvrhi::IShader *apShader, nvrhi::IFramebuffer *apTarget,
					nvrhi::IBindingSet *apInput, nvrhi::IBindingSet *apScene, nvrhi::IDescriptorTable *apTextures);

		cLowLevelGraphicsNVRHI *mpGraphics;
		nvrhi::IBindingLayout *mpSceneLayout;
		nvrhi::IBindingLayout *mpTextureLayout;
		nvrhi::IShader *mpVertexShader;

		cShaderStageNVRHI mTraceStage;
		cShaderStageNVRHI mFilterStage;
		nvrhi::BindingLayoutHandle mpLayout;
		nvrhi::GraphicsPipelineHandle mpTracePipeline;
		nvrhi::GraphicsPipelineHandle mpFilterPipeline;

		nvrhi::FramebufferHandle mvTraced[2];
		nvrhi::FramebufferHandle mvFiltered[2];
		// The surfaces of set i with 0: its traced light, 1 and 2: the filtered light
		nvrhi::BindingSetHandle mvInputs[2][3];
		nvrhi::BindingSetHandle mpNoInput;

		int mlWidth, mlHeight;
		int mlCurrent;
		unsigned int mlLastFrame;
		bool mbHasLast;
	};

	//---------------------------------------------------

	/**
	 * Ray tracing on top of the normal renderer. In every frame it collects all
	 * objects and lights of the world, also the ones the camera does not see.
	 * The shaders are in RayScene.glsl, RayLights.glsl, RayIndirect*.* and RayLitObjects.frag.
	 */
	class cRayTracingNVRHI : public iRayTracing
	{
	public:
		explicit cRayTracingNVRHI(cLowLevelGraphicsNVRHI *apGraphics);

		bool Init();

		bool DrawLitObjects(cWorld3D *apWorld, cRenderSettings *apSettings);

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
		};
		static_assert(sizeof(cRayInstance) == 80, "Must match RayScene.glsl");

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

		void CollectObjects(cWorld3D *apWorld, cRenderSettings *apSettings);
		void CollectLightData(cWorld3D *apWorld);
		const cRayMaterial& GetMaterial(iMaterial *apMaterial);
		bool UpdateMesh(cRayMeshNVRHI &aMesh, const cRayGeometryNVRHI &aGeometry);
		bool AllocMemory(cRayMeshNVRHI &aMesh);
		bool BuildScene();
		bool Upload(cDataBuffer &aBuffer, const void *apData, size_t alSize);
		uint32_t GetTextureNumber(iTexture *apTexture);
		bool CreatePipeline(nvrhi::IFramebuffer *apFramebuffer);

		cLowLevelGraphicsNVRHI *mpGraphics;

		cShaderStageNVRHI mVertexStage;
		cShaderStageNVRHI mFragmentStage;
		nvrhi::BindingLayoutHandle mpLayout;
		nvrhi::GraphicsPipelineHandle mpPipeline;
		nvrhi::BindingSetHandle mpBindings;
		nvrhi::BufferHandle mpConstants;

		cIndirectLightNVRHI mIndirectLight;
		cRayCamera mLastCamera;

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

		std::vector<cMemoryPage> mvPages;
		std::vector<nvrhi::ResourceHandle> mvReleasedResources;
		std::vector<cRayMeshNVRHI> mvReleasedMeshes;
		std::deque<cPendingRelease> mvPendingReleases;

		bool mbLogged;
	};

};
#endif // HPL_RAY_TRACING_NVRHI_H
