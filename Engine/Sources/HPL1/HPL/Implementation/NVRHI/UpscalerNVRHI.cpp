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
#include "Implementation/NVRHI/UpscalerNVRHI.h"

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cUpscalerNVRHI::cUpscalerNVRHI(cVulkanContext *apContext)
	{
		mpContext = apContext;
		mvScreenSize = mvSize = cVector2l(1,1);
		mMode = eDlssMode_Off;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cUpscalerNVRHI::Copy(nvrhi::ICommandList *apCommandList, nvrhi::ITexture *apSource, nvrhi::ITexture *apTarget)
	{
		const nvrhi::TextureDesc &source = apSource->getDesc(), &target = apTarget->getDesc();
		if(source.format == target.format)
		{
			apCommandList->copyTexture(apTarget, nvrhi::TextureSlice(), apSource, nvrhi::TextureSlice());
			return;
		}

		// NVRHI has no copy that changes the format.
		apCommandList->setTextureState(apSource, nvrhi::AllSubresources, nvrhi::ResourceStates::CopySource);
		apCommandList->setTextureState(apTarget, nvrhi::AllSubresources, nvrhi::ResourceStates::CopyDest);
		apCommandList->commitBarriers();
		// Ends the current pass.
		apCommandList->clearState();
		VkImageBlit blit = {};
		blit.srcSubresource = blit.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
		blit.srcOffsets[1] = { (int32_t)source.width, (int32_t)source.height, 1 };
		blit.dstOffsets[1] = { (int32_t)target.width, (int32_t)target.height, 1 };
		mpContext->vkCmdBlitImage(apCommandList->getNativeObject(nvrhi::ObjectTypes::VK_CommandBuffer),
								apSource->getNativeObject(nvrhi::ObjectTypes::VK_Image), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
								apTarget->getNativeObject(nvrhi::ObjectTypes::VK_Image), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
								1, &blit, VK_FILTER_NEAREST);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PROTECTED METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cUpscalerNVRHI::CreatePictures(nvrhi::Format aResultFormat)
	{
		nvrhi::IDevice *pDevice = mpContext->GetDevice();
		nvrhi::TextureDesc desc;
		desc.width = mvSize.x;
		desc.height = mvSize.y;
		desc.isRenderTarget = true;
		desc.keepInitialState = true;
		mpWorld = mpMotion = nullptr;

		// The same formats as for the screen, so that all pipelines fit.
		desc.format = mpContext->GetColorFormat();
		desc.initialState = nvrhi::ResourceStates::RenderTarget;
		desc.debugName = "World color";
		nvrhi::TextureHandle pColor = pDevice->createTexture(desc);
		desc.format = mpContext->GetDepthFormat();
		desc.isShaderResource = false;
		desc.initialState = nvrhi::ResourceStates::DepthWrite;
		desc.debugName = "World depth";
		nvrhi::TextureHandle pDepthTarget = pDevice->createTexture(desc);

		desc.isShaderResource = true;
		desc.initialState = nvrhi::ResourceStates::RenderTarget;
		desc.format = nvrhi::Format::R32_FLOAT;
		desc.debugName = "Upscaler depth";
		nvrhi::TextureHandle pDepth = pDevice->createTexture(desc);
		desc.format = nvrhi::Format::RG16_FLOAT;
		desc.debugName = "Upscaler motion";
		nvrhi::TextureHandle pMotion = pDevice->createTexture(desc);

		desc.width = mvScreenSize.x;
		desc.height = mvScreenSize.y;
		desc.format = aResultFormat;
		desc.isRenderTarget = false;
		desc.isUAV = true;
		desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
		desc.debugName = "Upscaler result";
		mpResult = pDevice->createTexture(desc);
		if(!pColor || !pDepthTarget || !pDepth || !pMotion || !mpResult) return false;

		mpWorld = pDevice->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(pColor).setDepthAttachment(pDepthTarget));
		mpMotion = pDevice->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(pDepth).addColorAttachment(pMotion));
		return mpWorld && mpMotion;
	}

	//-----------------------------------------------------------------------

}
