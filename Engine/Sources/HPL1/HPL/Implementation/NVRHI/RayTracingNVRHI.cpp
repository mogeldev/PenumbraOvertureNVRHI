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
#include "Implementation/NVRHI/RayTracingNVRHI.h"

#include "Graphics/Beam.h"
#include "Graphics/BillBoard.h"
#include "Graphics/Material.h"
#include "Graphics/Mesh.h"
#include "Graphics/ParticleEmitter3D.h"
#include "Graphics/ParticleSystem3D.h"
#include "Graphics/RenderList.h"
#include "Graphics/Renderer3D.h"
#include "Implementation/NVRHI/LowLevelGraphicsNVRHI.h"
#include "Implementation/NVRHI/TextureNVRHI.h"
#include "Implementation/NVRHI/VertexBufferNVRHI.h"
#include "Math/Math.h"
#include "Scene/Camera3D.h"
#include "Scene/MeshEntity.h"
#include "Scene/PortalContainer.h"
#include "Scene/SubMeshEntity.h"
#include "Scene/World3D.h"
#include "System/LowLevelSystem.h"

#include <nvrhi/utils.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace hpl {

	// Same reason as for cGeometryHeapNVRHI, the number of allocations is limited.
	static const uint64_t klPageSize = 32 * 1024 * 1024;

	// Particles further away than this are too small in reflections, in meters.
	static const float kfMaxSpriteDistance = 40.0f;
	// Characters that the camera does not see only move in shadows and reflections up to this distance.
	static const float kfMaxHiddenSkinDistance = 15.0f;

	// Part of the light that the dust in one meter of air sends on.
	static const float kfDust = 0.0015f;

	/** Of the upper left 3x3 part */
	static float GetDeterminant(const cMatrixf &aM)
	{
		return	aM.m[0][0] * (aM.m[1][1]*aM.m[2][2] - aM.m[1][2]*aM.m[2][1]) -
				aM.m[0][1] * (aM.m[1][0]*aM.m[2][2] - aM.m[1][2]*aM.m[2][0]) +
				aM.m[0][2] * (aM.m[1][0]*aM.m[2][1] - aM.m[1][1]*aM.m[2][0]);
	}

	//////////////////////////////////////////////////////////////////////////
	// TEXTURE ARRAY
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cTextureArrayNVRHI::Init(nvrhi::IDevice *apDevice)
	{
		mpDevice = apDevice;

		nvrhi::BindlessLayoutDesc desc;
		desc.visibility = nvrhi::ShaderType::Pixel;
		desc.maxCapacity = klRayTracingTextures;
		desc.registerSpaces = { nvrhi::BindingLayoutItem::Texture_SRV(0) };
		mpLayout = apDevice->createBindlessLayout(desc);
		return mpLayout != nullptr;
	}

	//-----------------------------------------------------------------------

	int cTextureArrayNVRHI::GetNumber(nvrhi::ITexture *apTexture)
	{
		auto it = m_mapNumbers.find(apTexture);
		if(it != m_mapNumbers.end()) return it->second;

		if(mvTextures.size() >= klRayTracingTextures)
		{
			static bool sbWarned = false;
			if(!sbWarned) Warning("Too many textures for ray tracing, only %d are possible\n", (int)klRayTracingTextures);
			sbWarned = true;
			return 0;
		}

		const int lNumber = (int)mvTextures.size();
		mvTextures.push_back(apTexture);
		m_mapNumbers[apTexture] = lNumber;
		mbOutdated = true;
		return lNumber;
	}

	//-----------------------------------------------------------------------

	nvrhi::IDescriptorTable* cTextureArrayNVRHI::GetTable(std::vector<nvrhi::ResourceHandle> &avReleased)
	{
		if(mbOutdated)
		{
			if(mpTable) avReleased.push_back(mpTable.Get());
			mpTable = mpDevice->createDescriptorTable(mpLayout);
			if(!mpTable) return nullptr;
			mpDevice->resizeDescriptorTable(mpTable, klRayTracingTextures, false);
			for(size_t i=0; i<mvTextures.size(); ++i)
				mpDevice->writeDescriptorTable(mpTable, nvrhi::BindingSetItem::Texture_SRV((uint32_t)i, mvTextures[i]));
			mbOutdated = false;
		}
		return mpTable;
	}

	//-----------------------------------------------------------------------

	void cTextureArrayNVRHI::Clear(std::vector<nvrhi::ResourceHandle> &avReleased)
	{
		for(const nvrhi::TextureHandle &pTexture : mvTextures) avReleased.push_back(pTexture.Get());
		if(mpTable) avReleased.push_back(mpTable.Get());
		mpTable = nullptr;
		mvTextures.clear();
		m_mapNumbers.clear();
		mbOutdated = true;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PASSES
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cRayPassNVRHI::Create(nvrhi::IDevice *apDevice, const char *apShader)
	{
		return mStage.Create(apDevice, apShader, eGpuProgramType_Fragment);
	}

	//-----------------------------------------------------------------------

	bool cRayPassNVRHI::Draw(const cRayPassContextNVRHI &aContext, nvrhi::IFramebuffer *apTarget, nvrhi::IBindingSet *apPictures,
							bool abKeepAlpha, bool abBlend, const nvrhi::Rect *apPart)
	{
		const nvrhi::FramebufferInfoEx &info = apTarget->getFramebufferInfo();
		if(!mpPipeline)
		{
			nvrhi::GraphicsPipelineDesc desc;
			desc.primType = nvrhi::PrimitiveType::TriangleList;
			desc.VS = aContext.mpVertexShader;
			desc.PS = mStage.mpShader;
			desc.bindingLayouts = { aContext.mpSceneLayout, aContext.mpTextureLayout, aContext.mpPictureLayout };
			desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
			desc.renderState.rasterState.multisampleEnable = info.sampleCount > 1;
			desc.renderState.depthStencilState.depthTestEnable = false;
			desc.renderState.depthStencilState.depthWriteEnable = false;
			if(abKeepAlpha)
				desc.renderState.blendState.targets[0].colorWriteMask = nvrhi::ColorMask::Red | nvrhi::ColorMask::Green | nvrhi::ColorMask::Blue;
			if(abBlend)
				desc.renderState.blendState.targets[0].enableBlend().setSrcBlend(nvrhi::BlendFactor::SrcAlpha).setDestBlend(nvrhi::BlendFactor::InvSrcAlpha);
			mpPipeline = aContext.mpDevice->createGraphicsPipeline(desc, info);
			if(!mpPipeline)
			{
				Error("Could not create the pipeline for ray tracing\n");
				return false;
			}
		}

		nvrhi::GraphicsState state;
		state.pipeline = mpPipeline;
		state.framebuffer = apTarget;
		state.bindings = { aContext.mpScene, aContext.mpTextures, apPictures };
		state.viewport.addViewport(info.getViewport());
		state.viewport.addScissorRect(apPart ? *apPart : nvrhi::Rect(info.getViewport()));
		aContext.mpCommandList->setGraphicsState(state);
		aContext.mpCommandList->draw(nvrhi::DrawArguments().setVertexCount(3));
		return true;
	}

	//-----------------------------------------------------------------------

	/** The pictures that a pass reads. NVRHI wants different numbers than in the layout of the scene. */
	static nvrhi::BindingSetHandle CreatePictureSet(nvrhi::IDevice *apDevice, nvrhi::IBindingLayout *apLayout,
													const std::array<nvrhi::ITexture*, 4> &avPictures)
	{
		nvrhi::BindingSetDesc desc;
		for(size_t i=0; i<avPictures.size(); ++i) desc.addItem(nvrhi::BindingSetItem::Texture_SRV((uint32_t)i + 4, avPictures[i]));
		return apDevice->createBindingSet(desc, apLayout);
	}

	/** For passes that only need two pictures */
	static nvrhi::BindingSetHandle CreatePictureSet(nvrhi::IDevice *apDevice, nvrhi::IBindingLayout *apLayout,
													nvrhi::ITexture *apFirst, nvrhi::ITexture *apSecond)
	{
		return CreatePictureSet(apDevice, apLayout, {{ apFirst, apSecond, apFirst, apSecond }});
	}

	static nvrhi::TextureHandle CreatePicture(nvrhi::IDevice *apDevice, int alWidth, int alHeight, const char *apName)
	{
		nvrhi::TextureDesc desc;
		desc.width = alWidth;
		desc.height = alHeight;
		desc.format = nvrhi::Format::RGBA16_FLOAT;
		desc.isRenderTarget = true;
		desc.initialState = nvrhi::ResourceStates::ShaderResource;
		desc.keepInitialState = true;
		desc.debugName = apName;
		return apDevice->createTexture(desc);
	}

	/**
	 * A pass can not read the picture that it draws into.
	 * \param aCopy Is made again if the size changes.
	 * \param apPart Only these pixels, NULL for all
	 */
	static nvrhi::ITexture* CopyPicture(const cRayPassContextNVRHI &aContext, nvrhi::ITexture *apPicture,
										nvrhi::TextureHandle &aCopy, const char *apName, const nvrhi::Rect *apPart=NULL)
	{
		const nvrhi::TextureDesc &source = apPicture->getDesc();
		if(!aCopy || aCopy->getDesc().width != source.width || aCopy->getDesc().height != source.height ||
			aCopy->getDesc().format != source.format)
		{
			nvrhi::TextureDesc desc;
			desc.width = source.width;
			desc.height = source.height;
			desc.format = source.format;
			desc.initialState = nvrhi::ResourceStates::ShaderResource;
			desc.keepInitialState = true;
			desc.debugName = apName;
			aCopy = aContext.mpDevice->createTexture(desc);
			if(!aCopy) return NULL;
		}
		nvrhi::TextureSlice slice;
		if(apPart)
		{
			slice.x = (uint32_t)apPart->minX;
			slice.y = (uint32_t)apPart->minY;
			slice.width = (uint32_t)apPart->width();
			slice.height = (uint32_t)apPart->height();
		}
		aContext.mpCommandList->copyTexture(aCopy, slice, apPicture, slice);
		return aCopy;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// INDIRECT LIGHT
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cIndirectLightNVRHI::cIndirectLightNVRHI()
	{
		mlFilterPasses = 1;
		mlWidth = mlHeight = 0;
		mlCurrent = 0;
		mlLastFrame = 0;
		mbHasLast = false;
	}

	//-----------------------------------------------------------------------

	bool cIndirectLightNVRHI::Init(nvrhi::IDevice *apDevice, const char *apTraceShader, int alFilterPasses)
	{
		mlFilterPasses = alFilterPasses;
		return mTracePass.Create(apDevice, apTraceShader) && mFilterPass.Create(apDevice, "RayIndirectFilter.frag");
	}

	//-----------------------------------------------------------------------

	bool cIndirectLightNVRHI::CreatePictures(const cRayPassContextNVRHI &aContext)
	{
		nvrhi::IDevice *pDevice = aContext.mpDevice;
		nvrhi::TextureHandle vLight[2], vSurface[2], vFiltered[2];
		for(int i=0; i<2; ++i)
		{
			vLight[i] = CreatePicture(pDevice, mlWidth, mlHeight, "Indirect light");
			vSurface[i] = CreatePicture(pDevice, mlWidth, mlHeight, "Indirect light surfaces");
			vFiltered[i] = CreatePicture(pDevice, mlWidth, mlHeight, "Filtered indirect light");
			if(!vLight[i] || !vSurface[i] || !vFiltered[i]) return false;

			mvTraced[i] = pDevice->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(vLight[i]).addColorAttachment(vSurface[i]));
			mvFiltered[i] = pDevice->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(vFiltered[i]));
			if(!mvTraced[i] || !mvFiltered[i]) return false;
		}
		for(int i=0; i<2; ++i)
		{
			mvInputs[i][0] = CreatePictureSet(pDevice, aContext.mpPictureLayout, vLight[i], vSurface[i]);
			mvInputs[i][1] = CreatePictureSet(pDevice, aContext.mpPictureLayout, vFiltered[0], vSurface[i]);
			mvInputs[i][2] = CreatePictureSet(pDevice, aContext.mpPictureLayout, vFiltered[1], vSurface[i]);
			for(int j=0; j<3; ++j) if(!mvInputs[i][j]) return false;
		}
		return true;
	}

	//-----------------------------------------------------------------------

	bool cIndirectLightNVRHI::BeginFrame(const cRayPassContextNVRHI &aContext, const cVector2f &avScreenSize, unsigned int alFrame)
	{
		const int lWidth = std::max(((int)avScreenSize.x + 1) / 2, 1);
		const int lHeight = std::max(((int)avScreenSize.y + 1) / 2, 1);

		mbHasLast = mlLastFrame + 1 == alFrame;
		if(lWidth != mlWidth || lHeight != mlHeight)
		{
			mlWidth = lWidth;
			mlHeight = lHeight;
			mbHasLast = false;
			if(!CreatePictures(aContext))
			{
				Error("Could not create the pictures for the indirect light\n");
				// Try again in the next frame.
				mlWidth = mlHeight = 0;
				return false;
			}
		}
		mlLastFrame = alFrame;
		mlCurrent = 1 - mlCurrent;
		return true;
	}

	//-----------------------------------------------------------------------

	void cIndirectLightNVRHI::Trace(const cRayPassContextNVRHI &aContext, nvrhi::IBindingSet *apPictures)
	{
		mTracePass.Draw(aContext, mvTraced[mlCurrent], apPictures);
	}

	void cIndirectLightNVRHI::Filter(const cRayPassContextNVRHI &aContext, int alPass)
	{
		// The number of passes is odd, so the last one writes the first picture.
		mFilterPass.Draw(aContext, mvFiltered[alPass % 2], mvInputs[mlCurrent][alPass == 0 ? 0 : 1 + (alPass - 1) % 2]);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// MODERN LIGHT
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cModernLightNVRHI::cModernLightNVRHI()
	{
		mlWidth = mlHeight = 0;
		mlCurrent = 0;
		mlLastFrame = 0;
		mlLastTime = 0;
		mfAdaptation = 1;
	}

	//-----------------------------------------------------------------------

	bool cModernLightNVRHI::Init(nvrhi::IDevice *apDevice)
	{
		return mExposurePass.Create(apDevice, "RayExposure.frag") && mToneMappingPass.Create(apDevice, "RayToneMapping.frag");
	}

	//-----------------------------------------------------------------------

	bool cModernLightNVRHI::CreatePictures(const cRayPassContextNVRHI &aContext)
	{
		nvrhi::IDevice *pDevice = aContext.mpDevice;
		nvrhi::TextureHandle pLight = CreatePicture(pDevice, mlWidth, mlHeight, "Modern light");
		if(!pLight) return false;
		mpLight = pDevice->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(pLight));
		if(!mpLight) return false;
		for(int i=0; i<2; ++i)
		{
			nvrhi::TextureHandle pExposure = CreatePicture(pDevice, 1, 1, "Exposure");
			if(!pExposure) return false;
			mvExposure[i] = pDevice->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(pExposure));
			mvInputs[i] = CreatePictureSet(pDevice, aContext.mpPictureLayout, pLight, pExposure);
			if(!mvExposure[i] || !mvInputs[i]) return false;
		}
		return true;
	}

	//-----------------------------------------------------------------------

	bool cModernLightNVRHI::BeginFrame(const cRayPassContextNVRHI &aContext, const cVector2f &avScreenSize, unsigned int alFrame)
	{
		const int lWidth = std::max((int)avScreenSize.x, 1);
		const int lHeight = std::max((int)avScreenSize.y, 1);

		bool bHasLast = mlLastFrame + 1 == alFrame;
		if(lWidth != mlWidth || lHeight != mlHeight)
		{
			mlWidth = lWidth;
			mlHeight = lHeight;
			bHasLast = false;
			if(!CreatePictures(aContext))
			{
				Error("Could not create the pictures for the modern light\n");
				// Try again in the next frame.
				mlWidth = mlHeight = 0;
				return false;
			}
		}

		// Two thirds of the way in this time, like eyes but a bit faster
		const float fSeconds = 0.7f;
		const unsigned long lTime = GetApplicationTime();
		mfAdaptation = bHasLast ? 1.0f - std::exp(-(float)(lTime - mlLastTime) / (fSeconds * 1000.0f)) : 1.0f;
		mlLastTime = lTime;
		mlLastFrame = alFrame;
		mlCurrent = 1 - mlCurrent;

		// Alpha is 0 where nothing is drawn.
		aContext.mpCommandList->clearTextureFloat(mpLight->getDesc().colorAttachments[0].texture, nvrhi::AllSubresources, nvrhi::Color(0.0f));
		return true;
	}

	//-----------------------------------------------------------------------

	bool cModernLightNVRHI::Finish(const cRayPassContextNVRHI &aContext, nvrhi::IFramebuffer *apFramebuffer)
	{
		return mExposurePass.Draw(aContext, mvExposure[mlCurrent], mvInputs[1 - mlCurrent]) &&
				mToneMappingPass.Draw(aContext, apFramebuffer, mvInputs[mlCurrent], true);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// LIGHT BEAMS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cLightBeamsNVRHI::Init(nvrhi::IDevice *apDevice)
	{
		return mTracePass.Create(apDevice, "RayBeamsTrace.frag") && mFilterPass.Create(apDevice, "RayBeamsFilter.frag") &&
				mDrawPass.Create(apDevice, "RayBeams.frag");
	}

	//-----------------------------------------------------------------------

	bool cLightBeamsNVRHI::CreatePictures(const cRayPassContextNVRHI &aContext)
	{
		nvrhi::IDevice *pDevice = aContext.mpDevice;
		for(int i=0; i<2; ++i)
		{
			nvrhi::TextureHandle pLight = CreatePicture(pDevice, mlWidth, mlHeight, "Light beams");
			nvrhi::TextureHandle pDepth = CreatePicture(pDevice, mlWidth, mlHeight, "Light beams depth");
			if(!pLight || !pDepth) return false;
			mvTraced[i] = pDevice->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(pLight).addColorAttachment(pDepth));
			if(!mvTraced[i]) return false;
		}
		nvrhi::TextureHandle pFiltered = CreatePicture(pDevice, mlWidth, mlHeight, "Filtered light beams");
		if(!pFiltered) return false;
		mpFiltered = pDevice->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(pFiltered));
		return mpFiltered != nullptr;
	}

	//-----------------------------------------------------------------------

	bool cLightBeamsNVRHI::BeginFrame(const cRayPassContextNVRHI &aContext, int alWidth, int alHeight, unsigned int alFrame)
	{
		mbHasLast = mlLastFrame + 1 == alFrame;
		if(alWidth != mlWidth || alHeight != mlHeight)
		{
			mlWidth = alWidth;
			mlHeight = alHeight;
			mbHasLast = false;
			if(!CreatePictures(aContext))
			{
				Error("Could not create the pictures for the light beams\n");
				// Try again in the next frame.
				mlWidth = mlHeight = 0;
				return false;
			}
		}
		mlLastFrame = alFrame;
		mlCurrent = 1 - mlCurrent;
		return true;
	}

	//-----------------------------------------------------------------------

	nvrhi::ITexture* cLightBeamsNVRHI::CopyPicture(const cRayPassContextNVRHI &aContext, nvrhi::ITexture *apPicture)
	{
		return hpl::CopyPicture(aContext, apPicture, mpCopy, "Picture without light beams");
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// ANTI ALIASING
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cAntiAliasingNVRHI::cAntiAliasingNVRHI()
	{
		mlCurrent = 0;
		mlLastFrame = 0;
		mbHasLast = false;
	}

	//-----------------------------------------------------------------------

	bool cAntiAliasingNVRHI::Init(nvrhi::IDevice *apDevice)
	{
		return mMixPass.Create(apDevice, "RayAntiAliasing.frag") && mCopyPass.Create(apDevice, "RayAntiAliasingCopy.frag");
	}

	//-----------------------------------------------------------------------

	bool cAntiAliasingNVRHI::CreatePictures(const cRayPassContextNVRHI &aContext)
	{
		const nvrhi::TextureDesc &desc = mpPicture->getDesc();
		for(int i=0; i<2; ++i)
		{
			nvrhi::TextureHandle pMixed = CreatePicture(aContext.mpDevice, desc.width, desc.height, "Smooth picture");
			if(!pMixed) return false;
			mvMixed[i] = aContext.mpDevice->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(pMixed));
			mvInputs[i] = CreatePictureSet(aContext.mpDevice, aContext.mpPictureLayout, mpPicture, pMixed);
			if(!mvMixed[i] || !mvInputs[i]) return false;
		}
		return true;
	}

	//-----------------------------------------------------------------------

	bool cAntiAliasingNVRHI::BeginFrame(const cRayPassContextNVRHI &aContext, nvrhi::ITexture *apPicture, unsigned int alFrame)
	{
		mbHasLast = mlLastFrame + 1 == alFrame;
		// The backend has a new one when the size changes.
		if(mpPicture != apPicture)
		{
			mpPicture = apPicture;
			mbHasLast = false;
			if(!CreatePictures(aContext))
			{
				Error("Could not create the pictures for the anti aliasing\n");
				// Try again in the next frame.
				mpPicture = nullptr;
				return false;
			}
		}
		mlLastFrame = alFrame;
		mlCurrent = 1 - mlCurrent;
		return true;
	}

	//-----------------------------------------------------------------------

	bool cAntiAliasingNVRHI::Draw(const cRayPassContextNVRHI &aContext, nvrhi::IFramebuffer *apFramebuffer)
	{
		return mMixPass.Draw(aContext, mvMixed[mlCurrent], mvInputs[1 - mlCurrent]) &&
				mCopyPass.Draw(aContext, apFramebuffer, mvInputs[mlCurrent], true);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// BLOOM
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cBloomNVRHI::Init(nvrhi::IDevice *apDevice)
	{
		return mStartPass.Create(apDevice, "RayBloomStart.frag") && mDownPass.Create(apDevice, "RayBloomDown.frag") &&
				mUpPass.Create(apDevice, "RayBloomUp.frag") && mDrawPass.Create(apDevice, "RayBloom.frag");
	}

	//-----------------------------------------------------------------------

	bool cBloomNVRHI::CreatePictures(const cRayPassContextNVRHI &aContext)
	{
		mvDown.clear();
		mvUp.clear();
		mvDownInputs.clear();
		mvUpInputs.clear();

		nvrhi::IDevice *pDevice = aContext.mpDevice;
		int lWidth = (int)mpCopy->getDesc().width, lHeight = (int)mpCopy->getDesc().height;
		// The smallest one always has about the same size, so the light spreads equally far on every screen.
		const int lSteps = std::min(std::max((int)std::lround(std::log2((float)lHeight / 22.5f)), 2), 8);

		std::vector<nvrhi::TextureHandle> vDown, vUp;
		for(int i=0; i<lSteps; ++i)
		{
			lWidth = (lWidth + 1) / 2;
			lHeight = (lHeight + 1) / 2;
			vDown.push_back(CreatePicture(pDevice, lWidth, lHeight, "Bloom down"));
			if(!vDown[i]) return false;
			mvDown.push_back(pDevice->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(vDown[i])));
			mvDownInputs.push_back(CreatePictureSet(pDevice, aContext.mpPictureLayout, i == 0 ? mpCopy : vDown[i-1], i == 0 ? mpCopy : vDown[i-1]));
			if(!mvDown[i] || !mvDownInputs[i]) return false;
			if(i == lSteps - 1) break;

			vUp.push_back(CreatePicture(pDevice, lWidth, lHeight, "Bloom up"));
			if(!vUp[i]) return false;
			mvUp.push_back(pDevice->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(vUp[i])));
			if(!mvUp[i]) return false;
		}
		for(size_t i=0; i<vUp.size(); ++i)
		{
			mvUpInputs.push_back(CreatePictureSet(pDevice, aContext.mpPictureLayout, vDown[i], i + 1 < vUp.size() ? vUp[i+1] : vDown[i+1]));
			if(!mvUpInputs[i]) return false;
		}
		mpDrawInputs = CreatePictureSet(pDevice, aContext.mpPictureLayout, mpCopy, vUp[0]);
		return mpDrawInputs != nullptr;
	}

	//-----------------------------------------------------------------------

	bool cBloomNVRHI::Draw(const cRayPassContextNVRHI &aContext, nvrhi::ITexture *apPicture, nvrhi::IFramebuffer *apFramebuffer)
	{
		const nvrhi::TextureHandle pLastCopy = mpCopy;
		if(!CopyPicture(aContext, apPicture, mpCopy, "Picture without bloom")) return false;
		if(mpCopy != pLastCopy && !CreatePictures(aContext))
		{
			Error("Could not create the pictures for the bloom\n");
			// Try again in the next frame.
			mpCopy = nullptr;
			return false;
		}

		for(size_t i=0; i<mvDown.size(); ++i)
			if(!(i == 0 ? mStartPass : mDownPass).Draw(aContext, mvDown[i], mvDownInputs[i])) return false;
		for(size_t i=mvUp.size(); i-- > 0;)
			if(!mUpPass.Draw(aContext, mvUp[i], mvUpInputs[i])) return false;
		return mDrawPass.Draw(aContext, apFramebuffer, mpDrawInputs, true);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cRayTracingNVRHI::cRayTracingNVRHI(cLowLevelGraphicsNVRHI *apGraphics) : mDlss(apGraphics->GetContext()), mFsr(apGraphics->GetContext())
	{
		mLastCamera = cRayCamera();
		mConstants = cRayConstants();
		mvJitter = cVector2f(0,0);
		mpUpscaler = NULL;
		mbAntiAliasing = false;
		mlLastUpscaledFrame = 0;
		mbDrawn = false;
		mpGraphics = apGraphics;
		mlSceneCapacity = 0;
		mInstanceBuffer = { nullptr, sizeof(cRayInstance), "Ray instances" };
		mLightBuffer = { nullptr, sizeof(cRayLight), "Ray lights" };
		mLightListBuffer = { nullptr, sizeof(uint32_t), "Ray light lists" };
		mbLogged = false;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cRayTracingNVRHI::Init()
	{
		nvrhi::IDevice *pDevice = mpGraphics->GetDevice();

		if(!mVertexStage.Create(pDevice, "Present.vert", eGpuProgramType_Vertex) ||
			!mLitPass.Create(pDevice, "RayLitObjects.frag") || !mModernLitPass.Create(pDevice, "RayLitObjects.frag") ||
			!mWaterPass.Create(pDevice, "RayWater.frag") || !mParticlePass.Create(pDevice, "RayParticles.frag") || !mIndirectLight.Init(pDevice, "RayIndirectTrace.frag", 3) ||
			!mReflections.Init(pDevice, "RayReflectionTrace.frag", 1) || !mModernLight.Init(pDevice) ||
			!mLightBeams.Init(pDevice) || !mAntiAliasing.Init(pDevice) || !mBloom.Init(pDevice) ||
			!mMotionPass.Create(pDevice, "RayMotion.frag")) return false;

		// The seven-output shader is optional, even on a ray tracing device.
		mbReconstructionReady = mpGraphics->GetContext()->HasDlssExtensions() && mpGraphics->GetContext()->SupportsRayPass(7) &&
			mReconstructionPass.Create(pDevice, "RayReconstruction.frag") &&
			mReconstructionResolvePass.Create(pDevice, "RayReconstructionResolve.frag");

		nvrhi::TextureHandle pParticles = CreatePicture(pDevice, klRayTracingParticleRowSize, klRayTracingParticleRows, "Particle light");
		if(!pParticles) return false;
		mpParticleTarget = pDevice->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(pParticles));
		if(!mpParticleTarget) return false;

		nvrhi::BindingLayoutDesc desc;
		desc.visibility = nvrhi::ShaderType::Pixel;
		desc.bindings = {
			nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
			nvrhi::BindingLayoutItem::RayTracingAccelStruct(0),
			nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1),
			nvrhi::BindingLayoutItem::StructuredBuffer_SRV(2),
			nvrhi::BindingLayoutItem::StructuredBuffer_SRV(3),
			// 4 to 7 are the pictures of the passes.
			nvrhi::BindingLayoutItem::Texture_SRV(8),
			nvrhi::BindingLayoutItem::Texture_SRV(9),
			nvrhi::BindingLayoutItem::Sampler(0).setSize(klRayTracingSamplers)
		};
		mpLayout = pDevice->createBindingLayout(desc);
		mpConstants = pDevice->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(cRayConstants), "Ray constants", 1024));

		desc.bindings = {
			nvrhi::BindingLayoutItem::Texture_SRV(4), nvrhi::BindingLayoutItem::Texture_SRV(5),
			nvrhi::BindingLayoutItem::Texture_SRV(6), nvrhi::BindingLayoutItem::Texture_SRV(7)
		};
		mpPictureLayout = pDevice->createBindingLayout(desc);
		return mpLayout && mpPictureLayout && mpConstants && mTextures.Init(pDevice);
	}

	//-----------------------------------------------------------------------

	// NVRHI waits for uploaded geometry, but not with the access that builds need to read vertices and indices.
	static void WaitForGeometry(cVulkanContext *apContext, nvrhi::ICommandList *apCommandList)
	{
		VkMemoryBarrier2 barrier = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
		barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
		barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
		barrier.dstStageMask = VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
		barrier.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT;
		VkDependencyInfo info = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
		info.memoryBarrierCount = 1;
		info.pMemoryBarriers = &barrier;
		// This is not allowed while something is drawn.
		apCommandList->clearState();
		apContext->vkCmdPipelineBarrier2(apCommandList->getNativeObject(nvrhi::ObjectTypes::VK_CommandBuffer), &info);
	}

	//-----------------------------------------------------------------------

	// NVRHI's AccelStructRead barrier covers compute and ray tracing shaders, but our queries run in fragment shaders.
	static void RaySceneBarrier(cVulkanContext *apContext, nvrhi::ICommandList *apCommands, bool abBeforeBuild)
	{
		VkMemoryBarrier2 barrier = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
		barrier.srcStageMask = abBeforeBuild ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
		barrier.dstStageMask = abBeforeBuild ? VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR : VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
		barrier.srcAccessMask = abBeforeBuild ? VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR : VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
		barrier.dstAccessMask = abBeforeBuild ? VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR : VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR;
		VkDependencyInfo info = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
		info.memoryBarrierCount = 1;
		info.pMemoryBarriers = &barrier;
		apContext->vkCmdPipelineBarrier2(apCommands->getNativeObject(nvrhi::ObjectTypes::VK_CommandBuffer), &info);
	}

	//-----------------------------------------------------------------------

	bool cRayTracingNVRHI::DrawLitObjects(cWorld3D *apWorld, cRenderSettings *apSettings)
	{
		nvrhi::ICommandList *pCommandList = mpGraphics->GetCommandList();

		mSectors.Update(apWorld);
		CollectLightData(apWorld);
		WaitForGeometry(mpGraphics->GetContext(), pCommandList);
		RaySceneBarrier(mpGraphics->GetContext(), pCommandList, true);
		CollectObjects(apWorld, apSettings);
		if(mvInstances.empty()) return false;
		SetSky(apSettings);

		if(!BuildScene()) return false;
		RaySceneBarrier(mpGraphics->GetContext(), pCommandList, false);
		if(!Upload(mInstanceBuffer, mvInstances.data(), mvInstances.size()*sizeof(cRayInstance)) ||
			!Upload(mLightBuffer, mvLights.data(), mvLights.size()*sizeof(cRayLight)) ||
			!Upload(mLightListBuffer, mvLightLists.data(), mvLightLists.size()*sizeof(uint32_t))) return false;

		nvrhi::IDescriptorTable *pTextures = mTextures.GetTable(mvReleasedResources);
		if(!pTextures) return false;

		if(!mpBindings)
		{
			nvrhi::BindingSetDesc desc;
			desc.bindings = {
				nvrhi::BindingSetItem::ConstantBuffer(0, mpConstants),
				nvrhi::BindingSetItem::RayTracingAccelStruct(0, mpScene),
				nvrhi::BindingSetItem::StructuredBuffer_SRV(1, mInstanceBuffer.mpBuffer),
				nvrhi::BindingSetItem::StructuredBuffer_SRV(2, mLightBuffer.mpBuffer),
				nvrhi::BindingSetItem::StructuredBuffer_SRV(3, mLightListBuffer.mpBuffer),
				nvrhi::BindingSetItem::Texture_SRV(8, mpGraphics->GetParticleLight()),
				nvrhi::BindingSetItem::Texture_SRV(9, mpSky ? mpSky.Get() : mpGraphics->GetBlackCube())
			};
			for(uint32_t i=0; i<klRayTracingSamplers; ++i)
				desc.addItem(nvrhi::BindingSetItem::Sampler(0, mvSamplers[i < mvSamplers.size() ? i : 0]).setArrayElement(i));
			mpBindings = mpGraphics->GetDevice()->createBindingSet(desc, mpLayout);
			if(!mpBindings) return false;
		}

		////////////////////////////////
		// Camera
		cCamera3D *pCamera = apSettings->mpCamera;
		const cMatrixf mtxCamera = cMath::MatrixInverse(pCamera->GetViewMatrix());
		const cMatrixf &mtxProjection = pCamera->GetProjectionMatrix();
		const cVector2f vScreenSize = mpGraphics->GetScreenSize();
		const cVector2f vRaySize = mbReconstructing ?
			cVector2f((float)mDlss.GetInputSize().x, (float)mDlss.GetInputSize().y) : vScreenSize;

		cRayConstants &constants = mConstants;
		constants = cRayConstants();
		for(int i=0; i<3; ++i)
		{
			constants.mCamera.mvRight[i] = mtxCamera.m[i][0];
			constants.mCamera.mvUp[i] = mtxCamera.m[i][1];
			constants.mCamera.mvBack[i] = mtxCamera.m[i][2];
			constants.mCamera.mvPosition[i] = mtxCamera.m[i][3];
		}
		constants.mCamera.mvProjection[0] = mtxProjection.m[0][0];
		constants.mCamera.mvProjection[1] = mtxProjection.m[1][1];
		constants.mCamera.mvProjection[2] = mtxProjection.m[0][2];
		constants.mCamera.mvProjection[3] = mtxProjection.m[1][2];
		constants.mvView[0] = pCamera->GetNearClipPlane();
		constants.mvView[1] = pCamera->GetFarClipPlane();
		constants.mvView[2] = vRaySize.x;
		constants.mvView[3] = vRaySize.y;
		constants.mvCounts[2] = apSettings->mShowShadows == eRendererShowShadows_All ? eRayMask_StaticShadow | eRayMask_DynamicShadow :
								apSettings->mShowShadows == eRendererShowShadows_Static ? eRayMask_StaticShadow : 0;

		const cRayPassContextNVRHI context = GetContext(pTextures);
		const bool bIndirectLight = (GetIndirectLight() || GetModernLight()) &&
									mIndirectLight.BeginFrame(context, vRaySize, mpGraphics->GetFrame());
		const bool bModernLight = GetModernLight() && bIndirectLight &&
									mModernLight.BeginFrame(context, vScreenSize, mpGraphics->GetFrame());
		if(mbReconstructing && !bModernLight)
		{
			mbReconstructionReady = false;
			return false;
		}
		const bool bReflections = GetReflections() && (mbReconstructing || mReflections.BeginFrame(context, vRaySize, mpGraphics->GetFrame()));
		constants.mLastCamera = mLastCamera;
		constants.mvEffects[0] = GetSoftShadows() ? 1 : 0;
		constants.mvEffects[1] = bIndirectLight ? 1 : 0;
		constants.mvEffects[2] = mpGraphics->GetFrame();
		constants.mvEffects[3] = bIndirectLight && mIndirectLight.HasLast() ? 1 : 0;
		const cIndirectLightNVRHI &pictures = bIndirectLight ? mIndirectLight : mReflections;
		constants.mvIndirectSize[0] = pictures.GetWidth();
		constants.mvIndirectSize[1] = pictures.GetHeight();
		constants.mvLook[0] = bModernLight ? 1.0f : 0.0f;
		constants.mvLook[1] = mModernLight.GetAdaptation();
		constants.mvJitter[0] = mvJitter.x;
		constants.mvJitter[1] = mvJitter.y;
		// The pictures that are put together have more details than one of them.
		constants.mvJitter[3] = mpUpscaler ? 0.7f * mpUpscaler->GetScale() : mbAntiAliasing ? 0.7f : 0.0f;
		constants.mvMirror[0] = bReflections ? 1.0f : 0.0f;
		constants.mvMirror[1] = bReflections && mReflections.HasLast() ? 1.0f : 0.0f;
		constants.mvMirror[3] = mbHasTransparent ? 1.0f : 0.0f;
		constants.mvLook[2] = apSettings->mfFogStart;
		constants.mvLook[3] = apSettings->mfFogEnd;
		constants.mvFog[0] = apSettings->mFogColor.r;
		constants.mvFog[1] = apSettings->mFogColor.g;
		constants.mvFog[2] = apSettings->mFogColor.b;
		constants.mvFog[3] = apSettings->mbFogActive ? 1.0f : 0.0f;
		constants.mvMirror[2] = (float)(GetApplicationTime() % 3600000) / 1000.0f;
		constants.mvCounts[0] = (uint32_t)mvChangedLights.size();
		constants.mvCounts[3] = (uint32_t)mvLights.size();
		// The rows are at the end of the lists, see CollectObjects.
		constants.mvParticles[0] = (uint32_t)(mvLightLists.size() - mvParticleRows.size());
		constants.mvParticles[1] = bModernLight && GetBetterWater() ? 1 : 0;
		constants.mvParticles[2] = (uint32_t)(mvParticleRows.size() / 3);
		constants.mvParticles[3] = mlBeamLights;
		std::copy(mvSky, mvSky + 4, constants.mvSky);
		for(size_t i=0; i<mvChangedLights.size(); ++i)
		{
			const cLastLight &light = mvChangedLights[i].first;
			for(int j=0; j<3; ++j) constants.mvChangedLights[i][j] = light.mvPosition.v[j];
			constants.mvChangedLights[i][3] = light.mfRange;
			constants.mvLightChanges[i][0] = mvChangedLights[i].second;
		}
		mLastCamera = constants.mCamera;
		PrepareShaders();

		auto filter = [&](cIndirectLightNVRHI &aPictures)
		{
			for(int i=0; i<aPictures.GetFilterPasses(); ++i)
			{
				constants.mvIndirectSize[2] = 1u << i;
				// The filter also takes out single very bright pixels of the reflections.
				constants.mvIndirectSize[3] = &aPictures == &mReflections ? 1u : 0u;
				pCommandList->writeBuffer(mpConstants, &constants, sizeof(constants));
				aPictures.Filter(context, i);
			}
		};
		nvrhi::ITexture *pIndirect = NULL, *pIndirectSurfaces = NULL, *pReflections = NULL, *pReflectionSurfaces = NULL;
		if(bIndirectLight)
		{
			mIndirectLight.Trace(context, GetPictureSet(mIndirectLight.GetLastLight(), mIndirectLight.GetLastSurfaces(), NULL, NULL));
			filter(mIndirectLight);
			pIndirect = mIndirectLight.GetLight();
			pIndirectSurfaces = mIndirectLight.GetSurfaces();
		}
		// Before the reflections, they show the particles too.
		if(bModernLight && !mvParticleRows.empty()) LightParticles(context, GetPictureSet(pIndirect, pIndirectSurfaces, NULL, NULL));
		if(bReflections && !mbReconstructing)
		{
			mReflections.Trace(context, GetPictureSet(mReflections.GetLastLight(), mReflections.GetLastSurfaces(), pIndirect, pIndirectSurfaces));
			filter(mReflections);
			pReflections = mReflections.GetLight();
			pReflectionSurfaces = mReflections.GetSurfaces();
		}

		nvrhi::IBindingSet *pPictures = GetPictureSet(pIndirect, pIndirectSurfaces, pReflections, pReflectionSurfaces);
		if(bModernLight)
		{
			if(mbReconstructing)
			{
				nvrhi::IFramebuffer *pGuides = mDlss.GetReconstructionTarget();
				mbReconstructionReady = mReconstructionPass.Draw(context, pGuides, pPictures);
				if(!mbReconstructionReady) return false;
				cUpscalerFrame frame = GetUpscalerFrame(false);
				frame.mpView = &pCamera->GetViewMatrix();
				frame.mpProjection = &mtxProjection;
				nvrhi::ITexture *pResult = mDlss.Draw(pCommandList, frame);
				// On an evaluation failure display the original light for this frame.
				nvrhi::ITexture *pLight = pGuides->getDesc().colorAttachments[0].texture;
				constants.mvView[2] = vScreenSize.x;
				constants.mvView[3] = vScreenSize.y;
				PrepareShaders();
				mbReconstructionReady = mReconstructionResolvePass.Draw(context, mModernLight.GetTarget(),
						GetPictureSet(pResult ? pResult : pLight, pLight, NULL, NULL));
				if(!mbReconstructionReady) return false;
				// Fog, transparency and water use the normal, unjittered display camera.
				constants.mvJitter[0] = constants.mvJitter[1] = 0;
				pCommandList->writeBuffer(mpConstants, &constants, sizeof(constants));
			}
			else if(!mModernLitPass.Draw(context, mModernLight.GetTarget(), pPictures)) return false;
			if(!mModernLight.Finish(context, mpGraphics->GetFramebuffer())) return false;
			// For everything that the normal renderer draws over it
			mpGraphics->SetExposure(mModernLight.GetExposure());

			// The size is the one of the indirect light, its surfaces save the rays for the depth.
			if(GetLightBeams() && !mvLights.empty() &&
				mLightBeams.BeginFrame(context, mIndirectLight.GetWidth(), mIndirectLight.GetHeight(), mpGraphics->GetFrame()))
			{
				constants.mvBeams[0] = kfDust;
				constants.mvBeams[1] = mbReconstructing ? 0.0f : 1.0f;
				constants.mvBeams[2] = mLightBeams.HasLast() ? 1.0f : 0.0f;
				pCommandList->writeBuffer(mpConstants, &constants, sizeof(constants));
				mbBeams = mLightBeams.Trace(context, GetPictureSet(mLightBeams.GetLastTraced(0), mLightBeams.GetLastTraced(1), pIndirectSurfaces, NULL)) &&
						mLightBeams.Filter(context, GetPictureSet(mLightBeams.GetTraced(0), mLightBeams.GetTraced(1), mModernLight.GetExposure(), NULL));
			}
		}
		else if(!mLitPass.Draw(context, mpGraphics->GetFramebuffer(), pPictures, true)) return false;

		if(!mbLogged)
		{
			Log("Ray tracing: first picture with %d objects, %d lights and %d textures\n", (int)mvInstances.size(),
				(int)mvLights.size(), (int)mTextures.GetTextures().size());
			mbLogged = true;
		}
		mbDrawn = true;
		return true;
	}

	//-----------------------------------------------------------------------

	/** Points that cover the range from 0 to 1 evenly. \param alIndex starts with 1 */
	static float GetHalton(int alIndex, int alBase)
	{
		float fResult = 0, fPart = 1;
		for(; alIndex > 0; alIndex /= alBase)
		{
			fPart /= (float)alBase;
			fResult += fPart * (float)(alIndex % alBase);
		}
		return fResult;
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::SetDlss(eDlssMode aMode, int alModel)
	{
		iRayTracing::SetDlss(aMode, alModel);
		// Takes some seconds, better now than in the first picture.
		if(aMode == eDlssMode_Off || (GetUpscaler() != eUpscaler_FSR && mDlss.Load())) return;
		if(GetUpscaler() != eUpscaler_DLSS) mFsr.Load();
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::BeginWorld(bool abNeedsDepth, bool abNeedsSize)
	{
		const cVector2f vScreenSize = mpGraphics->GetScreenSize();
		eDlssMode mode = GetDlssMode();
		if(abNeedsSize && mode != eDlssMode_Off) mode = eDlssMode_DLAA;
		mpUpscaler = NULL;
		if(mode != eDlssMode_Off && !abNeedsDepth && !mpGraphics->IsMultisampled())
		{
			const cVector2l vSize((int)vScreenSize.x, (int)vScreenSize.y);
			if(GetUpscaler() != eUpscaler_FSR && mDlss.Prepare(mpGraphics->GetCommandList(), vSize, mode, GetDlssModel(),
															GetRayReconstruction() && GetModernLight() && mbReconstructionReady))
				mpUpscaler = &mDlss;
			else if(GetUpscaler() != eUpscaler_DLSS && mFsr.Prepare(vSize, mode))
				mpUpscaler = &mFsr;
		}
		mbReconstructing = mpUpscaler == &mDlss && mDlss.IsReconstructing();
		mbAntiAliasing = GetAntiAliasing() && !abNeedsDepth && !mpUpscaler;

		mvJitter = cVector2f(0,0);
		// Without EndWorld to put the pictures together, the world would only shake.
		if((mpUpscaler || mbAntiAliasing) && mbDrawn)
		{
			// Every pixel of the screen should get its own points.
			const float fScale = mpUpscaler ? mpUpscaler->GetScale() : 1.0f;
			const int lPoints = (int)(8.0f / (fScale * fScale) + 0.5f);
			const int lIndex = (int)(mpGraphics->GetFrame() % lPoints) + 1;
			mvJitter = cVector2f(GetHalton(lIndex, 2) - 0.5f, GetHalton(lIndex, 3) - 0.5f);
		}
		mbDrawn = mbBeams = false;
		mpGraphics->SetJitter(mbReconstructing ? cVector2f(0,0) : mvJitter);
		mpGraphics->GetStats()->mbRayReconstruction = mbReconstructing;
		mpGraphics->GetStats()->mvWorldSize = cVector2l(0,0);
		if(mpUpscaler)
		{
			// RR upscales just the HDR lighting. Depth and the later passes stay at screen size.
			if(!mbReconstructing) mpGraphics->SetWorldTarget(mpUpscaler->GetWorldTarget());
			mpGraphics->GetStats()->mvWorldSize = mpUpscaler->GetInputSize();
			mpGraphics->GetStats()->msUpscaler = mpUpscaler->GetName();
		}
	}

	//-----------------------------------------------------------------------

	nvrhi::Rect cRayTracingNVRHI::GetScreenPart(iRenderable *apObject, cCamera3D *apCamera, int alBorder)
	{
		const cVector2f vSize = mpGraphics->GetScreenSize();
		const cVector2l vScreen((int)vSize.x, (int)vSize.y);
		cRect2l rect;
		if(!cMath::GetClipRectFromBV(rect, *apObject->GetBoundingVolume(), apCamera->GetViewMatrix(),
									apCamera->GetProjectionMatrix(), apCamera->GetNearClipPlane(), vScreen))
			return nvrhi::Rect(vScreen.x, vScreen.y);
		// The first row of the picture is at the bottom.
		const int lBottom = vScreen.y - rect.y - rect.h;
		return nvrhi::Rect(std::max(rect.x - alBorder, 0), std::min(rect.x + rect.w + alBorder, vScreen.x),
							std::max(lBottom - alBorder, 0), std::min(lBottom + rect.h + alBorder, vScreen.y));
	}

	//-----------------------------------------------------------------------

	bool cRayTracingNVRHI::BeforeTransparentDrawn(iRenderable *apObject, cCamera3D *apCamera)
	{
		if(!mbDrawn || mConstants.mvParticles[1] == 0 || m_mapWater.find(apObject) == m_mapWater.end()) return false;
		// The waves also show things next to the water.
		const nvrhi::Rect part = GetScreenPart(apObject, apCamera, (int)mpGraphics->GetScreenSize().y / 4);
		if(part.minX >= part.maxX || part.minY >= part.maxY) return true;
		if(!CopyPicture(GetContext(NULL), mpGraphics->GetFinishedPicture(), mpWaterBackground, "Picture without water", &part))
		{
			mConstants.mvParticles[1] = 0;
			return false;
		}
		mConstants.mvWaterPart[0] = (float)part.minX;
		mConstants.mvWaterPart[1] = (float)part.minY;
		mConstants.mvWaterPart[2] = (float)part.maxX;
		mConstants.mvWaterPart[3] = (float)part.maxY;
		return true;
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::OnTransparentDrawn(iRenderable *apObject, cCamera3D *apCamera)
	{
		if(!mbDrawn || (mConstants.mvMirror[0] == 0 && mConstants.mvParticles[1] == 0)) return;
		auto it = m_mapWater.find(apObject);
		if(it == m_mapWater.end()) return;

		// Two more pixels for the jitter and rounding
		const nvrhi::Rect part = GetScreenPart(apObject, apCamera, 2);
		if(part.minX < part.maxX && part.minY < part.maxY) DrawWater(it->second, part);
	}

	//-----------------------------------------------------------------------

	bool cRayTracingNVRHI::EndWorld(bool abBloom)
	{
		mpGraphics->SetJitter(cVector2f(0,0));
		mpGraphics->SetExposure(NULL);
		if(mbDrawn && mbBeams) DrawBeams();
		if(mpUpscaler && !mbReconstructing)
		{
			mpGraphics->SetWorldTarget(NULL);
			DrawUpscaled();
		}
		else if(mbDrawn && mbAntiAliasing) DrawSmoothEdges();

		// Last, because small lamps would flicker before their edges are smooth.
		return abBloom && GetHdrBloom() && mbDrawn && mConstants.mvLook[0] != 0 && DrawBloom();
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::ReleaseMesh(cRayMeshNVRHI &aMesh)
	{
		if(aMesh.mpAccelStruct) mvReleasedMeshes.push_back(aMesh);
		aMesh = cRayMeshNVRHI();
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::OnTextureDestroyed()
	{
		// The next picture adds the textures again that it needs, and the materials of an old level go too.
		mTextures.Clear(mvReleasedResources);
		m_mapMaterialNames.clear();
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::EndFrame(uint64_t alSubmission)
	{
		if(!mvReleasedResources.empty() || !mvReleasedMeshes.empty())
		{
			cPendingRelease release;
			release.mlSubmission = alSubmission;
			release.mvResources.swap(mvReleasedResources);
			release.mvMeshes.swap(mvReleasedMeshes);
			mvPendingReleases.push_back(std::move(release));
		}

		while(!mvPendingReleases.empty() && mpGraphics->GetContext()->IsSubmissionDone(mvPendingReleases.front().mlSubmission))
		{
			for(cRayMeshNVRHI &mesh : mvPendingReleases.front().mvMeshes)
			{
				mesh.mpAccelStruct = nullptr;
				if(mesh.mlPage >= 0) mvPages[mesh.mlPage].mBlocks.Free(mesh.mlOffset, mesh.mlSize);
			}
			mvPendingReleases.pop_front();
		}
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	nvrhi::IBindingSet* cRayTracingNVRHI::GetPictureSet(nvrhi::ITexture *apFirst, nvrhi::ITexture *apSecond,
														nvrhi::ITexture *apThird, nvrhi::ITexture *apFourth)
	{
		std::array<nvrhi::ITexture*, 4> vPictures = {{ apFirst, apSecond, apThird, apFourth }};
		for(nvrhi::ITexture *&pPicture : vPictures) if(pPicture == NULL) pPicture = mpGraphics->GetBlackTexture();

		// The sets keep their pictures alive. After a change of the size there would be more and more.
		if(m_mapPictureSets.size() > 32) m_mapPictureSets.clear();
		nvrhi::BindingSetHandle &pSet = m_mapPictureSets[vPictures];
		if(!pSet) pSet = CreatePictureSet(mpGraphics->GetDevice(), mpPictureLayout, vPictures);
		return pSet;
	}

	//-----------------------------------------------------------------------

	cRayPassContextNVRHI cRayTracingNVRHI::GetContext(nvrhi::IDescriptorTable *apTextures)
	{
		return {
			mpGraphics->GetDevice(), mpGraphics->GetCommandList(), mVertexStage.mpShader,
			mpLayout, mTextures.GetLayout(), mpPictureLayout, mpBindings, apTextures
		};
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::PrepareShaders()
	{
		nvrhi::ICommandList *pCommandList = mpGraphics->GetCommandList();
		pCommandList->writeBuffer(mpConstants, &mConstants, sizeof(mConstants));

		// The backend does not know what the shaders read through addresses and arrays.
		mpGraphics->GetGeometryHeap()->PrepareForShaders(pCommandList);
		// Every command list leaves the textures readable, so only the ones that this one has written are missing.
		mpGraphics->PrepareChangedTextures();
		pCommandList->commitBarriers();
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::DrawWater(uint32_t alInstance, const nvrhi::Rect &aPart)
	{
		nvrhi::IDescriptorTable *pTextures = mTextures.GetTable(mvReleasedResources);
		if(!pTextures) return;
		const bool bIndirectLight = mConstants.mvEffects[1] != 0;
		mConstants.mvCounts[1] = alInstance;
		PrepareShaders();
		const cRayPassContextNVRHI context = GetContext(pTextures);
		nvrhi::IBindingSet *pPictures = GetPictureSet(
			bIndirectLight ? mIndirectLight.GetLight() : NULL, bIndirectLight ? mIndirectLight.GetSurfaces() : NULL,
			mConstants.mvLook[0] != 0 ? mModernLight.GetExposure() : NULL,
			mConstants.mvParticles[1] != 0 ? mpWaterBackground.Get() : NULL);
		mWaterPass.Draw(context, mpGraphics->GetFramebuffer(), pPictures, true, true, &aPart);
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::DrawBeams()
	{
		nvrhi::IDescriptorTable *pTextures = mTextures.GetTable(mvReleasedResources);
		if(!pTextures) return;
		const cRayPassContextNVRHI context = GetContext(pTextures);
		nvrhi::ITexture *pPicture = mLightBeams.CopyPicture(context, mpGraphics->GetFinishedPicture());
		if(!pPicture) return;
		PrepareShaders();
		mLightBeams.Draw(context, mpGraphics->GetFramebuffer(), GetPictureSet(mLightBeams.GetLight(), pPicture,
						mModernLight.GetTarget()->getDesc().colorAttachments[0].texture, NULL));
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::DrawSmoothEdges()
	{
		nvrhi::IDescriptorTable *pTextures = mTextures.GetTable(mvReleasedResources);
		if(!pTextures) return;
		const cRayPassContextNVRHI context = GetContext(pTextures);
		if(!mAntiAliasing.BeginFrame(context, mpGraphics->GetFinishedPicture(), mpGraphics->GetFrame())) return;
		mConstants.mvJitter[2] = mAntiAliasing.HasLast() ? 1.0f : 0.0f;
		PrepareShaders();
		mAntiAliasing.Draw(context, mpGraphics->GetFramebuffer());
	}

	//-----------------------------------------------------------------------

	bool cRayTracingNVRHI::DrawBloom()
	{
		nvrhi::IDescriptorTable *pTextures = mTextures.GetTable(mvReleasedResources);
		if(!pTextures) return false;
		PrepareShaders();
		return mBloom.Draw(GetContext(pTextures), mpGraphics->GetFinishedPicture(), mpGraphics->GetFramebuffer());
	}

	//-----------------------------------------------------------------------

	cUpscalerFrame cRayTracingNVRHI::GetUpscalerFrame(bool abReset)
	{
		const unsigned int lFrame = mpGraphics->GetFrame();
		cUpscalerFrame frame;
		frame.mvJitter = mvJitter;
		frame.mbReset = abReset || mlLastUpscaledFrame + 1 != lFrame;
		mlLastUpscaledFrame = lFrame;
		// There are no values of a camera before the first picture with objects.
		const bool bCamera = mConstants.mCamera.mvProjection[1] > 0;
		frame.mfNear = bCamera ? mConstants.mvView[0] : 0.05f;
		frame.mfFar = bCamera ? mConstants.mvView[1] : 1000.0f;
		frame.mfFov = 2.0f * atanf(1.0f / (bCamera ? mConstants.mCamera.mvProjection[1] : 1.0f));
		return frame;
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::DrawUpscaled()
	{
		nvrhi::ICommandList *pCommandList = mpGraphics->GetCommandList();
		nvrhi::IDescriptorTable *pTextures = mbDrawn ? mTextures.GetTable(mvReleasedResources) : NULL;
		if(pTextures)
		{
			PrepareShaders();
			mMotionPass.Draw(GetContext(pTextures), mpUpscaler->GetMotionTarget(), GetPictureSet(NULL, NULL, NULL, NULL));
		}
		else
		{
			// No rays without objects
			const nvrhi::FramebufferDesc &desc = mpUpscaler->GetMotionTarget()->getDesc();
			pCommandList->clearTextureFloat(desc.colorAttachments[0].texture, nvrhi::AllSubresources, nvrhi::Color(1.0f));
			pCommandList->clearTextureFloat(desc.colorAttachments[1].texture, nvrhi::AllSubresources, nvrhi::Color(0.0f));
		}

		nvrhi::ITexture *pResult = mpUpscaler->Draw(pCommandList, GetUpscalerFrame(!pTextures));
		if(pResult) mpUpscaler->Copy(pCommandList, pResult, mpGraphics->GetFinishedPicture());
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::CollectObjects(cWorld3D *apWorld, cRenderSettings *apSettings)
	{
		m_mapLastTransforms.swap(m_mapTransforms);
		m_mapTransforms.clear();
		mvSceneInstances.clear();
		mvInstances.clear();
		mvLightLists.clear();
		mvParticleRows.clear();
		mvSectorBits.resize(mSectors.GetWordNum());
		m_mapMaterials.clear();
		m_mapWater.clear();
		mbHasTransparent = false;
		const bool bReflectEffects = GetReflections() && GetReflectionEffects();

		cMeshEntityIterator meshIt = apWorld->GetMeshEntityIterator();
		while(meshIt.HasNext())
		{
			cMeshEntity *pMesh = meshIt.Next();
			const bool bForceShadow = pMesh->GetForceShadow();
			const bool bMeshVisible = pMesh->IsVisible();
			if(!bMeshVisible && !bForceShadow) continue;
			cBoundingVolume *pMeshBounds = pMesh->GetBoundingVolume();
			const bool bUpdateSkin = pMesh->GetMesh()->GetSkeleton() &&
				(pMeshBounds->GetWorldCenter() - apSettings->mpCamera->GetPosition()).Length() - pMeshBounds->GetRadius() <= kfMaxHiddenSkinDistance;

			for(int i=0; i<pMesh->GetSubMeshEntityNum(); ++i)
			{
				cSubMeshEntity *pSub = pMesh->GetSubMeshEntity(i);
				iMaterial *pMaterial = pSub->GetMaterial();
				if(!pSub->IsVisible() || pMaterial == NULL || pSub->GetVertexBuffer() == NULL) continue;

				////////////////////////////////
				// The same rules as in iLight3D::AddShadowCaster
				const bool bTransparent = pMaterial->IsTransperant();
				const bool bAlphaTest = pMaterial->HasAlpha();
				unsigned int lMask = 0;
				if(bMeshVisible && !bTransparent) lMask |= eRayMask_Visible;
				// The modern light also has shadows of things with holes. The levels turn off the shadows
				// of most fences, because the normal renderer can only draw them without the holes.
				const bool bHoleShadow = GetModernLight() && GetFenceShadows() && !bForceShadow && bAlphaTest && !bTransparent &&
										(pMesh->IsShadowCaster() || GetMaterial(pMaterial).mbFence);
				if(bForceShadow || (pMesh->IsShadowCaster() && !bTransparent && !bAlphaTest))
					lMask |= pMesh->IsStatic() ? eRayMask_StaticShadow : eRayMask_DynamicShadow;
				if(bHoleShadow && (apSettings->mShowShadows == eRendererShowShadows_All ||
					(apSettings->mShowShadows == eRendererShowShadows_Static && pMesh->IsStatic())))
					lMask |= eRayMask_HoleShadow;
				const bool bBetterWater = GetModernLight() && GetBetterWater();
				if(bMeshVisible && bTransparent && (GetReflections() || bBetterWater) && GetMaterial(pMaterial).mbWater)
					lMask |= eRayMask_Water;
				// The shape does not move if there is no matrix.
				cMatrixf *pMatrix = pSub->GetModelMatrix(NULL);
				auto lastIt = pMatrix ? m_mapLastTransforms.find(pSub) : m_mapLastTransforms.end();
				const bool bHasLast = lastIt != m_mapLastTransforms.end();
				if(bMeshVisible && bTransparent && bReflectEffects) lMask |= eRayMask_Transparent;
				if(pMatrix) m_mapTransforms[pSub] = *pMatrix;
				if(lMask == 0) continue;

				// Off-screen bones and vertices can still appear in shadows and reflections.
				if(bUpdateSkin)
				{
					apSettings->mpRenderList->UpdateGraphics(pMesh);
					apSettings->mpRenderList->UpdateGraphics(pSub);
				}

				cVertexBufferNVRHI *pBuffer = static_cast<cVertexBufferNVRHI*>(pSub->GetVertexBuffer());
				cRayGeometryNVRHI geometry;
				if(!pBuffer->GetRayGeometry(geometry)) continue;
				cRayMeshNVRHI &mesh = pBuffer->GetRayMesh();
				const bool bChanged = mesh.mbOutdated;
				if(!UpdateMesh(mesh, geometry, bTransparent)) continue;
				if(bChanged)
				{
					// Use the same vertices as the acceleration structure, including skinning.
					cBoundingVolume bounds = pBuffer->CreateBoundingVolume();
					mesh.mvCenter = (bounds.GetLocalMax() + bounds.GetLocalMin()) * 0.5f;
					mesh.mvHalfSize = (bounds.GetLocalMax() - bounds.GetLocalMin()) * 0.5f;
				}

				////////////////////////////////
				// Data for the shaders
				cRayInstance instance = {};
				SetAddresses(instance, geometry);

				const cRayMaterial &material = GetMaterial(pMaterial);
				instance.mlFlags = material.mlFlags;
				if(!geometry.mNormals.IsValid()) instance.mlFlags &= 7u << eRayInstanceFlag_BlendShift;
				if(!geometry.mTangents.IsValid()) instance.mlFlags &= ~eRayInstanceFlag_NormalMap;
				if(bHoleShadow) instance.mlFlags |= eRayInstanceFlag_HoleShadow;
				instance.mlDiffuseMap = material.mlDiffuseMap;
				instance.mlNormalMap = material.mlNormalMap;
				instance.mlSpecularMap = material.mlSpecularMap;
				instance.mlIlluminationMap = material.mlIlluminationMap;

				cColor ambient = apSettings->mAmbientColor;
				if(pSub->GetCurrentSector()) ambient = ambient * pSub->GetCurrentSector()->GetAmbientColor();
				instance.mvAmbient[0] = ambient.r;
				instance.mvAmbient[1] = ambient.g;
				instance.mvAmbient[2] = ambient.b;

				////////////////////////////////
				// Place in the world
				nvrhi::rt::InstanceDesc desc;
				if(((lMask & eRayMask_Visible) && (instance.mlFlags & eRayInstanceFlag_Lit)) || (lMask & eRayMask_Water))
					instance.mlLightList = SelectLights(pSub, mesh, pMatrix);
				if(pMatrix)
				{
					for(int row=0; row<3; ++row)
						for(int col=0; col<4; ++col) desc.transform[row*4 + col] = pMatrix->m[row][col];
				}
				for(int row=0; row<3; ++row)
					for(int col=0; col<4; ++col)
						instance.mvLastTransform[row*4 + col] = bHasLast ? lastIt->second.m[row][col] :
																pMatrix ? pMatrix->m[row][col] : (row == col ? 1.0f : 0.0f);
				desc.instanceID = (unsigned)mvInstances.size();
				desc.instanceMask = lMask;
				desc.flags = bAlphaTest || bTransparent ? nvrhi::rt::InstanceFlags::ForceNonOpaque : nvrhi::rt::InstanceFlags::ForceOpaque;
				// Front faces are counter clockwise. Rays look at the winding in the space of the
				// object and the normal renderer at the one on the screen, where mirrored objects
				// are the other way around.
				if(pMatrix == NULL || GetDeterminant(*pMatrix) >= 0)
					desc.flags = desc.flags | nvrhi::rt::InstanceFlags::TriangleFrontCounterclockwise;
				desc.bottomLevelAS = mesh.mpAccelStruct;

				if(lMask & eRayMask_Transparent) mbHasTransparent = true;
				if(lMask & eRayMask_Water) m_mapWater[pSub] = desc.instanceID;
				mvInstances.push_back(instance);
				mvSceneInstances.push_back(desc);
			}
		}
		if(bReflectEffects || (GetModernLight() && GetLitParticles())) CollectSprites(apWorld, apSettings);
		CollectBeamLights(apSettings->mpCamera);
		mvLightLists.insert(mvLightLists.end(), mvParticleRows.begin(), mvParticleRows.end());
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::CollectBeamLights(cCamera3D *apCamera)
	{
		mlBeamLights = (uint32_t)mvLightLists.size();
		mvLightLists.push_back(0);
		if(!GetModernLight() || !GetLightBeams()) return;

		// Without the far plane, it is hardly ever the one that matters.
		cPlanef vPlanes[5];
		for(int i=0; i<5; ++i) vPlanes[i] = apCamera->GetFrustum()->GetPlane((eFrustumPlane)(eFrustumPlane_Left + i));
		for(size_t i=0; i<mvLights.size(); ++i)
		{
			const cRayLight &light = mvLights[i];
			// The others only brighten a room, there is no lamp. They would shine through walls too.
			if((light.mlFlags & eRayLightFlag_Shadows) == 0) continue;
			const cVector3f position(light.mvPosition[0], light.mvPosition[1], light.mvPosition[2]);
			// The beams start at the camera and not at the near plane.
			const float fReach = light.mfRange + apCamera->GetNearClipPlane();
			if(std::all_of(vPlanes, vPlanes + 5, [&](const cPlanef &aPlane) { return cMath::PlaneToPointDist(aPlane, position) >= -fReach; }))
				mvLightLists.push_back((uint32_t)i);
		}
		mvLightLists[mlBeamLights] = (uint32_t)mvLightLists.size() - mlBeamLights - 1;
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::SetAddresses(cRayInstance &aInstance, const cRayGeometryNVRHI &aGeometry)
	{
		auto pAddress = [](const cGeometrySlice &aSlice) -> uint64_t
		{
			return aSlice.IsValid() ? aSlice.mpBuffer->getGpuVirtualAddress() + aSlice.mlOffset : 0;
		};
		aInstance.mlPositions = pAddress(aGeometry.mPositions);
		aInstance.mlLastPositions = pAddress(aGeometry.mLastPositions);
		aInstance.mlNormals = pAddress(aGeometry.mNormals);
		aInstance.mlTexCoords = pAddress(aGeometry.mTexCoords);
		aInstance.mlTangents = pAddress(aGeometry.mTangents);
		aInstance.mlIndices = pAddress(aGeometry.mIndices);
		aInstance.mlColors = pAddress(aGeometry.mColors);
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::CollectSprites(cWorld3D *apWorld, cRenderSettings *apSettings)
	{
		cParticleSystem3DIterator systemIt = apWorld->GetParticleSystemIterator();
		while(systemIt.HasNext())
		{
			cParticleSystem3D *pSystem = systemIt.Next();
			for(int i=0; i<pSystem->GetEmitterNum(); ++i)
			{
				iParticleEmitter3D *pEmitter = pSystem->GetEmitter(i);
				if(!pEmitter || !pEmitter->IsVisible() || pEmitter->GetParticleNum() <= 0) continue;
				AddSprite(pEmitter, apSettings, true);
			}
		}
		if(!GetReflections() || !GetReflectionEffects()) return;

		cBillboardIterator billboardIt = apWorld->GetBillboardIterator();
		while(billboardIt.HasNext())
		{
			cBillboard *pBillboard = billboardIt.Next();
			// Halos depend on what the camera sees of their lamp.
			if(pBillboard->IsVisible() && !pBillboard->IsHalo()) AddSprite(pBillboard, apSettings, false);
		}

		cBeamIterator beamIt = apWorld->GetBeamIterator();
		while(beamIt.HasNext())
		{
			cBeam *pBeam = beamIt.Next();
			if(pBeam->IsVisible()) AddSprite(pBeam, apSettings, false);
		}
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::AddSprite(iRenderable *apSprite, cRenderSettings *apSettings, bool abParticles)
	{
		cCamera3D *pCamera = apSettings->mpCamera;
		iMaterial *pMaterial = apSprite->GetMaterial();
		if(pMaterial == NULL || !pMaterial->IsTransperant() || apSprite->GetVertexBuffer() == NULL) return;

		cBoundingVolume *pBounds = apSprite->GetBoundingVolume();
		const bool bReflected = GetReflections() && GetReflectionEffects() &&
								(pBounds->GetWorldCenter() - pCamera->GetPosition()).Length() - pBounds->GetRadius() <= kfMaxSpriteDistance;
		const cRayMaterial &material = GetMaterial(pMaterial);
		// Fire, sparks and everything else that is added to the picture has light of its own.
		const bool bLit = abParticles && GetModernLight() && GetLitParticles() &&
							((material.mlFlags >> eRayInstanceFlag_BlendShift) & 7u) == eRayBlend_Alpha &&
							(bReflected || pCamera->GetFrustum()->CollideBoundingVolume(pBounds) != eFrustumCollision_Outside);
		if(!bReflected && !bLit) return;

		// The ones that the camera does not see are not up to date.
		apSprite->UpdateGraphics(pCamera, 0, NULL);
		cVertexBufferNVRHI *pBuffer = static_cast<cVertexBufferNVRHI*>(apSprite->GetVertexBuffer());
		cRayGeometryNVRHI geometry;
		if(!pBuffer->GetRayGeometry(geometry)) return;
		const bool bInScene = bReflected && UpdateMesh(pBuffer->GetRayMesh(), geometry, true);

		cRayInstance instance = {};
		SetAddresses(instance, geometry);
		instance.mlFlags = material.mlFlags;
		instance.mlDiffuseMap = material.mlDiffuseMap;
		instance.mlIlluminationMap = material.mlIlluminationMap;

		// They face the camera, also in reflections.
		const cMatrixf mtxModel = *apSprite->GetModelMatrix(pCamera);
		nvrhi::rt::InstanceDesc desc;
		for(int row=0; row<3; ++row)
			for(int col=0; col<4; ++col) desc.transform[row*4 + col] = instance.mvLastTransform[row*4 + col] = mtxModel.m[row][col];
		desc.instanceID = (unsigned)mvInstances.size();
		desc.instanceMask = eRayMask_Transparent;
		desc.flags = nvrhi::rt::InstanceFlags::ForceNonOpaque | nvrhi::rt::InstanceFlags::TriangleCullDisable;
		desc.bottomLevelAS = pBuffer->GetRayMesh().mpAccelStruct;

		// Four corners for two triangles
		const int lVertexNum = geometry.mlIndexNum / 6 * 4;
		const int lFirstRow = (int)mvParticleRows.size() / 3;
		const int lRows = (lVertexNum + klRayTracingParticleRowSize - 1) / klRayTracingParticleRowSize;
		// Without room for their light they look like in the game.
		if(bLit && lRows > 0 && lFirstRow + lRows <= klRayTracingParticleRows)
		{
			cColor ambient = apSettings->mAmbientColor;
			if(apSprite->GetCurrentSector()) ambient = ambient * apSprite->GetCurrentSector()->GetAmbientColor();
			instance.mvAmbient[0] = ambient.r;
			instance.mvAmbient[1] = ambient.g;
			instance.mvAmbient[2] = ambient.b;
			instance.mlFlags |= eRayInstanceFlag_LitParticles;
			instance.mlNormalMap = (uint32_t)lFirstRow;
			instance.mlLightList = SelectLights(apSprite, pBounds->GetWorldCenter(), (pBounds->GetMax() - pBounds->GetMin()) * 0.5f);
			for(int i=0; i<lRows; ++i)
				mvParticleRows.insert(mvParticleRows.end(), { (uint32_t)mvInstances.size(), (uint32_t)lFirstRow, (uint32_t)lVertexNum });
			pBuffer->SetLightRow(lFirstRow);
		}
		else if(!bInScene) return;

		mvInstances.push_back(instance);
		if(!bInScene) return;
		mbHasTransparent = true;
		mvSceneInstances.push_back(desc);
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::LightParticles(const cRayPassContextNVRHI &aContext, nvrhi::IBindingSet *apPictures)
	{
		const nvrhi::Rect part(klRayTracingParticleRowSize, (int)mvParticleRows.size() / 3);
		mParticlePass.Draw(aContext, mpParticleTarget, apPictures, false, false, &part);
		// A copy, because the passes with rays can read it and this is one of them.
		aContext.mpCommandList->copyTexture(mpGraphics->GetParticleLight(), nvrhi::TextureSlice(),
											mpParticleTarget->getDesc().colorAttachments[0].texture, nvrhi::TextureSlice());
	}

	//-----------------------------------------------------------------------

	static bool HasWord(const tString &asName, std::initializer_list<const char*> avWords)
	{
		for(const char *pWord : avWords) if(asName.find(pWord) != tString::npos) return true;
		return false;
	}

	/** 0 for a mirror, 1 for no reflections. The game only says what something is made of. */
	static float GetRoughness(const tString &asPhysicsMaterial)
	{
		if(HasWord(asPhysicsMaterial, { "glass", "ice" })) return 0.15f;
		if(HasWord(asPhysicsMaterial, { "metal", "chain", "electronic" })) return 0.35f;
		// The caves and mines are wet.
		if(HasWord(asPhysicsMaterial, { "rock", "flesh", "organic", "meat" })) return 0.3f;
		if(HasWord(asPhysicsMaterial, { "snow", "paper", "dirt", "dust", "soft", "book" })) return 1.0f;
		return 0.55f;
	}

	//-----------------------------------------------------------------------

	const cRayTracingNVRHI::cMaterialNames& cRayTracingNVRHI::GetMaterialNames(iMaterial *apMaterial)
	{
		const tString sOriginal = apMaterial->GetName();
		cMaterialNames &names = m_mapMaterialNames[apMaterial];
		if(names.msName == sOriginal && names.msPhysicsMaterial == apMaterial->GetPhysicsMaterial() && !sOriginal.empty()) return names;

		names.msName = sOriginal;
		names.msPhysicsMaterial = apMaterial->GetPhysicsMaterial();
		const tString sName = cString::ToLowerCase(sOriginal), sPhysics = cString::ToLowerCase(names.msPhysicsMaterial);
		names.mbWater = HasWord(sName, { "water" }) && !HasWord(sName, { "splash", "decal", "drop", "ripple", "halo" });
		names.mbFence = HasWord(sPhysics, { "fence", "chain" });
		names.mbMetal = HasWord(sPhysics, { "metal", "chain" });
		names.mfRoughness = GetRoughness(sPhysics);
		return names;
	}

	//-----------------------------------------------------------------------

	const cRayTracingNVRHI::cRayMaterial& cRayTracingNVRHI::GetMaterial(iMaterial *apMaterial)
	{
		auto it = m_mapMaterials.find(apMaterial);
		if(it != m_mapMaterials.end()) return it->second;

		cRayMaterial &material = m_mapMaterials[apMaterial];
		material = cRayMaterial();
		material.mlDiffuseMap = GetTextureNumber(apMaterial->GetTexture(eMaterialTexture_Diffuse));
		const cMaterialNames &names = GetMaterialNames(apMaterial);
		material.mbWater = apMaterial->IsTransperant() && names.mbWater;
		if(apMaterial->IsTransperant())
		{
			uint32_t lBlend = eRayBlend_None;
			switch(apMaterial->GetBlendMode(eMaterialRenderType_Diffuse, 0, NULL))
			{
			case eMaterialBlendMode_Add:	lBlend = eRayBlend_Add; break;
			case eMaterialBlendMode_Alpha:	lBlend = eRayBlend_Alpha; break;
			case eMaterialBlendMode_Mul:	lBlend = eRayBlend_Mul; break;
			case eMaterialBlendMode_MulX2:	lBlend = eRayBlend_MulX2; break;
			default: break;
			}
			material.mlFlags = lBlend << eRayInstanceFlag_BlendShift;
		}
		material.mbFence = names.mbFence;
		if(!apMaterial->UsesLights()) return material;

		material.mlFlags |= eRayInstanceFlag_Lit;
		float fRoughness = 1.0f;
		if(apMaterial->VertexProgramUsesEye(eMaterialRenderType_Light, 0, NULL))
		{
			material.mlFlags |= eRayInstanceFlag_Specular;
			fRoughness = names.mfRoughness;
		}
		if(names.mbMetal) material.mlFlags |= eRayInstanceFlag_Metal;
		material.mlFlags |= (uint32_t)(fRoughness * 255.0f) << eRayInstanceFlag_RoughnessShift;

		// Materials can have textures that their type does not use.
		const tTextureTypeList lstTypes = apMaterial->GetTextureTypes();
		for(const cTextureType &type : lstTypes)
		{
			iTexture *pTexture = apMaterial->GetTexture(type.mType);
			if(pTexture == NULL) continue;
			if(type.mType == eMaterialTexture_NMap)
			{
				material.mlFlags |= eRayInstanceFlag_NormalMap;
				material.mlNormalMap = GetTextureNumber(pTexture);
			}
			if(type.mType == eMaterialTexture_Illumination) material.mlIlluminationMap = GetTextureNumber(pTexture);
			if(type.mType == eMaterialTexture_Specular)
			{
				material.mlFlags |= eRayInstanceFlag_SpecularMap;
				material.mlSpecularMap = GetTextureNumber(pTexture);
			}
		}
		return material;
	}

	//-----------------------------------------------------------------------

	/** Linear like in the shaders */
	static float GetBrightness(const cColor &aColor)
	{
		auto pLinear = [](float afX) { return std::pow(std::max(afX, 0.0f), 2.2f); };
		return 0.2126f*pLinear(aColor.r) + 0.7152f*pLinear(aColor.g) + 0.0722f*pLinear(aColor.b);
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::CollectLightData(cWorld3D *apWorld)
	{
		CollectLights(apWorld, mvLightDefinitions);
		FindChangedLights();

		mvLights.clear();
		for(const cLightDefinition &light : mvLightDefinitions)
		{
			cRayLight data = {};
			for(int i=0; i<3; ++i)
			{
				data.mvPosition[i] = light.mvPosition.v[i];
				data.mvDirection[i] = light.mvDirection.v[i];
			}
			data.mfRange = light.mfRange;
			data.mfSize = light.mfSize;
			data.mvColor[0] = light.mColor.r;
			data.mvColor[1] = light.mColor.g;
			data.mvColor[2] = light.mColor.b;
			data.mfSpecular = light.mfSpecular;
			data.mfBrightness = GetBrightness(light.mColor);
			data.mfCosMaxAngle = light.mfCosMaxAngle;
			data.mlFalloffMap = GetTextureNumber(light.mpFalloffMap);
			if(light.mbCastShadows) data.mlFlags |= eRayLightFlag_Shadows;
			if(light.mbOnlyInSector)
			{
				data.mlFlags |= eRayLightFlag_OnlyInSector;
				data.mlSector = (uint32_t)mSectors.GetNumber(light.mpSector);
			}
			if(light.mType == eLight3DType_Spot)
			{
				data.mlFlags |= eRayLightFlag_Spot;
				data.mlProjectionMap = GetTextureNumber(light.mpProjectionMap);
				for(int row=0; row<4; ++row)
					for(int col=0; col<4; ++col) data.mvWorldToProjection[col*4 + row] = light.m_mtxWorldToProjection.m[row][col];
			}
			mvLights.push_back(data);
		}
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::FindChangedLights()
	{
		std::unordered_map<const iLight3D*, cLastLight> mapLights;
		mvChangedLights.clear();
		for(const cLightDefinition &light : mvLightDefinitions)
		{
			cLastLight now;
			now.mvPosition = light.mvPosition;
			now.mfRange = light.mfRange;
			now.mfBrightness = GetBrightness(light.mColor);
			mapLights[light.mpSource] = now;

			float fLast = 0;
			auto it = m_mapLastLights.find(light.mpSource);
			if(it != m_mapLastLights.end())
			{
				// Flickering also changes the range.
				const float fRange = it->second.mfRange / now.mfRange;
				fLast = it->second.mfBrightness * fRange * fRange;
				m_mapLastLights.erase(it);
			}
			if(now.mfBrightness != fLast) mvChangedLights.push_back({ now, now.mfBrightness - fLast });
		}
		// The ones that are left are off now.
		for(const auto &last : m_mapLastLights) mvChangedLights.push_back({ last.second, -last.second.mfBrightness });
		m_mapLastLights.swap(mapLights);

		std::sort(mvChangedLights.begin(), mvChangedLights.end(), [](const auto &aA, const auto &aB)
		{
			return std::abs(aA.second) > std::abs(aB.second);
		});
		if(mvChangedLights.size() > klRayTracingChangedLights) mvChangedLights.resize(klRayTracingChangedLights);
	}

	//-----------------------------------------------------------------------

	uint32_t cRayTracingNVRHI::SelectLights(cSubMeshEntity *apSub, const cRayMeshNVRHI &aMesh, const cMatrixf *apMatrix)
	{
		// Transform the local box conservatively, including nonuniform and negative scales.
		cVector3f center = aMesh.mvCenter, halfSize = aMesh.mvHalfSize;
		if(apMatrix)
		{
			center = cMath::MatrixMul(*apMatrix, center);
			for(int row=0; row<3; ++row)
			{
				halfSize.v[row] = 0;
				for(int col=0; col<3; ++col)
					halfSize.v[row] += std::abs(apMatrix->m[row][col]) * aMesh.mvHalfSize.v[col];
			}
		}
		return SelectLights(apSub, center, halfSize);
	}

	//-----------------------------------------------------------------------

	uint32_t cRayTracingNVRHI::SelectLights(iRenderable *apObject, const cVector3f &avCenter, const cVector3f &avHalfSize)
	{
		std::fill(mvSectorBits.begin(), mvSectorBits.end(), 0u);
		mSectors.GetSectorBits(apObject, mvSectorBits.data());
		// Count followed by indices in the original order of addition.
		const uint32_t first = (uint32_t)mvLightLists.size();
		mvLightLists.push_back(0);
		for(uint32_t l=0; l<mvLights.size(); ++l)
		{
			const cRayLight &light = mvLights[l];
			if((light.mlFlags & eRayLightFlag_OnlyInSector) &&
				!(mvSectorBits[light.mlSector / 32] & (1u << (light.mlSector % 32)))) continue;

			float distanceSquared = 0;
			for(int axis=0; axis<3; ++axis)
			{
				const float d = std::max(0.0f, std::abs(light.mvPosition[axis] - avCenter.v[axis]) - avHalfSize.v[axis]);
				distanceSquared += d*d;
			}
			// Allow for the normal offset in BouncedLight and rounding at the boundary.
			const float range = light.mfRange + 0.01f;
			if(distanceSquared <= range*range) mvLightLists.push_back(l);
		}
		mvLightLists[first] = (uint32_t)mvLightLists.size() - first - 1;
		return first;
	}

	//-----------------------------------------------------------------------

	bool cRayTracingNVRHI::UpdateMesh(cRayMeshNVRHI &aMesh, const cRayGeometryNVRHI &aGeometry, bool abTransparent)
	{
		if(!aMesh.mbOutdated) return aMesh.mpAccelStruct != nullptr;

		nvrhi::rt::GeometryTriangles triangles;
		triangles.vertexBuffer = aGeometry.mPositions.mpBuffer;
		triangles.vertexOffset = aGeometry.mPositions.mlOffset;
		triangles.vertexFormat = nvrhi::Format::RGB32_FLOAT;
		triangles.vertexStride = 4 * sizeof(float);
		triangles.vertexCount = aGeometry.mlVertexNum;
		triangles.indexBuffer = aGeometry.mIndices.mpBuffer;
		triangles.indexOffset = aGeometry.mIndices.mlOffset;
		triangles.indexFormat = nvrhi::Format::R32_UINT;
		triangles.indexCount = aGeometry.mlIndexNum;
		nvrhi::rt::GeometryDesc geometry;
		geometry.setTriangles(triangles);
		// Otherwise a ray may find the same triangle twice.
		if(abTransparent) geometry.flags = nvrhi::rt::GeometryFlags::NoDuplicateAnyHitInvocation;
		// Also for animated models, there are only a few of them and they are small.
		// Particles are built again in every frame and only few rays look for them.
		const nvrhi::rt::AccelStructBuildFlags flags = abTransparent ? nvrhi::rt::AccelStructBuildFlags::PreferFastBuild :
																nvrhi::rt::AccelStructBuildFlags::PreferFastTrace;

		// The same memory is enough as long as the size stays the same.
		if(aMesh.mpAccelStruct && (aMesh.mlVertexNum != aGeometry.mlVertexNum || aMesh.mlMaxIndexNum != aGeometry.mlMaxIndexNum))
			ReleaseMesh(aMesh);
		if(!aMesh.mpAccelStruct)
		{
			nvrhi::rt::AccelStructDesc desc;
			// Room for all particles, there are more or fewer of them in every frame.
			nvrhi::rt::GeometryDesc biggest = geometry;
			triangles.indexCount = aGeometry.mlMaxIndexNum;
			biggest.setTriangles(triangles);
			desc.addBottomLevelGeometry(biggest);
			desc.buildFlags = flags;
			desc.isVirtual = true;
			desc.debugName = "Ray mesh";
			aMesh.mpAccelStruct = mpGraphics->GetDevice()->createAccelStruct(desc);
			if(!aMesh.mpAccelStruct || !AllocMemory(aMesh))
			{
				Error("Out of memory for ray tracing\n");
				aMesh = cRayMeshNVRHI();
				// Do not try again before something changes.
				aMesh.mbOutdated = false;
				return false;
			}
			aMesh.mlVertexNum = aGeometry.mlVertexNum;
			aMesh.mlMaxIndexNum = aGeometry.mlMaxIndexNum;
		}

		mpGraphics->GetCommandList()->buildBottomLevelAccelStruct(aMesh.mpAccelStruct, &geometry, 1, flags);
		aMesh.mbOutdated = false;
		return true;
	}

	//-----------------------------------------------------------------------

	bool cRayTracingNVRHI::AllocMemory(cRayMeshNVRHI &aMesh)
	{
		nvrhi::IDevice *pDevice = mpGraphics->GetDevice();
		const nvrhi::MemoryRequirements required = pDevice->getAccelStructMemoryRequirements(aMesh.mpAccelStruct);

		for(int lAttempt=0; lAttempt<2; ++lAttempt)
		{
			for(size_t i=0; i<mvPages.size(); ++i)
			{
				if(!mvPages[i].mBlocks.Alloc(required.size, required.alignment, aMesh.mlOffset)) continue;
				if(!pDevice->bindAccelStructMemory(aMesh.mpAccelStruct, mvPages[i].mpHeap, aMesh.mlOffset))
				{
					mvPages[i].mBlocks.Free(aMesh.mlOffset, required.size);
					return false;
				}
				aMesh.mlPage = (int)i;
				aMesh.mlSize = required.size;
				return true;
			}

			nvrhi::HeapDesc desc;
			desc.capacity = std::max(klPageSize, required.size);
			desc.type = nvrhi::HeapType::DeviceLocal;
			desc.debugName = "Ray meshes";
			cMemoryPage page = { pDevice->createHeap(desc), cBlockListNVRHI(desc.capacity) };
			if(!page.mpHeap) return false;
			mvPages.push_back(page);
		}
		return false;
	}

	//-----------------------------------------------------------------------

	bool cRayTracingNVRHI::BuildScene()
	{
		// Every ray goes through this, and it is small enough to build it well in every frame.
		const nvrhi::rt::AccelStructBuildFlags flags = nvrhi::rt::AccelStructBuildFlags::PreferFastTrace;
		if(!mpScene || mvSceneInstances.size() > mlSceneCapacity)
		{
			if(mpScene) mvReleasedResources.push_back(mpScene.Get());
			mlSceneCapacity = std::max<size_t>(mvSceneInstances.size() * 3 / 2, 256);
			nvrhi::rt::AccelStructDesc desc;
			desc.setTopLevelMaxInstances(mlSceneCapacity);
			desc.buildFlags = flags;
			desc.debugName = "Ray scene";
			mpScene = mpGraphics->GetDevice()->createAccelStruct(desc);
			mpBindings = nullptr;
			if(!mpScene) return false;
		}
		mpGraphics->GetCommandList()->buildTopLevelAccelStruct(mpScene, mvSceneInstances.data(), mvSceneInstances.size(), flags);
		return true;
	}

	//-----------------------------------------------------------------------

	bool cRayTracingNVRHI::Upload(cDataBuffer &aBuffer, const void *apData, size_t alSize)
	{
		if(!aBuffer.mpBuffer || aBuffer.mpBuffer->getDesc().byteSize < alSize)
		{
			if(aBuffer.mpBuffer) mvReleasedResources.push_back(aBuffer.mpBuffer.Get());
			nvrhi::BufferDesc desc;
			desc.byteSize = std::max(alSize / aBuffer.mlStride * 3 / 2, (size_t)64) * aBuffer.mlStride;
			desc.structStride = (uint32_t)aBuffer.mlStride;
			desc.debugName = aBuffer.mpName;
			desc.initialState = nvrhi::ResourceStates::ShaderResource;
			desc.keepInitialState = true;
			aBuffer.mpBuffer = mpGraphics->GetDevice()->createBuffer(desc);
			mpBindings = nullptr;
			if(!aBuffer.mpBuffer) return false;
		}
		if(alSize > 0) mpGraphics->GetCommandList()->writeBuffer(aBuffer.mpBuffer, apData, alSize);
		return true;
	}

	//-----------------------------------------------------------------------

	uint32_t cRayTracingNVRHI::GetTextureNumber(iTexture *apTexture)
	{
		cTextureNVRHI *pTexture = static_cast<cTextureNVRHI*>(apTexture);
		nvrhi::ITexture *pData = pTexture ? pTexture->GetCurrentTexture() : NULL;
		nvrhi::ISampler *pSampler = pData ? pTexture->GetSampler() : mpGraphics->GetCachedSampler(nvrhi::SamplerDesc());
		if(pData == NULL) pData = mpGraphics->GetBlackTexture();
		return (uint32_t)mTextures.GetNumber(pData) | (GetSamplerNumber(pSampler) << 24);
	}

	//-----------------------------------------------------------------------

	uint32_t cRayTracingNVRHI::GetSamplerNumber(nvrhi::ISampler *apSampler)
	{
		const size_t lSampler = std::find(mvSamplers.begin(), mvSamplers.end(), apSampler) - mvSamplers.begin();
		if(lSampler < mvSamplers.size()) return (uint32_t)lSampler;
		// There are only a few combinations of filter and wrap mode.
		if(lSampler >= klRayTracingSamplers) return 0;
		mvSamplers.push_back(apSampler);
		mpBindings = nullptr;
		return (uint32_t)lSampler;
	}

	//-----------------------------------------------------------------------

	void cRayTracingNVRHI::SetSky(cRenderSettings *apSettings)
	{
		cTextureNVRHI *pTexture = static_cast<cTextureNVRHI*>(apSettings->mpSkyBoxTexture);
		nvrhi::ITexture *pData = pTexture ? pTexture->GetCurrentTexture() : NULL;
		if(pData && pData->getDesc().dimension != nvrhi::TextureDimension::TextureCube) pData = NULL;
		if(mpSky != pData)
		{
			if(mpSky) mvReleasedResources.push_back(mpSky.Get());
			mpSky = pData;
			mpBindings = nullptr;
		}
		mvSky[0] = apSettings->mSkyBoxColor.r;
		mvSky[1] = apSettings->mSkyBoxColor.g;
		mvSky[2] = apSettings->mSkyBoxColor.b;
		mvSky[3] = pData ? 1.0f + (float)GetSamplerNumber(pTexture->GetSampler()) : 0.0f;
	}

	//-----------------------------------------------------------------------

}
