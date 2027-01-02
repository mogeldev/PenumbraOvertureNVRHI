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
#include "Implementation/NVRHI/VulkanContext.h"

#include "Implementation/NVRHI/FsrNVRHI.h"
#include "System/LowLevelSystem.h"

#include <nvrhi/validation.h>
#include <SDL3/SDL_vulkan.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <vulkan/vulkan_win32.h>
#endif

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace hpl {

	static const char* const gvRayTracingExtensions[] = {
		VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
		VK_KHR_RAY_QUERY_EXTENSION_NAME,
		// Not used, but the barriers of NVRHI include its shader stage.
		VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME,
		VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME
	};

	static const char* const gvDlssExtensions[] = {
		VK_NVX_BINARY_IMPORT_EXTENSION_NAME,
		VK_NVX_IMAGE_VIEW_HANDLE_EXTENSION_NAME,
		VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME
	};

	static const char* const gvLowLatencyExtensions[] = {
		// Not used, but the second one needs it.
		VK_KHR_PRESENT_ID_EXTENSION_NAME,
		VK_NV_LOW_LATENCY_2_EXTENSION_NAME
	};

	// VulkanDispatcher.cpp
	void InitVulkanDispatcher(PFN_vkGetInstanceProcAddr apGetProc, VkInstance aInstance, VkDevice aDevice);

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cVulkanContext::cVulkanContext(bool abRayTracing)
	{
		mbRayTracingWanted = abRayTracing;
		mbRayTracing = false;
		mbDlssExtensions = false;
		mbMemoryBudget = false;
		mbFullScreenControl = false;
		mlWaitTime = 0;
		const char *pValidation = getenv("PENUMBRA_VULKAN_VALIDATION");
		mbValidation = pValidation && pValidation[0] != '\0' && pValidation[0] != '0';
		mlErrorCount = 0;
		mbLibraryLoaded = false;

		mpWindow = NULL;
		mInstance = VK_NULL_HANDLE;
		mDebugMessenger = VK_NULL_HANDLE;
		mSurface = VK_NULL_HANDLE;
		mPhysicalDevice = VK_NULL_HANDLE;
		memset(&mProperties, 0, sizeof(mProperties));
		mlQueueFamily = 0;
		mVkDevice = VK_NULL_HANDLE;
		mQueue = VK_NULL_HANDLE;
		mDepthFormat = nvrhi::Format::UNKNOWN;

		mbVsync = false;
		mSwapchain = VK_NULL_HANDLE;
		mlNextAcquire = 0;
		mlCurrentImage = 0;
		mbSwapchainOutdated = false;
	}

	//-----------------------------------------------------------------------

	cVulkanContext::~cVulkanContext()
	{
		Destroy();
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cVulkanContext::IsSupported()
	{
		cVulkanContext context(false);
		return context.CreateInstance() && context.PickPhysicalDevice(true);
	}

	//-----------------------------------------------------------------------

	bool cVulkanContext::Init(SDL_Window *apWindow, bool abVsync)
	{
		mpWindow = apWindow;
		mbVsync = abVsync;

		if(!CreateInstance()) return false;

		if(!SDL_Vulkan_CreateSurface(mpWindow, mInstance, NULL, &mSurface))
		{
			Error("Could not create a Vulkan surface: %s\n", SDL_GetError());
			return false;
		}

		if(!PickPhysicalDevice(false) || !CreateDevice()) return false;

		// No swapchain is not fatal, the window may be minimized.
		CreateSwapchain();
		return true;
	}

	//-----------------------------------------------------------------------

	void cVulkanContext::Destroy()
	{
		if(mVkDevice)
		{
			vkDeviceWaitIdle(mVkDevice);
			DestroySwapchain();
			if(mInputSemaphore) vkDestroySemaphore(mVkDevice, mInputSemaphore, NULL);
			mInputSemaphore = VK_NULL_HANDLE;
			if(mpDevice) mpDevice->runGarbageCollection();
			mpDevice = nullptr;
			mpVulkanDevice = nullptr;
			vkDestroyDevice(mVkDevice, NULL);
			mVkDevice = VK_NULL_HANDLE;
		}
		if(mInstance)
		{
			if(mSurface) vkDestroySurfaceKHR(mInstance, mSurface, NULL);
			mSurface = VK_NULL_HANDLE;

			if(mDebugMessenger)
			{
				PFN_vkGetInstanceProcAddr pGetProc = (PFN_vkGetInstanceProcAddr)SDL_Vulkan_GetVkGetInstanceProcAddr();
				PFN_vkDestroyDebugUtilsMessengerEXT pDestroy =
					(PFN_vkDestroyDebugUtilsMessengerEXT)pGetProc(mInstance, "vkDestroyDebugUtilsMessengerEXT");
				if(pDestroy) pDestroy(mInstance, mDebugMessenger, NULL);
				mDebugMessenger = VK_NULL_HANDLE;
			}
			vkDestroyInstance(mInstance, NULL);
			mInstance = VK_NULL_HANDLE;
		}
		if(mbLibraryLoaded) SDL_Vulkan_UnloadLibrary();
		mbLibraryLoaded = false;
	}

	//-----------------------------------------------------------------------

	bool cVulkanContext::RecreateSwapchain()
	{
		WaitIdle();
		DestroySwapchain();
		return CreateSwapchain();
	}

	//-----------------------------------------------------------------------

	void cVulkanContext::SetVsync(bool abX)
	{
		if(mbVsync == abX) return;
		mbVsync = abX;
		mbSwapchainOutdated = true;
	}

	//-----------------------------------------------------------------------

	bool cVulkanContext::SupportsDeepColor() const
	{
		const nvrhi::FormatSupport needed = nvrhi::FormatSupport::RenderTarget | nvrhi::FormatSupport::Blendable | nvrhi::FormatSupport::ShaderSample;
		return (mpDevice->queryFormatSupport(nvrhi::Format::RGBA16_UNORM) & needed) == needed;
	}

	bool cVulkanContext::SetDeepColor()
	{
		if(!SupportsDeepColor()) return false;
		mbDeepColor = true;
		// The window can have more steps now, too.
		mbSwapchainOutdated = true;
		return true;
	}

	bool cVulkanContext::SetHdr(bool abX)
	{
		if(abX && !SupportsDeepColor()) return false;
		mbHdrWanted = abX;
		mbSwapchainOutdated = true;
		return true;
	}

	bool cVulkanContext::HasWindowHdr() const
	{
		return SDL_GetBooleanProperty(SDL_GetWindowProperties(mpWindow), SDL_PROP_WINDOW_HDR_ENABLED_BOOLEAN, false);
	}

	//-----------------------------------------------------------------------

	nvrhi::IFramebuffer* cVulkanContext::BeginPresent()
	{
		// The window can move to another screen, and HDR can be turned on and off in the system.
		if(mbHdrWanted && HasWindowHdr() != mbWindowHdr) mbSwapchainOutdated = true;

		for(int lAttempt=0; lAttempt<2; ++lAttempt)
		{
			if(mSwapchain == VK_NULL_HANDLE || mbSwapchainOutdated)
			{
				if(!RecreateSwapchain()) return NULL;
			}

			// The semaphore is free once the submission that waited for it is done.
			cAcquire &acquire = mvAcquires[mlNextAcquire];
			WaitForSubmission(acquire.mlSubmission);

			const Uint64 lStart = SDL_GetTicksNS();
			VkResult result = vkAcquireNextImageKHR(mVkDevice, mSwapchain, UINT64_MAX, acquire.mSemaphore,
													VK_NULL_HANDLE, &mlCurrentImage);
			mlWaitTime += SDL_GetTicksNS() - lStart;
			if(result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR)
			{
				mpVulkanDevice->queueWaitForSemaphore(nvrhi::CommandQueue::Graphics, acquire.mSemaphore, 0);
				return mvImages[mlCurrentImage].mpFramebuffer;
			}

			if(result != VK_ERROR_OUT_OF_DATE_KHR)
			{
				Error("vkAcquireNextImageKHR failed: %s\n", nvrhi::vulkan::resultToString(result));
				return NULL;
			}
			mbSwapchainOutdated = true;
		}
		return NULL;
	}

	//-----------------------------------------------------------------------

	void cVulkanContext::SignalPresent()
	{
		mpVulkanDevice->queueSignalSemaphore(nvrhi::CommandQueue::Graphics, mvImages[mlCurrentImage].mRenderDone, 0);
	}

	//-----------------------------------------------------------------------

	void cVulkanContext::EndPresent(uint64_t alSubmission)
	{
		mvAcquires[mlNextAcquire].mlSubmission = alSubmission;
		mlNextAcquire = (mlNextAcquire + 1) % mvAcquires.size();

		VkPresentInfoKHR info = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
		info.waitSemaphoreCount = 1;
		info.pWaitSemaphores = &mvImages[mlCurrentImage].mRenderDone;
		info.swapchainCount = 1;
		info.pSwapchains = &mSwapchain;
		info.pImageIndices = &mlCurrentImage;

		// Some drivers wait for the screen here.
		SetLatencyMarker(eLatencyMarker_PresentStart);
		const Uint64 lStart = SDL_GetTicksNS();
		VkResult result = vkQueuePresentKHR(mQueue, &info);
		mlWaitTime += SDL_GetTicksNS() - lStart;
		SetLatencyMarker(eLatencyMarker_PresentEnd);
		++mlLatencyFrame;
		mlLatencyMarkers = 0;
		mbInputWaited = false;
		if(result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR)
			mbSwapchainOutdated = true;
		else if(result != VK_SUCCESS)
			Error("vkQueuePresentKHR failed: %s\n", nvrhi::vulkan::resultToString(result));
	}

	//-----------------------------------------------------------------------

	void cVulkanContext::SetLowLatency(eLowLatency aMode)
	{
		mLowLatency = aMode;
		if(!mbLowLatency)
		{
			if(aMode != eLowLatency_Off) Log("  Reflex: not possible, VK_NV_low_latency2 is missing\n");
			return;
		}
		ApplyLowLatency();
		Log("  Reflex: %s\n", aMode == eLowLatency_Off ? "off" : aMode == eLowLatency_Boost ? "on, with boost" : "on");
	}

	void cVulkanContext::ApplyLowLatency()
	{
		if(!mbLowLatency || mSwapchain == VK_NULL_HANDLE) return;

		VkLatencySleepModeInfoNV info = { VK_STRUCTURE_TYPE_LATENCY_SLEEP_MODE_INFO_NV };
		info.lowLatencyMode = mLowLatency != eLowLatency_Off;
		info.lowLatencyBoost = mLowLatency == eLowLatency_Boost;
		VkResult result = vkSetLatencySleepModeNV(mVkDevice, mSwapchain, &info);
		if(result != VK_SUCCESS) Warning("vkSetLatencySleepModeNV failed: %s\n", nvrhi::vulkan::resultToString(result));
	}

	void cVulkanContext::WaitForInput()
	{
		// The driver expects it once between two pictures. NVIDIA wants it also while Reflex is off, it does not wait then.
		if(!mbLowLatency || mSwapchain == VK_NULL_HANDLE || mbInputWaited) return;
		mbInputWaited = true;

		VkLatencySleepInfoNV sleepInfo = { VK_STRUCTURE_TYPE_LATENCY_SLEEP_INFO_NV };
		sleepInfo.signalSemaphore = mInputSemaphore;
		sleepInfo.value = ++mlInputValue;
		VkResult result = vkLatencySleepNV(mVkDevice, mSwapchain, &sleepInfo);
		if(result == VK_SUCCESS)
		{
			VkSemaphoreWaitInfo waitInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO };
			waitInfo.semaphoreCount = 1;
			waitInfo.pSemaphores = &mInputSemaphore;
			waitInfo.pValues = &mlInputValue;
			// Never freeze the game because of it.
			result = vkWaitSemaphores(mVkDevice, &waitInfo, 500000000);
		}

		if(result == VK_SUCCESS)
		{
			mlLateInputs = 0;
		}
		else if(++mlLateInputs == 3)
		{
			Warning("Reflex is turned off, because the driver does not answer: %s\n", nvrhi::vulkan::resultToString(result));
			mLowLatency = eLowLatency_Off;
			ApplyLowLatency();
			mbLowLatency = false;
		}
	}

	void cVulkanContext::SetLatencyMarker(eLatencyMarker aMarker)
	{
		if(!mbLowLatency || mSwapchain == VK_NULL_HANDLE) return;

		if(aMarker != eLatencyMarker_Click)
		{
			if(mlLatencyMarkers & (1u << aMarker)) return;
			mlLatencyMarkers |= 1u << aMarker;
		}

		const VkLatencyMarkerNV vMarkers[] = {
			VK_LATENCY_MARKER_SIMULATION_START_NV, VK_LATENCY_MARKER_SIMULATION_END_NV,
			VK_LATENCY_MARKER_RENDERSUBMIT_START_NV, VK_LATENCY_MARKER_RENDERSUBMIT_END_NV,
			VK_LATENCY_MARKER_PRESENT_START_NV, VK_LATENCY_MARKER_PRESENT_END_NV, VK_LATENCY_MARKER_TRIGGER_FLASH_NV
		};
		VkSetLatencyMarkerInfoNV info = { VK_STRUCTURE_TYPE_SET_LATENCY_MARKER_INFO_NV };
		info.presentID = mlLatencyFrame;
		info.marker = vMarkers[aMarker];
		vkSetLatencyMarkerNV(mVkDevice, mSwapchain, &info);
	}

	float cVulkanContext::GetLatency()
	{
		if(!mbLowLatency || !mbLatencyTimings || mSwapchain == VK_NULL_HANDLE) return 0;

		VkGetLatencyMarkerInfoNV info = { VK_STRUCTURE_TYPE_GET_LATENCY_MARKER_INFO_NV };
		vkGetLatencyTimingsNV(mVkDevice, mSwapchain, &info);
		VkLatencyTimingsFrameReportNV empty = { VK_STRUCTURE_TYPE_LATENCY_TIMINGS_FRAME_REPORT_NV };
		std::vector<VkLatencyTimingsFrameReportNV> vFrames(info.timingCount, empty);
		if(vFrames.empty()) return 0;
		info.pTimings = vFrames.data();
		vkGetLatencyTimingsNV(mVkDevice, mSwapchain, &info);

		double fSum = 0;
		int lNum = 0;
		for(uint32_t i=0; i<info.timingCount; ++i)
		{
			// The newest ones may not be done yet.
			const VkLatencyTimingsFrameReportNV &frame = vFrames[i];
			if(frame.simStartTimeUs == 0 || frame.gpuRenderEndTimeUs <= frame.simStartTimeUs) continue;
			fSum += (double)(frame.gpuRenderEndTimeUs - frame.simStartTimeUs) / 1000.0;
			++lNum;
		}
		return lNum > 0 ? (float)(fSum / lNum) : 0;
	}

	//-----------------------------------------------------------------------

	void cVulkanContext::WaitForSubmission(uint64_t alId)
	{
		if(alId == 0) return;

		VkSemaphore semaphore = mpVulkanDevice->getQueueSemaphore(nvrhi::CommandQueue::Graphics);
		VkSemaphoreWaitInfo info = { VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO };
		info.semaphoreCount = 1;
		info.pSemaphores = &semaphore;
		info.pValues = &alId;
		const Uint64 lStart = SDL_GetTicksNS();
		VkResult result = vkWaitSemaphores(mVkDevice, &info, UINT64_MAX);
		mlWaitTime += SDL_GetTicksNS() - lStart;
		if(result != VK_SUCCESS)
			FatalError("Waiting for the GPU failed: %s\n", nvrhi::vulkan::resultToString(result));
	}

	bool cVulkanContext::IsSubmissionDone(uint64_t alId)
	{
		return mpVulkanDevice->queueGetCompletedInstance(nvrhi::CommandQueue::Graphics) >= alId;
	}

	void cVulkanContext::WaitIdle()
	{
		if(mVkDevice) vkDeviceWaitIdle(mVkDevice);
	}

	//-----------------------------------------------------------------------

	double cVulkanContext::TakeWaitTime()
	{
		const double fTime = (double)mlWaitTime / 1000000.0;
		mlWaitTime = 0;
		return fTime;
	}

	//-----------------------------------------------------------------------

	bool cVulkanContext::GetVideoMemory(float &afUsed, float &afLimit)
	{
		if(!mbMemoryBudget) return false;

		VkPhysicalDeviceMemoryBudgetPropertiesEXT budget = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT };
		VkPhysicalDeviceMemoryProperties2 properties = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2 };
		properties.pNext = &budget;
		vkGetPhysicalDeviceMemoryProperties2(mPhysicalDevice, &properties);

		// Small heaps on the card are only a window to the big one.
		const VkPhysicalDeviceMemoryProperties &memory = properties.memoryProperties;
		int lBiggest = -1;
		for(uint32_t i=0; i<memory.memoryHeapCount; ++i)
		{
			if((memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) == 0) continue;
			if(lBiggest < 0 || memory.memoryHeaps[i].size > memory.memoryHeaps[lBiggest].size) lBiggest = (int)i;
		}
		if(lBiggest < 0) return false;
		afUsed = (float)budget.heapUsage[lBiggest] / (1024.0f * 1024.0f);
		afLimit = (float)budget.heapBudget[lBiggest] / (1024.0f * 1024.0f);
		return true;
	}

	//-----------------------------------------------------------------------

	int cVulkanContext::GetMaxSamples(int alWanted) const
	{
		VkSampleCountFlags supported = mProperties.limits.framebufferColorSampleCounts &
										mProperties.limits.framebufferDepthSampleCounts &
										mProperties.limits.framebufferStencilSampleCounts;
		int lSamples = 1;
		for(int i=2; i<=16 && i<=alWanted; i*=2)
			if(supported & i) lSamples = i;
		return lSamples;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cVulkanContext::message(nvrhi::MessageSeverity aSeverity, const char* apText)
	{
		if(aSeverity == nvrhi::MessageSeverity::Error || aSeverity == nvrhi::MessageSeverity::Fatal)
		{
			++mlErrorCount;
			Error("NVRHI: %s\n", apText);
		}
		else if(aSeverity == nvrhi::MessageSeverity::Warning)
		{
			Warning("NVRHI: %s\n", apText);
		}
	}

	VKAPI_ATTR VkBool32 VKAPI_CALL cVulkanContext::DebugCallback(VkDebugUtilsMessageSeverityFlagBitsEXT aSeverity,
							VkDebugUtilsMessageTypeFlagsEXT aTypes,
							const VkDebugUtilsMessengerCallbackDataEXT *apData, void *apUserData)
	{
		cVulkanContext *pContext = static_cast<cVulkanContext*>(apUserData);
		if(aSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
		{
			++pContext->mlErrorCount;
			// The message can be longer than the buffer of the log functions.
			Error("Vulkan: %.900s\n", apData->pMessage);
		}
		else
		{
			Warning("Vulkan: %.900s\n", apData->pMessage);
		}
		return VK_FALSE;
	}

	//-----------------------------------------------------------------------

	bool cVulkanContext::CreateInstance()
	{
		if(!SDL_Vulkan_LoadLibrary(NULL))
		{
			Log("Vulkan is not available: %s\n", SDL_GetError());
			return false;
		}
		mbLibraryLoaded = true;

		PFN_vkGetInstanceProcAddr pGetProc = (PFN_vkGetInstanceProcAddr)SDL_Vulkan_GetVkGetInstanceProcAddr();
		if(pGetProc == NULL) return false;

		#define HPL_VULKAN_LOAD(name) name = (PFN_##name)pGetProc(VK_NULL_HANDLE, #name);
		HPL_VULKAN_GLOBAL_FUNCTIONS(HPL_VULKAN_LOAD)
		#undef HPL_VULKAN_LOAD

		uint32_t lVersion = VK_API_VERSION_1_0;
		if(vkEnumerateInstanceVersion) vkEnumerateInstanceVersion(&lVersion);
		if(lVersion < VK_API_VERSION_1_3)
		{
			Log("Vulkan 1.3 is needed, the installed loader only has %d.%d\n",
				VK_API_VERSION_MAJOR(lVersion), VK_API_VERSION_MINOR(lVersion));
			return false;
		}

		Uint32 lExtensionNum = 0;
		const char *const *ppExtensions = SDL_Vulkan_GetInstanceExtensions(&lExtensionNum);
		mvInstanceExtensions.assign(ppExtensions, ppExtensions + (ppExtensions ? lExtensionNum : 0));

		uint32_t lAvailable = 0;
		vkEnumerateInstanceExtensionProperties(NULL, &lAvailable, NULL);
		std::vector<VkExtensionProperties> vExtensions(lAvailable);
		vkEnumerateInstanceExtensionProperties(NULL, &lAvailable, vExtensions.data());
		auto hasExtension = [&](const char *apName)
		{
			return std::any_of(vExtensions.begin(), vExtensions.end(), [&](const VkExtensionProperties &aExtension)
								{ return strcmp(aExtension.extensionName, apName) == 0; });
		};
		// Without it the window has no formats for HDR.
		if(hasExtension(VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME)) mvInstanceExtensions.push_back(VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME);
#ifdef _WIN32
		// Needed to tell the driver if it may take over the screen
		mbFullScreenControl = hasExtension(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME);
		if(mbFullScreenControl) mvInstanceExtensions.push_back(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME);
#endif

		std::vector<const char*> vLayers;
		if(mbValidation)
		{
			uint32_t lNum = 0;
			vkEnumerateInstanceLayerProperties(&lNum, NULL);
			std::vector<VkLayerProperties> vAvailable(lNum);
			vkEnumerateInstanceLayerProperties(&lNum, vAvailable.data());
			for(const VkLayerProperties &layer : vAvailable)
				if(strcmp(layer.layerName, "VK_LAYER_KHRONOS_validation")==0)
					vLayers.push_back("VK_LAYER_KHRONOS_validation");

			if(vLayers.empty())
				Warning("The Vulkan validation layer is not installed\n");
			else
				mvInstanceExtensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
		}

		VkApplicationInfo appInfo = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
		appInfo.pApplicationName = "Penumbra Overture";
		appInfo.pEngineName = "HPL1";
		appInfo.apiVersion = VK_API_VERSION_1_3;

		VkInstanceCreateInfo info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
		info.pApplicationInfo = &appInfo;
		info.enabledLayerCount = (uint32_t)vLayers.size();
		info.ppEnabledLayerNames = vLayers.data();
		info.enabledExtensionCount = (uint32_t)mvInstanceExtensions.size();
		info.ppEnabledExtensionNames = mvInstanceExtensions.data();

		VkResult result = vkCreateInstance(&info, NULL, &mInstance);
		if(result != VK_SUCCESS)
		{
			Log("vkCreateInstance failed: %s\n", nvrhi::vulkan::resultToString(result));
			mInstance = VK_NULL_HANDLE;
			return false;
		}

		#define HPL_VULKAN_LOAD(name) name = (PFN_##name)pGetProc(mInstance, #name);
		HPL_VULKAN_INSTANCE_FUNCTIONS(HPL_VULKAN_LOAD)
		#undef HPL_VULKAN_LOAD

		if(!vLayers.empty())
		{
			PFN_vkCreateDebugUtilsMessengerEXT pCreate =
				(PFN_vkCreateDebugUtilsMessengerEXT)pGetProc(mInstance, "vkCreateDebugUtilsMessengerEXT");
			VkDebugUtilsMessengerCreateInfoEXT debugInfo = { VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT };
			debugInfo.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT |
										VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
			debugInfo.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
			debugInfo.pfnUserCallback = DebugCallback;
			debugInfo.pUserData = this;
			if(pCreate) pCreate(mInstance, &debugInfo, NULL, &mDebugMessenger);
		}

		return true;
	}

	//-----------------------------------------------------------------------

	bool cVulkanContext::CheckPhysicalDevice(VkPhysicalDevice aDevice, std::string &asReason)
	{
		VkPhysicalDeviceProperties properties;
		vkGetPhysicalDeviceProperties(aDevice, &properties);
		if(properties.apiVersion < VK_API_VERSION_1_3)
		{
			asReason = "no Vulkan 1.3";
			return false;
		}

		VkPhysicalDeviceVulkan13Features features13 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
		VkPhysicalDeviceVulkan12Features features12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
		features12.pNext = &features13;
		VkPhysicalDeviceFeatures2 features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
		features.pNext = &features12;
		vkGetPhysicalDeviceFeatures2(aDevice, &features);
		if(!features13.dynamicRendering || !features13.synchronization2 || !features12.timelineSemaphore || !features12.hostQueryReset ||
			!features.features.shaderClipDistance || !features.features.samplerAnisotropy ||
			!features.features.occlusionQueryPrecise)
		{
			asReason = "a needed feature is missing";
			return false;
		}

		uint32_t lNum = 0;
		vkEnumerateDeviceExtensionProperties(aDevice, NULL, &lNum, NULL);
		std::vector<VkExtensionProperties> vExtensions(lNum);
		vkEnumerateDeviceExtensionProperties(aDevice, NULL, &lNum, vExtensions.data());
		bool bSwapchain = false;
		for(const VkExtensionProperties &extension : vExtensions)
			if(strcmp(extension.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME)==0) bSwapchain = true;
		if(!bSwapchain)
		{
			asReason = "it cannot show pictures";
			return false;
		}

		// One queue that can draw and show.
		vkGetPhysicalDeviceQueueFamilyProperties(aDevice, &lNum, NULL);
		std::vector<VkQueueFamilyProperties> vFamilies(lNum);
		vkGetPhysicalDeviceQueueFamilyProperties(aDevice, &lNum, vFamilies.data());
		uint32_t lFamily = lNum;
		for(uint32_t i=0; i<lNum; ++i)
		{
			if((vFamilies[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0) continue;
			VkBool32 bPresent = VK_TRUE;
			if(mSurface && vkGetPhysicalDeviceSurfaceSupportKHR(aDevice, i, mSurface, &bPresent) != VK_SUCCESS) continue;
			if(!bPresent) continue;
			// Keep the first graphics queue as a fallback if none can build the ray scene.
			if(lFamily == lNum) lFamily = i;
			if(!mbRayTracingWanted || (vFamilies[i].queueFlags & VK_QUEUE_COMPUTE_BIT))
			{
				lFamily = i;
				break;
			}
		}
		if(lFamily == lNum)
		{
			asReason = "no queue can draw to the window";
			return false;
		}

		nvrhi::Format depthFormat = nvrhi::Format::UNKNOWN;
		const nvrhi::Format vDepthFormats[] = { nvrhi::Format::D24S8, nvrhi::Format::D32S8 };
		for(nvrhi::Format format : vDepthFormats)
		{
			VkFormatProperties formatProperties;
			vkGetPhysicalDeviceFormatProperties(aDevice, nvrhi::vulkan::convertFormat(format), &formatProperties);
			if(formatProperties.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)
			{
				depthFormat = format;
				break;
			}
		}
		if(depthFormat == nvrhi::Format::UNKNOWN)
		{
			asReason = "no depth buffer with stencil";
			return false;
		}

		mPhysicalDevice = aDevice;
		mProperties = properties;
		mlQueueFamily = lFamily;
		mbQueueSupportsCompute = (vFamilies[lFamily].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0;
		mDepthFormat = depthFormat;
		return true;
	}

	//-----------------------------------------------------------------------

	bool cVulkanContext::PickPhysicalDevice(bool abLogReasons)
	{
		uint32_t lNum = 0;
		vkEnumeratePhysicalDevices(mInstance, &lNum, NULL);
		std::vector<VkPhysicalDevice> vDevices(lNum);
		vkEnumeratePhysicalDevices(mInstance, &lNum, vDevices.data());

		// The fastest kind first, otherwise the order of the system.
		auto pRank = [this](VkPhysicalDevice aDevice)
		{
			VkPhysicalDeviceProperties properties;
			vkGetPhysicalDeviceProperties(aDevice, &properties);
			switch(properties.deviceType)
			{
			case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:		return 0;
			case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:	return 1;
			case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:		return 2;
			default:										return 3;
			}
		};
		std::stable_sort(vDevices.begin(), vDevices.end(), [&](VkPhysicalDevice a, VkPhysicalDevice b)
							{ return pRank(a) < pRank(b); });

		for(VkPhysicalDevice device : vDevices)
		{
			std::string sReason;
			if(CheckPhysicalDevice(device, sReason)) return true;

			if(abLogReasons)
			{
				VkPhysicalDeviceProperties properties;
				vkGetPhysicalDeviceProperties(device, &properties);
				Log("Vulkan device '%s' can not be used: %s\n", properties.deviceName, sReason.c_str());
			}
		}

		Log("No usable Vulkan device was found\n");
		return false;
	}

	//-----------------------------------------------------------------------

	bool cVulkanContext::SupportsRayPass(uint32_t alColorAttachments) const
	{
		const VkPhysicalDeviceLimits &limits = mProperties.limits;
		// The texture array, particle light, sky box and four pass inputs share the fragment stage.
		const uint32_t lImages = klRayTracingTextures + 2 + 4;
		const uint32_t lStorageBuffers = 3; // Instances, lights and light lists.
		const uint32_t lResources = lImages + lStorageBuffers + 1 + alColorAttachments; // One uniform buffer.
		return limits.maxPerStageDescriptorSampledImages >= lImages && limits.maxDescriptorSetSampledImages >= lImages &&
				limits.maxPerStageResources >= lResources && limits.maxColorAttachments >= alColorAttachments &&
				limits.maxFragmentOutputAttachments >= alColorAttachments &&
				limits.maxFragmentCombinedOutputResources >= lStorageBuffers + alColorAttachments;
	}

	bool cVulkanContext::CheckRayTracing(std::string &asReason)
	{
		if(!mbQueueSupportsCompute)
		{
			asReason = "the graphics queue cannot build acceleration structures";
			return false;
		}
		uint32_t lNum = 0;
		vkEnumerateDeviceExtensionProperties(mPhysicalDevice, NULL, &lNum, NULL);
		std::vector<VkExtensionProperties> vExtensions(lNum);
		vkEnumerateDeviceExtensionProperties(mPhysicalDevice, NULL, &lNum, vExtensions.data());
		for(const char *pWanted : gvRayTracingExtensions)
		{
			if(std::none_of(vExtensions.begin(), vExtensions.end(), [&](const VkExtensionProperties &aExtension)
							{ return strcmp(aExtension.extensionName, pWanted) == 0; }))
			{
				asReason = std::string(pWanted) + " is missing";
				return false;
			}
		}

		VkPhysicalDeviceRayTracingPipelineFeaturesKHR pipeline = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR };
		VkPhysicalDeviceRayQueryFeaturesKHR rayQuery = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR };
		rayQuery.pNext = &pipeline;
		VkPhysicalDeviceAccelerationStructureFeaturesKHR accelStruct = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR };
		accelStruct.pNext = &rayQuery;
		VkPhysicalDeviceVulkan12Features features12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
		features12.pNext = &accelStruct;
		VkPhysicalDeviceFeatures2 features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
		features.pNext = &features12;
		vkGetPhysicalDeviceFeatures2(mPhysicalDevice, &features);
		if(!pipeline.rayTracingPipeline || !rayQuery.rayQuery || !accelStruct.accelerationStructure || !features12.bufferDeviceAddress ||
			!features12.runtimeDescriptorArray || !features12.descriptorBindingPartiallyBound ||
			!features12.shaderSampledImageArrayNonUniformIndexing)
		{
			asReason = "a needed feature is missing";
			return false;
		}

		if(!SupportsRayPass(2))
		{
			asReason = "the ray tracing passes exceed the fragment resource limits";
			return false;
		}
		return true;
	}

	//-----------------------------------------------------------------------

	bool cVulkanContext::AddDeviceExtensions(const char* const *apNames, size_t alNum)
	{
		uint32_t lNum = 0;
		vkEnumerateDeviceExtensionProperties(mPhysicalDevice, NULL, &lNum, NULL);
		std::vector<VkExtensionProperties> vExtensions(lNum);
		vkEnumerateDeviceExtensionProperties(mPhysicalDevice, NULL, &lNum, vExtensions.data());
		for(size_t i=0; i<alNum; ++i)
		{
			if(std::none_of(vExtensions.begin(), vExtensions.end(), [&](const VkExtensionProperties &aExtension)
							{ return strcmp(aExtension.extensionName, apNames[i]) == 0; })) return false;
		}
		mvDeviceExtensions.insert(mvDeviceExtensions.end(), apNames, apNames + alNum);
		return true;
	}

	//-----------------------------------------------------------------------

	uint32_t cVulkanContext::GetDeviceExtensionVersion(const char *apName)
	{
		uint32_t lNum = 0;
		vkEnumerateDeviceExtensionProperties(mPhysicalDevice, NULL, &lNum, NULL);
		std::vector<VkExtensionProperties> vExtensions(lNum);
		vkEnumerateDeviceExtensionProperties(mPhysicalDevice, NULL, &lNum, vExtensions.data());
		for(const VkExtensionProperties &extension : vExtensions)
			if(strcmp(extension.extensionName, apName) == 0) return extension.specVersion;
		return 0;
	}

	//-----------------------------------------------------------------------

	PFN_vkGetInstanceProcAddr cVulkanContext::GetInstanceProcAddr()
	{
		return (PFN_vkGetInstanceProcAddr)SDL_Vulkan_GetVkGetInstanceProcAddr();
	}

	//-----------------------------------------------------------------------

	bool cVulkanContext::CreateDevice()
	{
		Log("  Vulkan device: %s (Vulkan %d.%d.%d)\n", mProperties.deviceName,
			VK_API_VERSION_MAJOR(mProperties.apiVersion), VK_API_VERSION_MINOR(mProperties.apiVersion),
			VK_API_VERSION_PATCH(mProperties.apiVersion));

		float fPriority = 1.0f;
		VkDeviceQueueCreateInfo queueInfo = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
		queueInfo.queueFamilyIndex = mlQueueFamily;
		queueInfo.queueCount = 1;
		queueInfo.pQueuePriorities = &fPriority;

		VkPhysicalDeviceVulkan13Features features13 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
		// The shader compiler needs it for discard, every device with Vulkan 1.3 has it.
		features13.shaderDemoteToHelperInvocation = VK_TRUE;
		features13.dynamicRendering = VK_TRUE;
		features13.synchronization2 = VK_TRUE;
		VkPhysicalDeviceVulkan12Features features12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
		features12.pNext = &features13;
		features12.timelineSemaphore = VK_TRUE;
		features12.hostQueryReset = VK_TRUE;
		VkPhysicalDeviceFeatures2 features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
		features.pNext = &features12;
		features.features.shaderClipDistance = VK_TRUE;
		features.features.samplerAnisotropy = VK_TRUE;
		features.features.occlusionQueryPrecise = VK_TRUE;

		mvDeviceExtensions.assign(1, VK_KHR_SWAPCHAIN_EXTENSION_NAME);
		const char* const pMemoryBudget = VK_EXT_MEMORY_BUDGET_EXTENSION_NAME;
		mbMemoryBudget = AddDeviceExtensions(&pMemoryBudget, 1);
#ifdef _WIN32
		const char* const pFullScreen = VK_EXT_FULL_SCREEN_EXCLUSIVE_EXTENSION_NAME;
		mbFullScreenControl = mbFullScreenControl && AddDeviceExtensions(&pFullScreen, 1);
#endif

		mbLowLatency = AddDeviceExtensions(gvLowLatencyExtensions, sizeof(gvLowLatencyExtensions) / sizeof(gvLowLatencyExtensions[0]));
		// The function for the timings had other parameters in the first version.
		mbLatencyTimings = mbLowLatency && GetDeviceExtensionVersion(VK_NV_LOW_LATENCY_2_EXTENSION_NAME) >= 2;

		// The shaders of FSR need more than the ones of the game, and its files do not say what.
		// The sample of AMD turns on everything, so this does too, but only if the files are there.
		VkPhysicalDeviceVulkan11Features features11 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES };
		VkPhysicalDeviceCooperativeMatrixFeaturesKHR matrix = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COOPERATIVE_MATRIX_FEATURES_KHR };
		VkPhysicalDeviceShaderFloat8FeaturesEXT float8 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT8_FEATURES_EXT };
		VkPhysicalDeviceComputeShaderDerivativesFeaturesKHR derivatives = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_KHR };
		if(mbRayTracingWanted && cFsrNVRHI::IsInstalled())
		{
			features.pNext = &features11;
			features11.pNext = &features12;
			VkBaseOutStructure *pLast = (VkBaseOutStructure*)&features13;
			auto add = [&](const char *apExtension, void *apFeatures)
			{
				if(!AddDeviceExtensions(&apExtension, 1)) return;
				pLast->pNext = (VkBaseOutStructure*)apFeatures;
				pLast = pLast->pNext;
			};
			add(VK_KHR_COOPERATIVE_MATRIX_EXTENSION_NAME, &matrix);
			add(VK_EXT_SHADER_FLOAT8_EXTENSION_NAME, &float8);
			add(VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME, &derivatives);
			vkGetPhysicalDeviceFeatures2(mPhysicalDevice, &features);
			// These make everything slower or are for tools, and nobody needs them.
			features.features.robustBufferAccess = VK_FALSE;
			features11.protectedMemory = VK_FALSE;
			features12.bufferDeviceAddressCaptureReplay = VK_FALSE;
			features12.bufferDeviceAddressMultiDevice = VK_FALSE;
			features13.robustImageAccess = VK_FALSE;
			matrix.cooperativeMatrixRobustBufferAccess = VK_FALSE;
		}

		// Only if wanted, so that everybody else gets the same device as before.
		VkPhysicalDeviceRayTracingPipelineFeaturesKHR pipeline = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR };
		VkPhysicalDeviceRayQueryFeaturesKHR rayQuery = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR };
		rayQuery.pNext = &pipeline;
		VkPhysicalDeviceAccelerationStructureFeaturesKHR accelStruct = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR };
		if(mbRayTracingWanted)
		{
			std::string sReason;
			mbRayTracing = CheckRayTracing(sReason);
			if(mbRayTracing)	Log("  Ray tracing: on\n");
			else				Log("  Ray tracing: not possible, %s\n", sReason.c_str());
		}
		if(mbRayTracing)
		{
			for(const char *pExtension : gvRayTracingExtensions) mvDeviceExtensions.push_back(pExtension);
			mbDlssExtensions = AddDeviceExtensions(gvDlssExtensions, sizeof(gvDlssExtensions) / sizeof(gvDlssExtensions[0]));
			pipeline.rayTracingPipeline = VK_TRUE;
			rayQuery.rayQuery = VK_TRUE;
			accelStruct.accelerationStructure = VK_TRUE;
			accelStruct.pNext = &rayQuery;
			pipeline.pNext = features13.pNext;
			features13.pNext = &accelStruct;
			features12.bufferDeviceAddress = VK_TRUE;
			features12.runtimeDescriptorArray = VK_TRUE;
			features12.descriptorBindingPartiallyBound = VK_TRUE;
			features12.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
		}

		VkDeviceCreateInfo info = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
		info.pNext = &features;
		info.queueCreateInfoCount = 1;
		info.pQueueCreateInfos = &queueInfo;
		info.enabledExtensionCount = (uint32_t)mvDeviceExtensions.size();
		info.ppEnabledExtensionNames = mvDeviceExtensions.data();

		VkResult result = vkCreateDevice(mPhysicalDevice, &info, NULL, &mVkDevice);
		if(result != VK_SUCCESS)
		{
			Error("vkCreateDevice failed: %s\n", nvrhi::vulkan::resultToString(result));
			mVkDevice = VK_NULL_HANDLE;
			return false;
		}

		#define HPL_VULKAN_LOAD(name) name = (PFN_##name)vkGetDeviceProcAddr(mVkDevice, #name);
		HPL_VULKAN_DEVICE_FUNCTIONS(HPL_VULKAN_LOAD)
		#undef HPL_VULKAN_LOAD

		if(mbLowLatency)
		{
			VkSemaphoreTypeCreateInfo typeInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO };
			typeInfo.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
			VkSemaphoreCreateInfo semaphoreInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
			semaphoreInfo.pNext = &typeInfo;
			mlInputValue = 0;
			mbLowLatency = vkSetLatencySleepModeNV && vkLatencySleepNV && vkSetLatencyMarkerNV && vkGetLatencyTimingsNV &&
							vkCreateSemaphore(mVkDevice, &semaphoreInfo, NULL, &mInputSemaphore) == VK_SUCCESS;
		}

		vkGetDeviceQueue(mVkDevice, mlQueueFamily, 0, &mQueue);

		InitVulkanDispatcher((PFN_vkGetInstanceProcAddr)SDL_Vulkan_GetVkGetInstanceProcAddr(), mInstance, mVkDevice);

		nvrhi::vulkan::DeviceDesc desc;
		desc.errorCB = this;
		desc.instance = mInstance;
		desc.physicalDevice = mPhysicalDevice;
		desc.device = mVkDevice;
		desc.graphicsQueue = mQueue;
		desc.graphicsQueueIndex = (int)mlQueueFamily;
		desc.transferQueue = VK_NULL_HANDLE;
		desc.computeQueue = VK_NULL_HANDLE;
		desc.instanceExtensions = mvInstanceExtensions.data();
		desc.numInstanceExtensions = mvInstanceExtensions.size();
		desc.deviceExtensions = mvDeviceExtensions.data();
		desc.numDeviceExtensions = mvDeviceExtensions.size();
		desc.bufferDeviceAddressSupported = mbRayTracing;

		mpVulkanDevice = nvrhi::vulkan::createDevice(desc);
		if(!mpVulkanDevice)
		{
			Error("NVRHI could not use the Vulkan device\n");
			return false;
		}

		mpDevice = mpVulkanDevice;
		if(mbValidation) mpDevice = nvrhi::validation::createValidationLayer(mpDevice);
		return true;
	}

	//-----------------------------------------------------------------------

	bool cVulkanContext::CreateSwapchain()
	{
		mbSwapchainOutdated = false;

		VkSurfaceCapabilitiesKHR caps;
		VkResult result = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(mPhysicalDevice, mSurface, &caps);
		if(result != VK_SUCCESS)
		{
			Error("Could not get the surface capabilities: %s\n", nvrhi::vulkan::resultToString(result));
			return false;
		}

		VkExtent2D extent = caps.currentExtent;
		if(extent.width == UINT32_MAX)
		{
			int lW=0, lH=0;
			SDL_GetWindowSizeInPixels(mpWindow, &lW, &lH);
			extent.width = std::min(std::max((uint32_t)std::max(lW,0), caps.minImageExtent.width), caps.maxImageExtent.width);
			extent.height = std::min(std::max((uint32_t)std::max(lH,0), caps.minImageExtent.height), caps.maxImageExtent.height);
		}
		// Minimized
		if(extent.width == 0 || extent.height == 0) return false;

		uint32_t lNum = 0;
		vkGetPhysicalDeviceSurfaceFormatsKHR(mPhysicalDevice, mSurface, &lNum, NULL);
		std::vector<VkSurfaceFormatKHR> vFormats(lNum);
		vkGetPhysicalDeviceSurfaceFormatsKHR(mPhysicalDevice, mSurface, &lNum, vFormats.data());

		// The game writes display values, so the format must not be an sRGB one.
		nvrhi::Format format = nvrhi::Format::UNKNOWN;
		VkColorSpaceKHR colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
		mbWindowHdr = mbHdrWanted && HasWindowHdr();
		mbHdrActive = mbWindowHdr && std::any_of(vFormats.begin(), vFormats.end(), [](const VkSurfaceFormatKHR &aFormat)
						{ return aFormat.format == VK_FORMAT_A2B10G10R10_UNORM_PACK32 && aFormat.colorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT; });
		if(mbHdrActive)
		{
			format = nvrhi::Format::R10G10B10A2_UNORM;
			colorSpace = VK_COLOR_SPACE_HDR10_ST2084_EXT;
		}
		std::vector<nvrhi::Format> vWanted = { nvrhi::Format::BGRA8_UNORM, nvrhi::Format::RGBA8_UNORM };
		// Finer steps in the dark, if the screen has them.
		if(GetColorFormat() != nvrhi::Format::RGBA8_UNORM) vWanted.insert(vWanted.begin(), nvrhi::Format::R10G10B10A2_UNORM);
		for(nvrhi::Format wanted : vWanted)
		{
			for(const VkSurfaceFormatKHR &available : vFormats)
			{
				if(format == nvrhi::Format::UNKNOWN && available.format == nvrhi::vulkan::convertFormat(wanted) &&
					available.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
				{
					format = wanted;
				}
			}
		}
		if(format == nvrhi::Format::UNKNOWN)
		{
			Error("The window has no usable color format\n");
			return false;
		}

		vkGetPhysicalDeviceSurfacePresentModesKHR(mPhysicalDevice, mSurface, &lNum, NULL);
		std::vector<VkPresentModeKHR> vModes(lNum);
		vkGetPhysicalDeviceSurfacePresentModesKHR(mPhysicalDevice, mSurface, &lNum, vModes.data());
		VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
		if(!mbVsync)
		{
			if(std::find(vModes.begin(), vModes.end(), VK_PRESENT_MODE_IMMEDIATE_KHR) != vModes.end())
				presentMode = VK_PRESENT_MODE_IMMEDIATE_KHR;
			else if(std::find(vModes.begin(), vModes.end(), VK_PRESENT_MODE_MAILBOX_KHR) != vModes.end())
				presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
		}

		uint32_t lImages = std::max(caps.minImageCount + 1, 3u);
		if(caps.maxImageCount > 0) lImages = std::min(lImages, caps.maxImageCount);

		VkSwapchainCreateInfoKHR info = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
		info.surface = mSurface;
		info.minImageCount = lImages;
		info.imageFormat = nvrhi::vulkan::convertFormat(format);
		info.imageColorSpace = colorSpace;
		info.imageExtent = extent;
		info.imageArrayLayers = 1;
		info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
		info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
		info.preTransform = caps.currentTransform;
		info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
		if((caps.supportedCompositeAlpha & info.compositeAlpha) == 0)
			info.compositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
		info.presentMode = presentMode;
		info.clipped = VK_TRUE;

		// Borderless windows have no mode of their own.
		const bool bExclusive = (SDL_GetWindowFlags(mpWindow) & SDL_WINDOW_FULLSCREEN) && SDL_GetWindowFullscreenMode(mpWindow);
#ifdef _WIN32
		// Otherwise the driver decides on its own, also for borderless windows.
		VkSurfaceFullScreenExclusiveInfoEXT fullScreen = { VK_STRUCTURE_TYPE_SURFACE_FULL_SCREEN_EXCLUSIVE_INFO_EXT };
		fullScreen.fullScreenExclusive = bExclusive ? VK_FULL_SCREEN_EXCLUSIVE_ALLOWED_EXT : VK_FULL_SCREEN_EXCLUSIVE_DISALLOWED_EXT;
		if(mbFullScreenControl) info.pNext = &fullScreen;
#endif

		VkSwapchainLatencyCreateInfoNV latency = { VK_STRUCTURE_TYPE_SWAPCHAIN_LATENCY_CREATE_INFO_NV };
		latency.pNext = info.pNext;
		latency.latencyModeEnable = VK_TRUE;
		if(mbLowLatency) info.pNext = &latency;

		result = vkCreateSwapchainKHR(mVkDevice, &info, NULL, &mSwapchain);
		if(result != VK_SUCCESS)
		{
			Error("vkCreateSwapchainKHR failed: %s\n", nvrhi::vulkan::resultToString(result));
			mSwapchain = VK_NULL_HANDLE;
			return false;
		}
		// The new one knows nothing about the frame that was started with the old one.
		mbInputWaited = false;
		ApplyLowLatency();

		vkGetSwapchainImagesKHR(mVkDevice, mSwapchain, &lNum, NULL);
		std::vector<VkImage> vImages(lNum);
		vkGetSwapchainImagesKHR(mVkDevice, mSwapchain, &lNum, vImages.data());

		VkSemaphoreCreateInfo semaphoreInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
		mvImages.resize(lNum);
		for(uint32_t i=0; i<lNum; ++i)
		{
			nvrhi::TextureDesc desc;
			desc.width = extent.width;
			desc.height = extent.height;
			desc.format = format;
			desc.debugName = "Swapchain";
			desc.isShaderResource = false;
			desc.isRenderTarget = true;
			desc.initialState = nvrhi::ResourceStates::Present;
			desc.keepInitialState = true;

			mvImages[i].mpTexture = mpDevice->createHandleForNativeTexture(nvrhi::ObjectTypes::VK_Image,
											nvrhi::Object(vImages[i]), desc);
			mvImages[i].mpFramebuffer = mpDevice->createFramebuffer(
											nvrhi::FramebufferDesc().addColorAttachment(mvImages[i].mpTexture));
			vkCreateSemaphore(mVkDevice, &semaphoreInfo, NULL, &mvImages[i].mRenderDone);
		}

		mvAcquires.resize(lNum);
		for(cAcquire &acquire : mvAcquires)
		{
			acquire.mlSubmission = 0;
			vkCreateSemaphore(mVkDevice, &semaphoreInfo, NULL, &acquire.mSemaphore);
		}
		mlNextAcquire = 0;

		Log("  Vulkan swapchain: %dx%d, %d images, %s%s%s%s\n", extent.width, extent.height, lNum,
			presentMode == VK_PRESENT_MODE_FIFO_KHR ? "vsync" :
			(presentMode == VK_PRESENT_MODE_IMMEDIATE_KHR ? "no vsync" : "no vsync (mailbox)"),
			bExclusive ? ", exclusive full screen" : "",
			format == nvrhi::Format::R10G10B10A2_UNORM ? ", 10 bits per color" : "",
			mbHdrActive ? ", HDR" : mbHdrWanted ? ", no HDR because it is off or missing on this screen" : "");
		return true;
	}

	//-----------------------------------------------------------------------

	void cVulkanContext::DestroySwapchain()
	{
		for(cSwapchainImage &image : mvImages)
		{
			image.mpFramebuffer = nullptr;
			image.mpTexture = nullptr;
			vkDestroySemaphore(mVkDevice, image.mRenderDone, NULL);
		}
		mvImages.clear();

		for(cAcquire &acquire : mvAcquires) vkDestroySemaphore(mVkDevice, acquire.mSemaphore, NULL);
		mvAcquires.clear();

		// Finished command lists still hold references to the image views.
		if(mpDevice) mpDevice->runGarbageCollection();

		if(mSwapchain) vkDestroySwapchainKHR(mVkDevice, mSwapchain, NULL);
		mSwapchain = VK_NULL_HANDLE;
	}

	//-----------------------------------------------------------------------

}
