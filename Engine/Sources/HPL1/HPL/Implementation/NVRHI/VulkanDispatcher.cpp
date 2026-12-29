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
// A static NVRHI uses the Vulkan-Hpp function table of the application. It has to
// be defined in exactly one file, which is this one.
#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#include <vulkan/vulkan.hpp>

VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE

namespace hpl {

	void InitVulkanDispatcher(PFN_vkGetInstanceProcAddr apGetProc, VkInstance aInstance, VkDevice aDevice)
	{
		// In two steps, because the version with all three arguments is gone in newer versions of Vulkan-Hpp.
		VULKAN_HPP_DEFAULT_DISPATCHER.init(aInstance, apGetProc);
		VULKAN_HPP_DEFAULT_DISPATCHER.init(vk::Device(aDevice));
	}

}
