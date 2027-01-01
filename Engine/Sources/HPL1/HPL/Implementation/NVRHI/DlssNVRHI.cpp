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
#include "Implementation/NVRHI/DlssNVRHI.h"

#include "System/LowLevelSystem.h"

#include <algorithm>
#include <string>

#ifdef WIN32
#include <windows.h>
#endif

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// INTERFACE OF THE DRIVER
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	// NGX is the part of the NVIDIA driver that runs DLSS.

	/** Values by name. The order of the functions matters. */
	class iNgxParameters
	{
	public:
		virtual void Set(const char *apName, unsigned long long alX)=0;
		virtual void Set(const char *apName, float afX)=0;
		virtual void Set(const char *apName, double afX)=0;
		virtual void Set(const char *apName, unsigned int alX)=0;
		virtual void Set(const char *apName, int alX)=0;
		virtual void Set(const char *apName, struct ID3D11Resource *apX)=0;
		virtual void Set(const char *apName, struct ID3D12Resource *apX)=0;
		virtual void Set(const char *apName, void *apX)=0;
		virtual int Get(const char *apName, unsigned long long *apX) const=0;
		virtual int Get(const char *apName, float *apX) const=0;
		virtual int Get(const char *apName, double *apX) const=0;
		virtual int Get(const char *apName, unsigned int *apX) const=0;
		virtual int Get(const char *apName, int *apX) const=0;
		virtual int Get(const char *apName, struct ID3D11Resource **apX) const=0;
		virtual int Get(const char *apName, struct ID3D12Resource **apX) const=0;
		virtual int Get(const char *apName, void **apX) const=0;
		virtual void Reset()=0;
	};

	namespace {

		const int klNgxSuccess = 1;
		const int klNgxFeatureNotFound = (int)0xBAD00004;
		const int klNgxSuperSampling = 1;
		const int klNgxRayReconstruction = 13;
		const int klNgxHDR = 1;
		const int klNgxVersion = 0x15;
		// Motion vectors have the size of the small picture.
		const int klNgxSmallMotion = 1 << 1;

		struct cNgxPicture
		{
			VkImageView mView;
			VkImage mImage;
			VkImageSubresourceRange mRange;
			VkFormat mFormat;
			unsigned int mlWidth;
			unsigned int mlHeight;
			/** 0 for a picture */
			int mlType;
			bool mbWritable;
		};

		typedef int (*tNgxInit)(const char *apProject, int alEngine, const char *apVersion, const wchar_t *apFolder,
								VkInstance aInstance, VkPhysicalDevice aPhysicalDevice, VkDevice aDevice,
								PFN_vkGetInstanceProcAddr apInstanceProc, PFN_vkGetDeviceProcAddr apDeviceProc,
								int alNgxVersion, const iNgxParameters *apParameters);
		typedef int (*tNgxGetParameters)(iNgxParameters **appParameters);
		typedef int (*tNgxDestroyParameters)(iNgxParameters *apParameters);
		typedef int (*tNgxCreate)(VkDevice aDevice, VkCommandBuffer aCommands, int alFeature, iNgxParameters *apParameters, void **appFeature);
		typedef int (*tNgxEvaluate)(VkCommandBuffer aCommands, const void *apFeature, const iNgxParameters *apParameters, void *apCallback);
		typedef int (*tNgxRelease)(void *apFeature);
		/** The driver writes a number to the second parameter, the SDK does not mention it. */
		typedef int (*tNgxShutdown)(VkDevice aDevice, int *apLeft);
		typedef int (*tNgxGetSize)(iNgxParameters *apParameters);

		tNgxInit gpNgxInit = NULL;
		tNgxGetParameters gpNgxGetParameters = NULL;
		tNgxDestroyParameters gpNgxDestroyParameters = NULL;
		tNgxCreate gpNgxCreate = NULL;
		tNgxEvaluate gpNgxEvaluate = NULL;
		tNgxRelease gpNgxRelease = NULL;
		tNgxShutdown gpNgxShutdown = NULL;

		/** The part of the driver that is installed, it stays loaded until the end. */
		bool LoadNgx()
		{
#ifdef WIN32
			wchar_t vFolder[MAX_PATH];
			DWORD lSize = sizeof(vFolder);
			if(RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\NVIDIA Corporation\\Global\\NGXCore", L"FullPath",
							RRF_RT_REG_SZ, NULL, vFolder, &lSize) != ERROR_SUCCESS) return false;
			HMODULE pLibrary = LoadLibraryExW((std::wstring(vFolder) + L"\\_nvngx.dll").c_str(), NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
			if(!pLibrary) return false;

			#define HPL_NGX_LOAD(var, type, name) var = (type)GetProcAddress(pLibrary, "NVSDK_NGX_VULKAN_" name);
			HPL_NGX_LOAD(gpNgxInit, tNgxInit, "Init_ProjectID_Ext")
			HPL_NGX_LOAD(gpNgxGetParameters, tNgxGetParameters, "GetCapabilityParameters")
			HPL_NGX_LOAD(gpNgxDestroyParameters, tNgxDestroyParameters, "DestroyParameters")
			HPL_NGX_LOAD(gpNgxCreate, tNgxCreate, "CreateFeature1")
			HPL_NGX_LOAD(gpNgxEvaluate, tNgxEvaluate, "EvaluateFeature")
			HPL_NGX_LOAD(gpNgxRelease, tNgxRelease, "ReleaseFeature")
			HPL_NGX_LOAD(gpNgxShutdown, tNgxShutdown, "Shutdown1")
			#undef HPL_NGX_LOAD
			return gpNgxInit && gpNgxGetParameters && gpNgxDestroyParameters && gpNgxCreate && gpNgxEvaluate && gpNgxRelease && gpNgxShutdown;
#else
			return false;
#endif
		}

		int GetNgxQuality(eDlssMode aMode)
		{
			switch(aMode)
			{
			case eDlssMode_Quality:				return 2;
			case eDlssMode_Balanced:			return 1;
			case eDlssMode_Performance:			return 0;
			case eDlssMode_UltraPerformance:	return 3;
			default:							return 5;
			}
		}

		cNgxPicture GetNgxPicture(nvrhi::ITexture *apTexture, bool abWritable)
		{
			const nvrhi::TextureDesc &desc = apTexture->getDesc();
			cNgxPicture picture = {};
			picture.mView = apTexture->getNativeView(nvrhi::ObjectTypes::VK_ImageView);
			picture.mImage = apTexture->getNativeObject(nvrhi::ObjectTypes::VK_Image);
			picture.mRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
			picture.mFormat = nvrhi::vulkan::convertFormat(desc.format);
			picture.mlWidth = desc.width;
			picture.mlHeight = desc.height;
			picture.mbWritable = abWritable;
			return picture;
		}
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cDlssNVRHI::cDlssNVRHI(cVulkanContext *apContext)
	{
		mpContext = apContext;
		mbLoaded = false;
		mbInitialized = false;
		mbFailed = false;
		mpParameters = NULL;
		mpFeature = NULL;
		mvScreenSize = mvSize = cVector2l(1,1);
		mMode = eDlssMode_Off;
		mlModel = 0;
	}

	cDlssNVRHI::~cDlssNVRHI()
	{
		DestroyFeature();
		if(mpParameters) gpNgxDestroyParameters(mpParameters);
		if(mbInitialized)
		{
			int lLeft = 0;
			gpNgxShutdown(mpContext->GetVkDevice(), &lLeft);
		}
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cDlssNVRHI::Prepare(nvrhi::ICommandList *apCommandList, const cVector2l &avScreenSize, eDlssMode aMode, int alModel, bool abReconstruction)
	{
		if(mbFailed || !Load()) return false;
		const bool bReconstruct = abReconstruction && !mbReconstructionFailed;
		if(mpFeature && mvScreenSize == avScreenSize && mMode == aMode && mlModel == alModel && mbReconstruction == bReconstruct) return true;

		mvScreenSize = avScreenSize;
		mMode = aMode;
		mlModel = alModel;
		mbReset = true;
		mbReconstruction = bReconstruct;
		if(mbReconstruction)
		{
			int lAvailable = 0;
			mpParameters->Get("SuperSamplingDenoising.Available", &lAvailable);
			if(lAvailable && CreateFeature(apCommandList)) return true;
			Log("DLSS Ray Reconstruction unavailable; check nvngx_dlssd.dll and driver. Using Super Resolution.\n");
			mbReconstructionFailed = true;
			mbReconstruction = false;
		}
		mbFailed = !CreateFeature(apCommandList);
		return !mbFailed;
	}

	//-----------------------------------------------------------------------

	nvrhi::ITexture* cDlssNVRHI::Draw(nvrhi::ICommandList *apCommandList, const cVector2f &avJitter, bool abReset,
									const cMatrixf *apView, const cMatrixf *apProjection)
	{
		// All resource descriptions and matrices must outlive the NGX evaluate call.
		const char *vNames[] = { "Color", "Depth", "MotionVectors", "GBuffer.Normals",
								"DLSS.Input.DiffuseAlbedo", "DLSS.Input.SpecularAlbedo", "DLSSD.SpecularHitDistance" };
		cNgxPicture vInputs[7], result = GetNgxPicture(mpResult, true);
		for(int i=0; i<(mbReconstruction ? 7 : 3); ++i)
		{
			nvrhi::ITexture *pInput = mbReconstruction ? mpReconstruction->getDesc().colorAttachments[i].texture :
				i == 0 ? mpWorld->getDesc().colorAttachments[0].texture : mpMotion->getDesc().colorAttachments[i-1].texture;
			vInputs[i] = GetNgxPicture(pInput, false);
			mpParameters->Set(vNames[i], (void*)&vInputs[i]);
			apCommandList->setTextureState(pInput, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
		}
		cMatrixf view, projection;
		if(mbReconstruction)
		{
			// NGX uses row vectors, depth 0..1 and a top-left origin. HPL uses
			// column vectors, OpenGL depth and stores the bottom scanline first.
			view = apView->GetTranspose();
			projection = apProjection->GetTranspose();
			for(int i=0; i<4; ++i)
			{
				projection.m[i][1] *= -1;
				projection.m[i][2] = 0.5f * (projection.m[i][2] + projection.m[i][3]);
			}
			mpParameters->Set("WorldToViewMatrix", (void*)view.m);
			mpParameters->Set("ViewToClipMatrix", (void*)projection.m);
			mpParameters->Set("DLSS.Pre.Exposure", 1.0f);
			mpParameters->Set("DLSS.Exposure.Scale", 1.0f);
		}
		mpParameters->Set("Output", (void*)&result);
		mpParameters->Set("Jitter.Offset.X", avJitter.x);
		mpParameters->Set("Jitter.Offset.Y", avJitter.y);
		mpParameters->Set("MV.Scale.X", 1.0f);
		mpParameters->Set("MV.Scale.Y", 1.0f);
		mpParameters->Set("Reset", abReset || mbReset ? 1 : 0);
		mbReset = false;
		mpParameters->Set("DLSS.Render.Subrect.Dimensions.Width", (unsigned int)mvSize.x);
		mpParameters->Set("DLSS.Render.Subrect.Dimensions.Height", (unsigned int)mvSize.y);

		apCommandList->setTextureState(mpResult, nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
		apCommandList->commitBarriers();
		// Ends the current pass. Also needed afterwards, because the driver binds its own things.
		apCommandList->clearState();
		const int lResult = gpNgxEvaluate(apCommandList->getNativeObject(nvrhi::ObjectTypes::VK_CommandBuffer), mpFeature, mpParameters, NULL);
		apCommandList->clearState();
		if(lResult == klNgxSuccess) return mpResult;

		if(mbReconstruction)
		{
			Error("DLSS Ray Reconstruction failed with 0x%x, switching to Super Resolution\n", lResult);
			mbReconstructionFailed = true;
			return NULL;
		}
		Error("DLSS failed with 0x%x, the game runs without it\n", lResult);
		mbFailed = true;
		return NULL;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cDlssNVRHI::Load()
	{
		if(mbLoaded) return mpParameters != NULL;
		mbLoaded = true;

		if(!mpContext->HasDlssExtensions() || !LoadNgx())
		{
			Log("  DLSS: not possible, it needs Windows and a GeForce RTX with a current driver\n");
			return false;
		}

		// NGX only writes logs there, and only if they are turned on.
		std::wstring sFolder = L".";
#ifdef WIN32
		wchar_t vTemp[MAX_PATH + 1];
		if(GetTempPathW(MAX_PATH + 1, vTemp)) sFolder = vTemp;
#endif
		int lResult = gpNgxInit("7d6a0f3c-52c1-4b8e-9a57-3f1e8c2b6d94", 0, "1.0", sFolder.c_str(), mpContext->GetVkInstance(),
								mpContext->GetVkPhysicalDevice(), mpContext->GetVkDevice(), mpContext->GetInstanceProcAddr(),
								mpContext->vkGetDeviceProcAddr, klNgxVersion, NULL);
		mbInitialized = lResult == klNgxSuccess;
		if(!mbInitialized || gpNgxGetParameters(&mpParameters) != klNgxSuccess || !mpParameters)
		{
			Log("  DLSS: not possible, the driver says 0x%x\n", lResult);
			mpParameters = NULL;
			return false;
		}

		int lAvailable = 0;
		mpParameters->Get("SuperSampling.Available", &lAvailable);
		if(lAvailable) return true;

		lResult = 0;
		mpParameters->Get("SuperSampling.FeatureInitResult", &lResult);
		if(lResult == klNgxFeatureNotFound)	Log("  DLSS: off, there is no nvngx_dlss.dll next to the game\n");
		else								Log("  DLSS: not possible, the driver says 0x%x\n", lResult);
		gpNgxDestroyParameters(mpParameters);
		mpParameters = NULL;
		return false;
	}

	//-----------------------------------------------------------------------

	bool cDlssNVRHI::CreateFeature(nvrhi::ICommandList *apCommandList)
	{
		if(mpFeature)
		{
			// The last pictures may still use it.
			mpContext->WaitIdle();
			DestroyFeature();
		}

		////////////////////////////////
		// Size of the small picture
		void *pGetSize = NULL;
		mpParameters->Get(mbReconstruction ? "DLSSDOptimalSettingsCallback" : "DLSSOptimalSettingsCallback", &pGetSize);
		mpParameters->Set("Width", (unsigned int)mvScreenSize.x);
		mpParameters->Set("Height", (unsigned int)mvScreenSize.y);
		mpParameters->Set("PerfQualityValue", GetNgxQuality(mMode));
		mpParameters->Set("RTXValue", 0);
		unsigned int lWidth = 0, lHeight = 0;
		if(pGetSize && ((tNgxGetSize)pGetSize)(mpParameters) == klNgxSuccess)
		{
			mpParameters->Get("OutWidth", &lWidth);
			mpParameters->Get("OutHeight", &lHeight);
		}
		if(lWidth == 0 || lHeight == 0)
		{
			Error("DLSS%s does not support a picture with %d x %d pixels\n", mbReconstruction ? " RR" : "", mvScreenSize.x, mvScreenSize.y);
			return false;
		}
		mvSize = cVector2l((int)lWidth, (int)lHeight);
		// Avoid releasing a newly recorded feature before submission if an
		// allocation fails and we have to fall back to Super Resolution.
		if(!CreatePictures(mpContext->GetDepthFormat())) return false;

		////////////////////////////////
		// The feature itself
		mpParameters->Set("CreationNodeMask", 1u);
		mpParameters->Set("VisibilityNodeMask", 1u);
		mpParameters->Set("Width", lWidth);
		mpParameters->Set("Height", lHeight);
		mpParameters->Set("OutWidth", (unsigned int)mvScreenSize.x);
		mpParameters->Set("OutHeight", (unsigned int)mvScreenSize.y);
		mpParameters->Set("DLSS.Feature.Create.Flags", klNgxSmallMotion | (mbReconstruction ? klNgxHDR : 0));
		mpParameters->Set("DLSS.Enable.Output.Subrects", 0);
		mpParameters->Set("DLSS.Denoise.Mode", mbReconstruction ? 1 : 0);
		if(mbReconstruction)
		{
			mpParameters->Set("DLSS.Roughness.Mode", 1u); // Packed in normals.w
			mpParameters->Set("DLSS.Use.HW.Depth", 1u);
		}
		// Ray Reconstruction has its own presets. Let NGX choose its model.
		for(const char *pMode : { "DLAA", "Quality", "Balanced", "Performance", "UltraPerformance" })
			mpParameters->Set((std::string("DLSS.Hint.Render.Preset.") + pMode).c_str(), mbReconstruction ? 0u : (unsigned int)mlModel);

		apCommandList->clearState();
		const int lResult = gpNgxCreate(mpContext->GetVkDevice(), apCommandList->getNativeObject(nvrhi::ObjectTypes::VK_CommandBuffer),
										mbReconstruction ? klNgxRayReconstruction : klNgxSuperSampling, mpParameters, &mpFeature);
		apCommandList->clearState();
		if(lResult != klNgxSuccess || !mpFeature)
		{
			Error("DLSS could not be created, the driver says 0x%x\n", lResult);
			mpFeature = NULL;
			return false;
		}
		if(mbReconstruction) Log("DLSS Ray Reconstruction: %d x %d to %d x %d\n", mvSize.x, mvSize.y, mvScreenSize.x, mvScreenSize.y);
		else Log("DLSS: %d x %d to %d x %d, model %d\n", mvSize.x, mvSize.y, mvScreenSize.x, mvScreenSize.y, mlModel);
		return true;
	}

	//-----------------------------------------------------------------------

	bool cDlssNVRHI::CreatePictures(nvrhi::Format aDepthFormat)
	{
		nvrhi::IDevice *pDevice = mpContext->GetDevice();
		nvrhi::TextureDesc desc;
		desc.width = mvSize.x;
		desc.height = mvSize.y;
		desc.isRenderTarget = true;
		desc.keepInitialState = true;
		mpWorld = mpMotion = mpReconstruction = nullptr;

		if(mbReconstruction)
		{
			using F = nvrhi::Format;
			const F vFormats[] = { F::RGBA16_FLOAT, F::R32_FLOAT, F::RG16_FLOAT, F::RGBA16_FLOAT,
									F::RGBA8_UNORM, F::RGBA8_UNORM, F::R16_FLOAT };
			nvrhi::FramebufferDesc target;
			nvrhi::TextureHandle vInputs[7];
			desc.debugName = "DLSS RR input";
			desc.initialState = nvrhi::ResourceStates::RenderTarget;
			for(int i=0; i<7; ++i)
			{
				desc.format = vFormats[i];
				vInputs[i] = pDevice->createTexture(desc);
				if(!vInputs[i]) return false;
				target.addColorAttachment(vInputs[i]);
			}
			mpReconstruction = pDevice->createFramebuffer(target);
			desc.width = mvScreenSize.x;
			desc.height = mvScreenSize.y;
			desc.format = F::RGBA16_FLOAT;
			desc.isRenderTarget = false;
			desc.isUAV = true;
			desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
			desc.debugName = "DLSS RR result";
			mpResult = pDevice->createTexture(desc);
			return mpResult && mpReconstruction;
		}

		// The same formats as for the screen, so that all pipelines fit.
		desc.format = mpContext->GetColorFormat();
		desc.initialState = nvrhi::ResourceStates::RenderTarget;
		desc.debugName = "World color";
		nvrhi::TextureHandle pColor = pDevice->createTexture(desc);
		desc.format = aDepthFormat;
		desc.isShaderResource = false;
		desc.initialState = nvrhi::ResourceStates::DepthWrite;
		desc.debugName = "World depth";
		nvrhi::TextureHandle pDepthTarget = pDevice->createTexture(desc);

		desc.isShaderResource = true;
		desc.initialState = nvrhi::ResourceStates::RenderTarget;
		desc.format = nvrhi::Format::R32_FLOAT;
		desc.debugName = "DLSS depth";
		nvrhi::TextureHandle pDepth = pDevice->createTexture(desc);
		desc.format = nvrhi::Format::RG16_FLOAT;
		desc.debugName = "DLSS motion";
		nvrhi::TextureHandle pMotion = pDevice->createTexture(desc);

		desc.width = mvScreenSize.x;
		desc.height = mvScreenSize.y;
		desc.format = mpContext->GetColorFormat();
		desc.isRenderTarget = false;
		desc.isUAV = true;
		desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
		desc.debugName = "DLSS result";
		mpResult = pDevice->createTexture(desc);
		if(!pColor || !pDepthTarget || !pDepth || !pMotion || !mpResult) return false;

		mpWorld = pDevice->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(pColor).setDepthAttachment(pDepthTarget));
		mpMotion = pDevice->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(pDepth).addColorAttachment(pMotion));
		return mpWorld && mpMotion;
	}

	//-----------------------------------------------------------------------

	void cDlssNVRHI::DestroyFeature()
	{
		if(mpFeature) gpNgxRelease(mpFeature);
		mpFeature = NULL;
	}

	//-----------------------------------------------------------------------

}
