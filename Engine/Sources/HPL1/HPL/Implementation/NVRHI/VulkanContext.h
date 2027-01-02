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
#ifndef HPL_VULKAN_CONTEXT_H
#define HPL_VULKAN_CONTEXT_H

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>
#include <nvrhi/nvrhi.h>
#include <nvrhi/vulkan.h>

#include <SDL3/SDL.h>

#include "Graphics/LowLevelGraphics.h"

#include <string>
#include <vector>

namespace hpl {

	// All Vulkan functions this backend calls directly, NVRHI loads its own.
	#define HPL_VULKAN_GLOBAL_FUNCTIONS(F) \
		F(vkCreateInstance) F(vkEnumerateInstanceVersion) F(vkEnumerateInstanceLayerProperties) \
		F(vkEnumerateInstanceExtensionProperties)

	#define HPL_VULKAN_INSTANCE_FUNCTIONS(F) \
		F(vkDestroyInstance) F(vkEnumeratePhysicalDevices) F(vkGetPhysicalDeviceProperties) \
		F(vkGetPhysicalDeviceFeatures2) F(vkGetPhysicalDeviceQueueFamilyProperties) \
		F(vkGetPhysicalDeviceFormatProperties) F(vkGetPhysicalDeviceMemoryProperties2) F(vkEnumerateDeviceExtensionProperties) \
		F(vkCreateDevice) F(vkGetDeviceProcAddr) F(vkDestroySurfaceKHR) \
		F(vkGetPhysicalDeviceSurfaceSupportKHR) F(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) \
		F(vkGetPhysicalDeviceSurfaceFormatsKHR) F(vkGetPhysicalDeviceSurfacePresentModesKHR)

	#define HPL_VULKAN_DEVICE_FUNCTIONS(F) \
		F(vkDestroyDevice) F(vkGetDeviceQueue) F(vkDeviceWaitIdle) F(vkCreateSwapchainKHR) \
		F(vkDestroySwapchainKHR) F(vkGetSwapchainImagesKHR) F(vkAcquireNextImageKHR) \
		F(vkQueuePresentKHR) F(vkCreateSemaphore) F(vkDestroySemaphore) F(vkWaitSemaphores) \
		F(vkCreateQueryPool) F(vkDestroyQueryPool) F(vkResetQueryPool) F(vkCmdBeginQuery) \
		F(vkCmdEndQuery) F(vkGetQueryPoolResults) F(vkCmdClearAttachments) F(vkCmdPipelineBarrier2) F(vkCmdBlitImage) \
		F(vkSetLatencySleepModeNV) F(vkLatencySleepNV) F(vkSetLatencyMarkerNV) F(vkGetLatencyTimingsNV)

	/** Size of the arrays of textures and samplers for ray tracing */
	const uint32_t klRayTracingTextures = 4096;
	const uint32_t klRayTracingSamplers = 16;

	/**
	 * What NVRHI expects from the application: the Vulkan instance, the device
	 * and the swapchain.
	 */
	class cVulkanContext : private nvrhi::IMessageCallback
	{
	public:
		/** \param abRayTracing Turn on ray tracing if the GPU has it, see HasRayTracing. */
		explicit cVulkanContext(bool abRayTracing);
		~cVulkanContext();

		/**
		 * Checks if there is a GPU that can run this backend. Needs no window.
		 */
		static bool IsSupported();

		/**
		 * \param apWindow must have been created with SDL_WINDOW_VULKAN
		 */
		bool Init(SDL_Window *apWindow, bool abVsync);
		void Destroy();

		/** The size of the window changed, use a new swapchain for the next frame. */
		void InvalidateSwapchain(){ mbSwapchainOutdated = true; }
		void SetVsync(bool abX);
		/** Changes the format of all pictures, see GetColorFormat. \return false if the GPU can not do it */
		bool SetHdr(bool abX);
		/** 16 bits per color also without HDR, see GetColorFormat. \return false if the GPU can not do it */
		bool SetDeepColor();
		/** The window shows HDR right now. */
		bool IsHdrActive() const { return mbHdrActive; }
		/** For everything that the world and the menus are drawn into */
		nvrhi::Format GetColorFormat() const { return mbHdrWanted || mbDeepColor ? nvrhi::Format::RGBA16_UNORM : nvrhi::Format::RGBA8_UNORM; }

		/**
		 * Get the framebuffer of the next swapchain image. The commands that are
		 * submitted next wait for it.
		 * \return NULL if nothing can be shown now, for example when minimized.
		 */
		nvrhi::IFramebuffer* BeginPresent();
		/** Call before the last submit of the frame. */
		void SignalPresent();
		/**
		 * Shows the image.
		 * \param alSubmission The id of the submission that rendered to it.
		 */
		void EndPresent(uint64_t alSubmission);

		// NVIDIA Reflex, all of this does nothing without VK_NV_low_latency2.

		void SetLowLatency(eLowLatency aMode);
		/** \return eLowLatency_Off also if the driver does not have it */
		eLowLatency GetLowLatency() const { return mbLowLatency ? mLowLatency : eLowLatency_Off; }
		/** See iLowLevelGraphics::WaitForInput */
		void WaitForInput();
		void SetLatencyMarker(eLatencyMarker aMarker);
		/** \return See cRenderStats::mfLatency */
		float GetLatency();

		/** Wait until the submitted work with this id is done. */
		void WaitForSubmission(uint64_t alId);
		bool IsSubmissionDone(uint64_t alId);
		void WaitIdle();

