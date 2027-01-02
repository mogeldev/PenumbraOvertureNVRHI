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
#include "Implementation/NVRHI/FsrNVRHI.h"

#include "System/LowLevelSystem.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>

#ifdef WIN32
#include <windows.h>
#endif

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// INTERFACE OF THE FILES
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	// The names are the ones of the FSR SDK, without the prefix. The order of the values matters.

	namespace {

		const int klFsrSuccess = 0;

		// Kinds of structures
		const uint64_t klFsrQueryVersions = 4;
		const uint64_t klFsrQueryUsedVersion = 6;
		const uint64_t klFsrCreateUpscale = 0x00010000;
		const uint64_t klFsrDrawUpscale = 0x00010001;
		const uint64_t klFsrCreateUpscaleVersion = 0x0001000b;
		const uint64_t klFsrCreateVulkan = 0x01000003;

		/** 4.1.2, the version of the interface below */
		const uint32_t klFsrInterface = (4u << 22) | (1u << 12) | 2u;

		// Options for the whole time
		const uint32_t klFsrAutoExposure = 1 << 5;
		const uint32_t klFsrCheck = 1 << 7;
		const uint32_t klFsrDisplayColors = 1 << 8;
		// Options for one picture
		const uint32_t klFsrColorsAreSrgb = 1 << 1;

		const uint32_t klFsrTexture2D = 2;
		const uint32_t klFsrUsageWrite = 1 << 1;
		const uint32_t klFsrStateWrite = 1 << 1;
		const uint32_t klFsrStateRead = 1 << 2;

		struct cFsrHeader
		{
			uint64_t mlType = 0;
			cFsrHeader *mpNext = nullptr;
		};

		struct cFsrSize { uint32_t mlWidth = 0, mlHeight = 0; };
		struct cFsrVector { float mfX = 0, mfY = 0; };

		struct cFsrDevice
		{
			VkDevice mDevice = VK_NULL_HANDLE;
			VkPhysicalDevice mPhysicalDevice = VK_NULL_HANDLE;
			PFN_vkGetDeviceProcAddr mpGetProc = nullptr;
		};

		struct cFsrCreateVulkan
		{
			cFsrHeader mHeader;
			cFsrDevice mDevice;
		};

		typedef void (*tFsrMessage)(uint32_t alType, const wchar_t *apText);

		struct cFsrCreateUpscale
		{
			cFsrHeader mHeader;
			uint32_t mlFlags = 0;
			cFsrSize mMaxSize;
			cFsrSize mMaxScreenSize;
			tFsrMessage mpMessage = nullptr;
		};

		struct cFsrCreateUpscaleVersion
		{
			cFsrHeader mHeader;
			uint32_t mlVersion = klFsrInterface;
		};

		struct cFsrPicture
		{
			void *mpImage = nullptr;
			uint32_t mlType = 0;
			uint32_t mlFormat = 0;
			uint32_t mlWidth = 0;
			uint32_t mlHeight = 0;
			uint32_t mlDepth = 0;
			uint32_t mlMips = 0;
			uint32_t mlFlags = 0;
			uint32_t mlUsage = 0;
			uint32_t mlState = 0;
		};

		struct cFsrDrawUpscale
		{
			cFsrHeader mHeader;
			void *mpCommands = nullptr;
			cFsrPicture mColor;
			cFsrPicture mDepth;
			cFsrPicture mMotion;
			cFsrPicture mExposure;
			cFsrPicture mReactive;
			cFsrPicture mTransparent;
			cFsrPicture mResult;
			cFsrVector mJitter;
			cFsrVector mMotionScale;
			cFsrSize mSize;
			cFsrSize mScreenSize;
			bool mbSharpen = false;
			float mfSharpness = 0;
			/** Milliseconds */
			float mfFrameTime = 0;
			float mfPreExposure = 1;
			bool mbReset = false;
			float mfNear = 0;
			float mfFar = 0;
			float mfFov = 0;
			float mfMeters = 1;
			uint32_t mlFlags = 0;
		};

		struct cFsrQueryVersions
		{
			cFsrHeader mHeader;
			uint64_t mlCreateType = 0;
			void *mpDevice = nullptr;
			uint64_t *mpCount = nullptr;
			uint64_t *mpIds = nullptr;
			const char **mpNames = nullptr;
		};

		struct cFsrQueryUsedVersion
		{
			cFsrHeader mHeader;
			uint64_t mlId = 0;
			const char *mpName = nullptr;
		};

		static_assert(sizeof(void*) != 8 || (sizeof(cFsrPicture) == 48 && sizeof(cFsrDrawUpscale) == 432 && sizeof(cFsrCreateUpscale) == 48 &&
						sizeof(cFsrCreateVulkan) == 40 && sizeof(cFsrQueryVersions) == 56), "Not the layout of the FSR SDK");

		typedef uint32_t (*tFsrCreate)(void **appContext, cFsrHeader *apDesc, const void *apMemory);
		typedef uint32_t (*tFsrDestroy)(void **appContext, const void *apMemory);
		typedef uint32_t (*tFsrQuery)(void **appContext, cFsrHeader *apDesc);
		typedef uint32_t (*tFsrDraw)(void **appContext, const cFsrHeader *apDesc);

		tFsrCreate gpFsrCreate = NULL;
		tFsrDestroy gpFsrDestroy = NULL;
		tFsrQuery gpFsrQuery = NULL;
		tFsrDraw gpFsrDraw = NULL;

		/** The files stay loaded until the end. */
		bool LoadFsr()
		{
#ifdef WIN32
			// Only from the folder of the game and the system
			HMODULE pLibrary = LoadLibraryExW(L"amd_fidelityfx_loader_vk.dll", NULL, LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
			if(!pLibrary) return false;
			gpFsrCreate = (tFsrCreate)GetProcAddress(pLibrary, "ffxCreateContext");
			gpFsrDestroy = (tFsrDestroy)GetProcAddress(pLibrary, "ffxDestroyContext");
			gpFsrQuery = (tFsrQuery)GetProcAddress(pLibrary, "ffxQuery");
			gpFsrDraw = (tFsrDraw)GetProcAddress(pLibrary, "ffxDispatch");
			return gpFsrCreate && gpFsrDestroy && gpFsrQuery && gpFsrDraw;
#else
			return false;
#endif
		}

		void OnFsrMessage(uint32_t alType, const wchar_t *apText)
		{
			std::string sText;
			for(; apText && *apText; ++apText) sText += *apText < 128 ? (char)*apText : '?';
			while(!sText.empty() && sText.back() == '\n') sText.pop_back();
			if(alType == 0)	Error("FSR: %s\n", sText.c_str());
			else			Warning("FSR: %s\n", sText.c_str());
		}

		/** \return 0 if FSR does not know it */
		uint32_t GetFsrFormat(nvrhi::Format aFormat)
		{
			switch(aFormat)
			{
			case nvrhi::Format::RGBA16_FLOAT:	return 4;
			case nvrhi::Format::RGBA8_UNORM:	return 10;
			case nvrhi::Format::RG16_FLOAT:		return 18;
			case nvrhi::Format::R32_FLOAT:		return 28;
			default:							return 0;
			}
		}

		cFsrPicture GetFsrPicture(nvrhi::ITexture *apTexture, bool abWrite)
		{
			const nvrhi::TextureDesc &desc = apTexture->getDesc();
			cFsrPicture picture;
			picture.mpImage = (void*)(VkImage)apTexture->getNativeObject(nvrhi::ObjectTypes::VK_Image);
			picture.mlType = klFsrTexture2D;
			picture.mlFormat = GetFsrFormat(desc.format);
			picture.mlWidth = desc.width;
			picture.mlHeight = desc.height;
			picture.mlDepth = picture.mlMips = 1;
			picture.mlUsage = abWrite ? klFsrUsageWrite : 0;
			picture.mlState = abWrite ? klFsrStateWrite : klFsrStateRead;
			return picture;
		}

		/** The same steps as in the SDK */
		float GetFsrRatio(eDlssMode aMode)
		{
			switch(aMode)
			{
			case eDlssMode_Quality:				return 1.5f;
			case eDlssMode_Balanced:			return 1.7f;
			case eDlssMode_Performance:			return 2.0f;
			case eDlssMode_UltraPerformance:	return 3.0f;
			default:							return 1.0f;
			}
		}
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cFsrNVRHI::cFsrNVRHI(cVulkanContext *apContext) : cUpscalerNVRHI(apContext)
	{
	}

	cFsrNVRHI::~cFsrNVRHI()
	{
		DestroyContext();
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cFsrNVRHI::IsInstalled()
	{
#ifdef WIN32
		const char *pFolder = SDL_GetBasePath();
		if(!pFolder) return false;
		for(const char *pFile : { "amd_fidelityfx_loader_vk.dll", "amd_fidelityfx_upscaler_vk.dll" })
			if(!SDL_GetPathInfo((std::string(pFolder) + pFile).c_str(), NULL)) return false;
		return true;
#else
		return false;
#endif
	}

	//-----------------------------------------------------------------------

	bool cFsrNVRHI::Load()
	{
		if(mbLoaded) return !mbFailed;
		mbLoaded = true;
		mbFailed = true;

		if(!IsInstalled() || !LoadFsr())
		{
			Log("  FSR: off, it needs Windows and the files amd_fidelityfx_loader_vk.dll and amd_fidelityfx_upscaler_vk.dll next to the game\n");
			return false;
		}

		cFsrDevice device = { mpContext->GetVkDevice(), mpContext->GetVkPhysicalDevice(), mpContext->vkGetDeviceProcAddr };
		const char *vNames[16] = {};
		uint64_t lNum = 16;
		cFsrQueryVersions versions;
		versions.mHeader.mlType = klFsrQueryVersions;
		versions.mlCreateType = klFsrCreateUpscale;
		versions.mpDevice = &device;
		versions.mpCount = &lNum;
		versions.mpNames = vNames;
		const uint32_t lResult = gpFsrQuery(NULL, &versions.mHeader);
		if(lResult != klFsrSuccess || lNum == 0)
		{
			Log("  FSR: not possible, its files say %d\n", (int)lResult);
			return false;
		}
		std::string sNames;
		for(uint64_t i=0; i<lNum && i<16; ++i)
			if(vNames[i]) sNames += (sNames.empty() ? "" : ", ") + std::string(vNames[i]);

		// Only if the picture has to be changed for FSR
		VkFormatProperties screen, fsr;
		mpContext->vkGetPhysicalDeviceFormatProperties(mpContext->GetVkPhysicalDevice(), VK_FORMAT_R16G16B16A16_UNORM, &screen);
		mpContext->vkGetPhysicalDeviceFormatProperties(mpContext->GetVkPhysicalDevice(), VK_FORMAT_R16G16B16A16_SFLOAT, &fsr);
		const VkFormatFeatureFlags lNeeded = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
		if((screen.optimalTilingFeatures & fsr.optimalTilingFeatures & lNeeded) != lNeeded)
		{
			Log("  FSR: not possible, the GPU can not change the format of its pictures\n");
			return false;
		}

		Log("  FSR: possible with version %s\n", sNames.c_str());
		mbFailed = false;
		return true;
	}

	//-----------------------------------------------------------------------

	bool cFsrNVRHI::Prepare(const cVector2l &avScreenSize, eDlssMode aMode)
	{
		if(!Load()) return false;
		if(mpFsr && mvScreenSize == avScreenSize && mMode == aMode && mpWorld->getDesc().colorAttachments[0].texture->getDesc().format == mpContext->GetColorFormat())
			return true;

		mvScreenSize = avScreenSize;
		mMode = aMode;
		mbReset = true;
		mbFailed = !CreateContext();
		return !mbFailed;
	}

	//-----------------------------------------------------------------------

	nvrhi::ITexture* cFsrNVRHI::Draw(nvrhi::ICommandList *apCommandList, const cUpscalerFrame &aFrame)
	{
		nvrhi::ITexture *pColor = mpWorld->getDesc().colorAttachments[0].texture;
		nvrhi::ITexture *pDepth = mpMotion->getDesc().colorAttachments[0].texture;
		nvrhi::ITexture *pMotion = mpMotion->getDesc().colorAttachments[1].texture;
		if(mpColor)
		{
			Copy(apCommandList, pColor, mpColor);
			pColor = mpColor;
		}

		const uint64_t lTime = SDL_GetTicksNS();
		const float fFrameTime = (float)((double)(lTime - mlLastTime) / 1000000.0);
		mlLastTime = lTime;

		cFsrDrawUpscale draw;
		draw.mHeader.mlType = klFsrDrawUpscale;
		draw.mpCommands = (void*)(VkCommandBuffer)apCommandList->getNativeObject(nvrhi::ObjectTypes::VK_CommandBuffer);
		draw.mColor = GetFsrPicture(pColor, false);
		draw.mDepth = GetFsrPicture(pDepth, false);
		draw.mMotion = GetFsrPicture(pMotion, false);
		draw.mResult = GetFsrPicture(mpResult, true);
		draw.mJitter = { aFrame.mvJitter.x, aFrame.mvJitter.y };
		draw.mMotionScale = { 1.0f, 1.0f };
		draw.mSize = { (uint32_t)mvSize.x, (uint32_t)mvSize.y };
		draw.mScreenSize = { (uint32_t)mvScreenSize.x, (uint32_t)mvScreenSize.y };
		// It only controls how fast the exposure changes, so a wrong value after a break must not be huge.
		draw.mfFrameTime = std::min(std::max(fFrameTime, 1.0f), 100.0f);
		draw.mbReset = aFrame.mbReset || mbReset;
		draw.mfNear = aFrame.mfNear;
		draw.mfFar = aFrame.mfFar;
		draw.mfFov = aFrame.mfFov;
		draw.mlFlags = klFsrColorsAreSrgb;
		mbReset = false;

		for(nvrhi::ITexture *pInput : { pColor, pDepth, pMotion })
			apCommandList->setTextureState(pInput, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
		apCommandList->setTextureState(mpResult, nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
		apCommandList->commitBarriers();
		// Ends the current pass. Also needed afterwards, because FSR binds its own things.
		apCommandList->clearState();
		const uint32_t lResult = gpFsrDraw(&mpFsr, &draw.mHeader);
		apCommandList->clearState();
		if(lResult == klFsrSuccess) return mpResult;

		Error("FSR failed with %d, the game runs without it\n", (int)lResult);
		mbFailed = true;
		return NULL;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cFsrNVRHI::CreateContext()
	{
		if(mpFsr)
		{
			// The last pictures may still use it.
			mpContext->WaitIdle();
			DestroyContext();
		}

		const float fRatio = GetFsrRatio(mMode);
		mvSize = cVector2l(std::max((int)((float)mvScreenSize.x / fRatio), 1), std::max((int)((float)mvScreenSize.y / fRatio), 1));

		const nvrhi::Format color = mpContext->GetColorFormat();
		const bool bConvert = GetFsrFormat(color) == 0;
		if(!CreatePictures(bConvert ? nvrhi::Format::RGBA16_FLOAT : color)) return false;
		mpColor = nullptr;
		if(bConvert)
		{
			nvrhi::TextureDesc desc;
			desc.width = mvSize.x;
			desc.height = mvSize.y;
			desc.format = nvrhi::Format::RGBA16_FLOAT;
			desc.initialState = nvrhi::ResourceStates::ShaderResource;
			desc.keepInitialState = true;
			desc.debugName = "World color for FSR";
			mpColor = mpContext->GetDevice()->createTexture(desc);
			if(!mpColor) return false;
		}

		cFsrCreateUpscaleVersion version;
		version.mHeader.mlType = klFsrCreateUpscaleVersion;
		cFsrCreateVulkan vulkan;
		vulkan.mHeader.mlType = klFsrCreateVulkan;
		vulkan.mHeader.mpNext = &version.mHeader;
		vulkan.mDevice = { mpContext->GetVkDevice(), mpContext->GetVkPhysicalDevice(), mpContext->vkGetDeviceProcAddr };
		cFsrCreateUpscale create;
		create.mHeader.mlType = klFsrCreateUpscale;
		create.mHeader.mpNext = &vulkan.mHeader;
		// The picture is finished besides the post effects, so it has the values of the screen.
		create.mlFlags = klFsrAutoExposure | klFsrDisplayColors | (mpContext->HasValidation() ? klFsrCheck : 0);
		create.mMaxSize = { (uint32_t)mvSize.x, (uint32_t)mvSize.y };
		create.mMaxScreenSize = { (uint32_t)mvScreenSize.x, (uint32_t)mvScreenSize.y };
		create.mpMessage = OnFsrMessage;
		const uint32_t lResult = gpFsrCreate(&mpFsr, &create.mHeader, NULL);
		if(lResult != klFsrSuccess || !mpFsr)
		{
			Error("FSR could not be created, its files say %d\n", (int)lResult);
			mpFsr = nullptr;
			return false;
		}

		cFsrQueryUsedVersion used;
		used.mHeader.mlType = klFsrQueryUsedVersion;
		msName = "FSR";
		if(gpFsrQuery(&mpFsr, &used.mHeader) == klFsrSuccess && used.mpName) msName += std::string(" ") + used.mpName;
		Log("%s: %d x %d to %d x %d\n", msName.c_str(), mvSize.x, mvSize.y, mvScreenSize.x, mvScreenSize.y);
		return true;
	}

	//-----------------------------------------------------------------------

	void cFsrNVRHI::DestroyContext()
	{
		if(mpFsr) gpFsrDestroy(&mpFsr, NULL);
		mpFsr = nullptr;
	}

	//-----------------------------------------------------------------------

}
