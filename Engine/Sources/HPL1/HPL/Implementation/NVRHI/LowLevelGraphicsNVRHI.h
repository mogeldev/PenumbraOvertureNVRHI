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
#ifndef HPL_LOWLEVELGRAPHICS_NVRHI_H
#define HPL_LOWLEVELGRAPHICS_NVRHI_H

#include "Implementation/LowLevelGraphicsWindowSDL.h"
#include "Implementation/NVRHI/GeometryHeapNVRHI.h"
#include "Implementation/NVRHI/GpuProgramNVRHI.h"
#include "Implementation/NVRHI/RayTracingNVRHI.h"
#include "Implementation/NVRHI/VulkanContext.h"

#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace hpl {

	class cOcclusionQueryNVRHI;
	class cTextureNVRHI;
	class cVertexBufferNVRHI;

	//---------------------------------------------------

	/** Location of the vertex attributes in all vertex stages, see VertexCommon.glsl */
	enum eVertexAttributeNVRHI
	{
		eVertexAttributeNVRHI_Position,
		eVertexAttributeNVRHI_Normal,
		eVertexAttributeNVRHI_Color,
		eVertexAttributeNVRHI_TexCoord0,
		eVertexAttributeNVRHI_LastEnum = 8
	};

	/** Number of texture units in the fixed function pipeline */
	const int klFixedUnitsNVRHI = 4;

	/** The arrays that the vertices of a draw call come from. */
	struct cVertexArraysNVRHI
	{
		cGeometrySlice mvSlices[eVertexAttributeNVRHI_LastEnum];
		// Number of floats, 0 if the attribute has no array
		unsigned char mvElements[eVertexAttributeNVRHI_LastEnum] = {};
		// Bytes from one vertex to the next, 0 if the array is packed
		unsigned int mlStride = 0;

		void Set(int alAttribute, const cGeometrySlice &aSlice, int alElements)
		{
			mvSlices[alAttribute] = aSlice;
			mvElements[alAttribute] = (unsigned char)alElements;
		}
	};

	/** Column major as in OpenGL and in the shaders */
	struct cMatrixNVRHI
	{
		float m[16];
	};

	// The uniform blocks in VertexCommon.glsl and FragmentCommon.glsl
	struct cVertexStateNVRHI
	{
		cMatrixNVRHI mModelViewProj;
		cMatrixNVRHI mModelView;
		cMatrixNVRHI mvTextureMatrix[klFixedUnitsNVRHI];
		float mvClipPlane[kMaxClipPlanes][4];
		float mvCurrentColor[4];
		float mvCurrentNormal[4];
		float mvCurrentTexCoord[5][4];
		int mlAttributeMask;
		int mlClipPlaneMask;
		/** 1 + first row in the picture with the light of particles, 0 for everything else */
		int mlLightRow;
		int mlPadding;
	};

	struct cFragmentStateNVRHI
	{
		int mvTextureEnv[klFixedUnitsNVRHI][16];
		float mvTextureEnvColor[klFixedUnitsNVRHI][4];
		int mvUnitType[klFixedUnitsNVRHI];
		int mlAlphaFunc;
		int mvPadding0[3];
		float mfAlphaRef;
		/** 1 if the color follows the exposure of the modern light */
		float mfExposed;
		/** 1 if the light of the rays shines on it, see cVertexStateNVRHI::mlLightRow */
		float mfLit;
		/** The value of white in the picture, 0 if the color stays as it is */
		float mfWhiteValue;
	};

	//---------------------------------------------------

	/**
	 * Vulkan render backend on top of NVRHI. The interface still has the state
	 * model of OpenGL, so this keeps all states and looks up the pipeline that
	 * fits for every draw call.
	 */
	class cLowLevelGraphicsNVRHI : public iLowLevelGraphicsWindowSDL
	{
	public:
		/** \param abRayTracing Turn on ray tracing if the GPU has it. */
		explicit cLowLevelGraphicsNVRHI(bool abRayTracing);
		~cLowLevelGraphicsNVRHI();

		/** Checks if there is a GPU with everything this backend needs. */
		static bool IsSupported(){ return cVulkanContext::IsSupported(); }

		bool Init(	int alWidth, int alHeight, int alBpp, int alWindowMode, int alMultisampling,
					const tString& asWindowCaption);

		int GetCaps(eGraphicCaps aType);

		void SetVsyncActive(bool abX);
		void SetLowLatency(eLowLatency aMode){ mContext.SetLowLatency(aMode); }
		eLowLatency GetLowLatency(){ return mContext.GetLowLatency(); }
		void WaitForInput(){ mContext.WaitForInput(); }
		void SetLatencyMarker(eLatencyMarker aMarker){ mContext.SetLatencyMarker(aMarker); }
		void SetMultisamplingActive(bool abX){}
		int GetMultisampling(){ return mlMultisampling; }

		void SetGammaCorrection(float afX){ mfGammaCorrection = afX; }
		float GetGammaCorrection(){ return mfGammaCorrection; }

		void SetHdrOutput(bool abX, bool abSystemBrightness, float afPaperWhite, float afPeak);
		void BeginScene();
		void EndScene();

		void SetClipPlane(int alIdx, const cPlanef& aPlane);
		cPlanef GetClipPlane(int alIdx, const cPlanef& aPlane){ return mvClipPlanes[alIdx]; }
		void SetClipPlaneActive(int alIdx, bool abX);

		iTexture* CreateTexture(bool abUseMipMaps, eTextureType aType, eTextureTarget aTarget);
		iTexture* CreateTexture(const tString &asName,bool abUseMipMaps, eTextureType aType, eTextureTarget aTarget);
		iTexture* CreateTexture(iBitmap2D* apBmp,bool abUseMipMaps, eTextureType aType, eTextureTarget aTarget);
		iTexture* CreateTexture(const cVector2l& avSize,int alBpp,cColor aFillCol,
								bool abUseMipMaps, eTextureType aType, eTextureTarget aTarget);

		iGpuProgram* CreateGpuProgram(const tString& asName, eGpuProgramType aType);
		iGpuProgram* GetBuiltinFragmentProgram(eBuiltinFragmentProgram aProgram){ return NULL; }

		iRayTracing* GetRayTracing(){ return mpRayTracing.get(); }

		void SaveScreenToBMP(const tString& asFile);

		/////////// MATRIX METHODS /////////////////////////

		void PushMatrix(eMatrix aMtxType);
		void PopMatrix(eMatrix aMtxType);
		void SetIdentityMatrix(eMatrix aMtxType);
		void SetMatrix(eMatrix aMtxType, const cMatrixf& a_mtxA);
		void TranslateMatrix(eMatrix aMtxType, const cVector3f &avPos);
		void RotateMatrix(eMatrix aMtxType, const cVector3f &avRot);
		void ScaleMatrix(eMatrix aMtxType, const cVector3f &avScale);
		void SetOrthoProjection(const cVector2f& avSize, float afMin, float afMax);

		/////////// DRAWING METHODS /////////////////////////

		// OCCLUSION
		iOcclusionQuery* CreateOcclusionQuery();
		void DestroyOcclusionQuery(iOcclusionQuery *apQuery);

		// CLEARING THE FRAMEBUFFER
		void ClearScreen();
		void SetClearColor(const cColor& aCol){ mClearColor = aCol; }
		void SetClearDepth(float afDepth){ mfClearDepth = afDepth; }
		void SetClearStencil(int alVal){ mlClearStencil = alVal; }
		void SetClearColorActive(bool abX){ mbClearColor = abX; }
		void SetClearDepthActive(bool abX){ mbClearDepth = abX; }
		void SetClearStencilActive(bool abX){ mbClearStencil = abX; }

		void SetColorWriteActive(bool abR,bool abG,bool abB,bool abA);
		void SetDepthWriteActive(bool abX){ mState.mbDepthWrite = abX; }

		void SetCullActive(bool abX){ mState.mbCull = abX; }
		void SetCullMode(eCullMode aMode){ mState.mbFrontIsCCW = aMode == eCullMode_Clockwise; }

		//DEPTH
		void SetDepthTestActive(bool abX){ mState.mbDepthTest = abX; }
		void SetDepthTestFunc(eDepthTestFunc aFunc){ mState.mlDepthFunc = (unsigned char)aFunc; }

		//ALPHA
		void SetAlphaTestActive(bool abX){ mState.mbAlphaTest = abX; }
		void SetAlphaTestFunc(eAlphaTestFunc aFunc,float afRef);

		//STENCIL
		void SetStencilActive(bool abX){ mState.mbStencil = abX; }
		void SetStencil(eStencilFunc aFunc,int alRef, unsigned int aMask,
				eStencilOp aFailOp,eStencilOp aZFailOp,eStencilOp aZPassOp);
		void SetStencilTwoSide(eStencilFunc aFrontFunc,eStencilFunc aBackFunc,
				int alRef, unsigned int aMask,
				eStencilOp aFrontFailOp,eStencilOp aFrontZFailOp,eStencilOp aFrontZPassOp,
				eStencilOp aBackFailOp,eStencilOp aBackZFailOp,eStencilOp aBackZPassOp);
		void SetStencilTwoSide(bool abX);

		//SCISSOR
		void SetScissorActive(bool abX){ mbScissor = abX; }
		void SetScissorRect(const cRect2l &aRect);

		//BLENDING
		void SetBlendActive(bool abX){ mState.mbBlend = abX; }
		void SetBlendFunc(eBlendFunc aSrcFactor, eBlendFunc aDestFactor);
		void SetBlendFuncSeparate(eBlendFunc aSrcFactorColor, eBlendFunc aDestFactorColor,
			eBlendFunc aSrcFactorAlpha, eBlendFunc aDestFactorAlpha);

		// TEXTURE
		void SetTexture(unsigned int alUnit,iTexture* apTex);
		void SetActiveTextureUnit(unsigned int alUnit){ mlActiveUnit = alUnit; }
		void SetTextureEnv(eTextureParam aParam, int alVal);
		void SetTextureConstantColor(const cColor &aColor);

		void SetColor(const cColor &aColor);

		// POLYGONS
		iVertexBuffer* CreateVertexBuffer(tVertexFlag aFlags, eVertexBufferDrawType aDrawType,
										eVertexBufferUsageType aUsageType,
										int alReserveVtxSize=0,int alReserveIdxSize=0);

		void DrawRect(const cVector2f &avPos,const cVector2f &avSize,float afZ);

		void DrawTri(const tVertexVec &avVtx);
		void DrawTri(const cVertex* avVtx);

		void DrawQuad(const tVertexVec &avVtx);
		void DrawQuad(const tVertexVec &avVtx, const cColor aCol);
		void DrawQuad(const tVertexVec &avVtx,const float afZ);
		void DrawQuad(const tVertexVec &avVtx,const float afZ,const cColor &aCol);
		void DrawQuadMultiTex(const tVertexVec &avVtx,const tVector3fVec &avExtraUvs);

		void AddVertexToBatch(const cVertex *apVtx);
		void AddVertexToBatch(const cVertex *apVtx, const cVector3f* avTransform);
		void AddVertexToBatch(const cVertex *apVtx, const cMatrixf* aMtx){}
		void AddVertexToBatch_Size2D(const cVertex *apVtx, const cVector3f* avTransform,
										const cColor* apCol,const float& mfW, const float& mfH);
		void AddVertexToBatch_Raw(	const cVector3f& avPos, const cColor &aColor,
									const cVector3f& avTex);

		// The OpenGL backend never got to use the extra coordinates either.
		void AddTexCoordToBatch(unsigned int alUnit,const cVector3f *apCoord){}
		void SetBatchTextureUnitActive(unsigned int alUnit,bool abActive){}

		void AddIndexToBatch(int alIndex){ mvBatchIndices.push_back(alIndex); }

		void FlushTriBatch(tVtxBatchFlag aTypeFlags, bool abAutoClear=true);
		void FlushQuadBatch(tVtxBatchFlag aTypeFlags, bool abAutoClear=true);
		void ClearBatch();

		//PRIMITIVES
		void DrawLine(const cVector3f& avBegin, const cVector3f& avEnd, cColor aCol);
		void DrawBoxMaxMin(const cVector3f& avMax, const cVector3f& avMin, cColor aCol);
		void DrawSphere(const cVector3f& avPos, float afRadius, cColor aCol);

		void DrawLine2D(const cVector2f& avBegin, const cVector2f& avEnd, float afZ, cColor aCol);
		void DrawLineRect2D(const cRect2f& aRect, float afZ, cColor aCol);
		void DrawLineCircle2D(const cVector2f& avCenter, float afRadius, float afZ, cColor aCol){}

		void DrawFilledRect2D(const cRect2f& aRect, float afZ, cColor aCol);

		//FRAMEBUFFER
		void CopyContextToTexure(iTexture* apTex, const cVector2l &avPos,
			const cVector2l &avSize, const cVector2l &avTexOffset=0);
		void SetRenderTarget(iTexture* pTex);
		bool RenderTargetHasZBuffer(){ return true; }
		void FlushRenderTarget(){}

		void FlushRendering(){ Submit(); }
		void SwapBuffers();

		///// NVRHI Specific ////////////////////////////

		nvrhi::IDevice* GetDevice(){ return mContext.GetDevice(); }
		nvrhi::ICommandList* GetCommandList(){ return mpCommandList; }
		cGeometryHeapNVRHI* GetGeometryHeap(){ return mpGeometryHeap.get(); }
		cVulkanContext* GetContext(){ return &mContext; }
		cRayTracingNVRHI* GetRayTracingNVRHI(){ return mpRayTracing.get(); }
		nvrhi::IFramebuffer* GetFramebuffer(){ return mpFramebuffer; }
		nvrhi::ITexture* GetBlackTexture(){ return mpBlackTexture; }
		nvrhi::ITexture* GetBlackCube(){ return mpBlackCube; }
		/** The rendered picture with one sample per pixel. */
		nvrhi::ITexture* GetFinishedPicture();
		/**
		 * Everything is drawn there until it is set to NULL, and the screen seems to have its size.
		 * It needs the same formats and one sample per pixel.
		 */
		void SetWorldTarget(nvrhi::IFramebuffer *apTarget);
		bool IsMultisampled() const { return mlMultisampling > 0; }
		/** Moves everything that is drawn, in parts of a pixel */
		void SetJitter(const cVector2f &avX){ mvJitter = avX; }
		/** Everything drawn from now on follows this exposure, a picture with one pixel. NULL turns it off. */
		void SetExposure(nvrhi::ITexture *apExposure);
		/** The light for every corner of the lit particles, the ray tracing copies it in here. */
		nvrhi::ITexture* GetParticleLight(){ return mpParticleLight; }

		/** Never 0 */
		unsigned int GetFrame() const { return mlFrame; }

		/** Has to be called after data was added to the command list, so that not too much piles up. */
		void OnUpload(size_t alSize);
		/** Has to be called after a texture was written. Shaders that find it in an array need to know. */
		void OnTextureChanged(nvrhi::ITexture *apTexture){ if(mpRayTracing) mvChangedTextures.push_back(apTexture); }
		/** Makes all textures readable that the open command list has written. */
		void PrepareChangedTextures();

		nvrhi::ISampler* GetCachedSampler(const nvrhi::SamplerDesc &aDesc);
		void OnTextureDestroyed(iTexture *apTexture);

		static void QuadsToTriangles(const unsigned int *apIndices, int alCount, tUIntVec &avDest);

		void BindVertexArrays(cVertexBufferNVRHI *apBuffer, const cVertexArraysNVRHI &aArrays);
		/** The buffer stays bound but its data on the GPU is somewhere else now. */
		void OnVertexBufferChanged(cVertexBufferNVRHI *apBuffer);
		void OnVertexBufferDestroyed(cVertexBufferNVRHI *apBuffer);
		void DrawBoundArrays(eVertexBufferDrawType aType, const unsigned int *apIndices, int alCount);
		void DrawBoundArrays(nvrhi::PrimitiveType aType, const cGeometrySlice &aIndices, int alCount);

		void OnProgramCreated(cGpuProgramNVRHI *apProgram);
		void OnProgramDestroyed(cGpuProgramNVRHI *apProgram);
		void BindProgram(cGpuProgramNVRHI *apProgram);
		void UnBindProgram(cGpuProgramNVRHI *apProgram);
		bool IsProgramActive(cGpuProgramNVRHI *apProgram);
		cGpuProgramNVRHI* GetOtherActiveProgram(cGpuProgramNVRHI *apProgram);
		void ApplyProgramTextures(cGpuProgramNVRHI *apProgram);
		void BindTextureForProgram(int alUnit, iTexture *apTexture);
		void GetStateMatrix(eGpuProgramMatrix aType, eGpuProgramMatrixOp aOp, float *apDest);

		void BeginQuery(VkQueryPool aPool, uint32_t alIndex);
		void EndQuery(VkQueryPool aPool, uint32_t alIndex);
		/** Changes with every submit */
		uint64_t GetCommandListId() const { return mlCommandListId; }

		/** Sends all recorded commands to the GPU. \return The id of the submission. */
		uint64_t Submit();

	protected:
		bool OnWindowModeChanged();
		void OnDrawableResized();

	private:
		void SaveStagingToBMP(nvrhi::IStagingTexture *apStaging, const nvrhi::TextureDesc &aDesc, const tString& asFile);

		/** Copies of the finished pictures of a burst capture, read after its last one */
		std::vector<std::pair<int, nvrhi::StagingTextureHandle>> mvBurstPictures;

		enum eConstantBuffer
		{
			eConstantBuffer_VertexUniforms,
			eConstantBuffer_FragmentUniforms,
			eConstantBuffer_VertexState,
			eConstantBuffer_FragmentState,
			eConstantBuffer_LastEnum
		};

		struct cStencilFace
		{
			unsigned char mlFunc, mlFail, mlDepthFail, mlPass;
		};

		/** All states that need their own pipeline. Is compared as raw memory. */
		struct cPipelineState
		{
			bool mbBlend;
			unsigned char mlSrcColor, mlDestColor, mlSrcAlpha, mlDestAlpha;
			unsigned char mlColorMask;
			bool mbDepthTest, mbDepthWrite;
			unsigned char mlDepthFunc;
			bool mbAlphaTest;
			bool mbCull, mbFrontIsCCW;
			bool mbStencil;
			unsigned char mlStencilMask;
			cStencilFace mvStencil[2];
			unsigned char mlPrimitive;
			unsigned char mlPadding;
			unsigned int mlVertexLayout;
			nvrhi::IShader *mpVertexShader;
			nvrhi::IShader *mpFragmentShader;
		};

		struct cBindingKey
		{
			nvrhi::ITexture *mvFlat[MAX_TEXTUREUNITS];
			nvrhi::ITexture *mvCube[MAX_TEXTUREUNITS];
			// Only the fixed function pipeline uses 3D textures.
			nvrhi::ITexture *mvVolume[klFixedUnitsNVRHI];
			nvrhi::ISampler *mvSamplers[MAX_TEXTUREUNITS];
		};

		template<class T> struct cMemoryHash
		{
			size_t operator()(const T &aX) const
			{
				static_assert(sizeof(T) % 8 == 0, "Is read in blocks of 8 bytes");
				uint64_t lHash = 14695981039346656037ull;
				for(size_t i=0; i<sizeof(T); i+=8)
				{
					uint64_t lBlock;
					memcpy(&lBlock, reinterpret_cast<const unsigned char*>(&aX) + i, 8);
					lHash = (lHash ^ lBlock) * 1099511628211ull;
					lHash ^= lHash >> 32;
				}
				return (size_t)lHash;
			}
		};
		template<class T> struct cMemoryEqual
		{
			bool operator()(const T &aA, const T &aB) const { return memcmp(&aA, &aB, sizeof(T)) == 0; }
		};

		struct cCachedBindingSet
		{
			nvrhi::BindingSetHandle mpSet;
			unsigned int mlLastFrame;
		};

		struct cTextureUnit
		{
			// Every target has its own binding, only one of them is used by the
			// fixed function pipeline.
			cTextureNVRHI *mvBound[eTextureTarget_LastEnum];
			eTextureTarget mEnabled;
			iTexture *mpCurrent;
			std::vector<cMatrixNVRHI> mvMatrixStack;
		};

		bool CreateSharedResources();
		bool CreateRenderTargets();
		void OpenCommandList();

		void WriteConstants(eConstantBuffer aBuffer, const void *apData);
		void ActivatePrograms();
		std::vector<cMatrixNVRHI>& GetMatrixStack(eMatrix aType);
		void MultiplyMatrix(eMatrix aType, const cMatrixNVRHI &aMtx);

		nvrhi::IInputLayout* GetInputLayout(const cVertexArraysNVRHI &aArrays, unsigned int &alKey);
		nvrhi::IGraphicsPipeline* GetPipeline(const cPipelineState &aState);
		nvrhi::IBindingSet* GetBindingSet(const cShaderStageNVRHI *apFragmentStage);

		/** Sets up everything for a draw call with the current state. */
		bool PrepareDraw(nvrhi::PrimitiveType aType, const cVertexArraysNVRHI &aArrays, const cGeometrySlice *apIndices);

		/** Draws vertices in the layout of the batch, see klBatchStride. */
		void DrawVertices(nvrhi::PrimitiveType aType, const float *apVertices, int alCount, tVtxBatchFlag aFlags);
		/** Clears a part of the color channels, there is no Vulkan command for that. */
		void DrawClearColor();
		void DrawVertices(nvrhi::PrimitiveType aType, const cVertex *apVertices, int alCount);
		void DrawLines(nvrhi::PrimitiveType aType, const std::vector<cVector3f> &avPoints, const cColor &aCol);
		void FlushBatch(tVtxBatchFlag aFlags, bool abQuads, bool abAutoClear);
		void AddBatchVertex(const cVector3f &avPos, const cColor &aCol, const cVector3f &avTex, const cVector3f &avNormal);

		bool CreatePresentPipeline(nvrhi::IFramebuffer *apFramebuffer);
		/** Makes the bright parts of the finished world brighter than white. */
		bool ExpandPicture();
		/** Makes everything again that depends on the format of the picture, if it is not the old one any more. */
		void UpdateColorFormat(nvrhi::Format aOldFormat);
		void SetHdrBrightness(float afPaperWhite, float afPeak);
		/** Takes the brightness from the system. It changes with the screen and with the settings of the system. */
		void UpdateSystemBrightness();

		cVulkanContext mContext;
		nvrhi::CommandListHandle mpCommandList;
		uint64_t mlCommandListId;
		std::deque<uint64_t> mvSubmissions;
		/** Measures the open command list, NULL if nobody wants to know */
		nvrhi::TimerQueryHandle mpTimer;
		std::deque<nvrhi::TimerQueryHandle> mvSubmittedTimers;
		std::vector<nvrhi::TimerQueryHandle> mvFreeTimers;
		std::unique_ptr<cGeometryHeapNVRHI> mpGeometryHeap;
		/** NULL if it is off or not possible */
		std::unique_ptr<cRayTracingNVRHI> mpRayTracing;

		unsigned int mlFrame;
		size_t mlPendingUpload;
		std::vector<nvrhi::TextureHandle> mvChangedTextures;
		bool mbQueryActive;
		bool mbVsync;
		int mlMultisampling;
		float mfGammaCorrection;
		cVector2f mvJitter;

		// Render targets
		nvrhi::TextureHandle mpColorTarget;
		nvrhi::TextureHandle mpDepthTarget;
		nvrhi::TextureHandle mpResolvedColor;
		nvrhi::FramebufferHandle mpFramebuffer;
		/** The real ones while there is a world target */
		nvrhi::FramebufferHandle mpScreenFramebuffer;
		cVector2l mvRealScreenSize;

		// Shared resources
		nvrhi::BindingLayoutHandle mpBindingLayout;
		nvrhi::BufferHandle mvConstantBuffers[eConstantBuffer_LastEnum];
		int mlDrawsInCommandList;
		nvrhi::BufferHandle mpNullVertices;
		cGeometrySlice mNullSlice;
		nvrhi::TextureHandle mpBlackTexture;
		nvrhi::TextureHandle mpBlackCube;
		nvrhi::TextureHandle mpBlackVolume;
		/** A copy, so that the binding sets stay the same in every frame */
		nvrhi::TextureHandle mpExposure;
		bool mbExposed = false;
		nvrhi::TextureHandle mpParticleLight;
		nvrhi::SamplerHandle mpDefaultSampler;
		cShaderStageNVRHI mFixedVertexStage;
		cShaderStageNVRHI mFixedFragmentStage;

		// Present pass
		cShaderStageNVRHI mPresentVertexStage;
		cShaderStageNVRHI mPresentFragmentStage;
		nvrhi::BindingLayoutHandle mpPresentLayout;
		nvrhi::BufferHandle mpPresentConstants;
		nvrhi::SamplerHandle mpPresentSampler;
		nvrhi::BindingSetHandle mpPresentBindings;
		nvrhi::GraphicsPipelineHandle mpPresentPipeline;
		nvrhi::Format mPresentFormat;

		// HDR
		float mfPaperWhite = 200.0f;
		float mfPeak = 1000.0f;
		bool mbSystemBrightness = false;
		/** A world is drawn and EndScene did not happen yet. */
		bool mbSceneOpen = false;
		/** The value of white in the picture. It is smaller than 1 if there is something brighter than white. */
		float mfWhiteValue = 1.0f;
		cShaderStageNVRHI mExpandStage;
		nvrhi::TextureHandle mpExpandInput;
		nvrhi::BindingSetHandle mpExpandBindings;
		nvrhi::GraphicsPipelineHandle mpExpandPipeline;

		// Caches
		std::unordered_map<cPipelineState, nvrhi::GraphicsPipelineHandle,
							cMemoryHash<cPipelineState>, cMemoryEqual<cPipelineState> > m_mapPipelines;
		std::unordered_map<cBindingKey, cCachedBindingSet,
							cMemoryHash<cBindingKey>, cMemoryEqual<cBindingKey> > m_mapBindingSets;
		// Most draw calls use the same as the one before.
		cPipelineState mLastPipelineState;
		nvrhi::IGraphicsPipeline *mpLastPipeline;
		cBindingKey mLastBindingKey;
		nvrhi::IBindingSet *mpLastBindingSet;
		std::unordered_map<unsigned int, nvrhi::InputLayoutHandle> m_mapInputLayouts;
		std::map<std::vector<float>, nvrhi::SamplerHandle> m_mapSamplers;

		// State
		cPipelineState mState;
		int mlStencilRef;
		bool mbScissor;
		nvrhi::Rect mScissorRect;

		cColor mClearColor;
		float mfClearDepth;
		int mlClearStencil;
		bool mbClearColor, mbClearDepth, mbClearStencil;

		cVertexStateNVRHI mVertexState;
		cVertexStateNVRHI mWrittenVertexState;
		cFragmentStateNVRHI mFragmentState;
		cFragmentStateNVRHI mWrittenFragmentState;
		// Constant buffers have no data in a new command list.
		bool mbConstantsLost;
		const cGpuProgramNVRHI *mvWrittenPrograms[2];

		std::vector<cMatrixNVRHI> mvModelView;
		std::vector<cMatrixNVRHI> mvProjection;

		cPlanef mvClipPlanes[kMaxClipPlanes];

		unsigned int mlActiveUnit;
		cTextureUnit mvUnits[MAX_TEXTUREUNITS];

		cGpuProgramNVRHI *mpVertexProgram;
		cGpuProgramNVRHI *mpFragmentProgram;
		std::set<cGpuProgramNVRHI*> m_setPrograms;

		cVertexArraysNVRHI mBoundArrays;
		cVertexBufferNVRHI *mpBoundBuffer;
		bool mbBoundArraysOutdated;

		// Batch
		tFloatVec mvBatchVertices;
		tUIntVec mvBatchIndices;
		tUIntVec mvTempIndices;
	};

};
#endif // HPL_LOWLEVELGRAPHICS_NVRHI_H