		nvrhi::IDevice* GetDevice(){ return mpDevice; }
		nvrhi::Format GetDepthFormat() const { return mDepthFormat; }
		/** Ray queries, buffer addresses and big arrays of textures can be used. */
		bool HasRayTracing() const { return mbRayTracing; }
		bool SupportsRayPass(uint32_t alColorAttachments) const;
		/** What the NVIDIA driver needs for DLSS, only with ray tracing */
		bool HasDlssExtensions() const { return mbDlssExtensions; }
		int GetMaxSamples(int alWanted) const;
		float GetMaxAnisotropy() const { return mProperties.limits.maxSamplerAnisotropy; }
		int GetErrorCount() const { return mlErrorCount; }
		/** Everything is checked for errors, see PENUMBRA_VULKAN_VALIDATION. */
		bool HasValidation() const { return mbValidation; }
		const char* GetDeviceName() const { return mProperties.deviceName; }

		/** What this program uses and what it can use in MB. \return false if the driver does not tell */
		bool GetVideoMemory(float &afUsed, float &afLimit);
		/** \return How long the CPU waited for the GPU or the screen since the last call, in milliseconds */
		double TakeWaitTime();

		VkInstance GetVkInstance() const { return mInstance; }
		VkPhysicalDevice GetVkPhysicalDevice() const { return mPhysicalDevice; }
		VkDevice GetVkDevice() const { return mVkDevice; }
		static PFN_vkGetInstanceProcAddr GetInstanceProcAddr();

		#define HPL_VULKAN_DECLARE(name) PFN_##name name = nullptr;
		HPL_VULKAN_GLOBAL_FUNCTIONS(HPL_VULKAN_DECLARE)
		HPL_VULKAN_INSTANCE_FUNCTIONS(HPL_VULKAN_DECLARE)
		HPL_VULKAN_DEVICE_FUNCTIONS(HPL_VULKAN_DECLARE)
		#undef HPL_VULKAN_DECLARE

	private:
		void message(nvrhi::MessageSeverity aSeverity, const char* apText) override;
		static VKAPI_ATTR VkBool32 VKAPI_CALL DebugCallback(VkDebugUtilsMessageSeverityFlagBitsEXT aSeverity,
							VkDebugUtilsMessageTypeFlagsEXT aTypes,
							const VkDebugUtilsMessengerCallbackDataEXT *apData, void *apUserData);

		bool CreateInstance();
		bool PickPhysicalDevice(bool abLogReasons);
		bool CheckPhysicalDevice(VkPhysicalDevice aDevice, std::string &asReason);
		bool CheckRayTracing(std::string &asReason);
		/** Turns on the extensions if all of them are there. */
		bool AddDeviceExtensions(const char* const *apNames, size_t alNum);
		/** \return 0 if the GPU does not have it */
		uint32_t GetDeviceExtensionVersion(const char *apName);
		bool CreateDevice();
		bool CreateSwapchain();
		bool RecreateSwapchain();
		void DestroySwapchain();
		/** Tells the driver the mode for the current swapchain. */
		void ApplyLowLatency();
		/** The GPU can draw into pictures with 16 bits per color. */
		bool SupportsDeepColor() const;
		/** The screen with the window has HDR and it is turned on. */
		bool HasWindowHdr() const;

		bool mbValidation;
		bool mbRayTracingWanted;
		bool mbRayTracing;
		bool mbDlssExtensions;
		bool mbMemoryBudget;
		bool mbFullScreenControl;
		uint64_t mlWaitTime;
		int mlErrorCount;
		bool mbLibraryLoaded;

		SDL_Window *mpWindow;

		VkInstance mInstance;
		VkDebugUtilsMessengerEXT mDebugMessenger;
		VkSurfaceKHR mSurface;
		VkPhysicalDevice mPhysicalDevice;
		VkPhysicalDeviceProperties mProperties;
		uint32_t mlQueueFamily;
		bool mbQueueSupportsCompute = false;
		VkDevice mVkDevice;
		VkQueue mQueue;

		std::vector<const char*> mvInstanceExtensions;
		std::vector<const char*> mvDeviceExtensions;

		nvrhi::vulkan::DeviceHandle mpVulkanDevice;
		nvrhi::DeviceHandle mpDevice;
		nvrhi::Format mDepthFormat;

		struct cSwapchainImage
		{
			nvrhi::TextureHandle mpTexture;
			nvrhi::FramebufferHandle mpFramebuffer;
			VkSemaphore mRenderDone;
		};

		struct cAcquire
		{
			VkSemaphore mSemaphore;
			uint64_t mlSubmission;
		};

		bool mbVsync;
		bool mbDeepColor = false;
		bool mbHdrWanted = false;
		bool mbHdrActive = false;
		/** What HasWindowHdr said for the current swapchain */
		bool mbWindowHdr = false;
		VkSwapchainKHR mSwapchain;
		std::vector<cSwapchainImage> mvImages;
		std::vector<cAcquire> mvAcquires;
		size_t mlNextAcquire;
		uint32_t mlCurrentImage;
		bool mbSwapchainOutdated;

		bool mbLowLatency = false;
		bool mbLatencyTimings = false;
		eLowLatency mLowLatency = eLowLatency_Off;
		VkSemaphore mInputSemaphore = VK_NULL_HANDLE;
		uint64_t mlInputValue = 0;
		int mlLateInputs = 0;
		/** A number for every picture that is shown, 0 is not allowed */
		uint64_t mlLatencyFrame = 1;
		bool mbInputWaited = false;
		/** One bit for each marker that the current frame already has */
		unsigned int mlLatencyMarkers = 0;
	};

};
#endif // HPL_VULKAN_CONTEXT_H
