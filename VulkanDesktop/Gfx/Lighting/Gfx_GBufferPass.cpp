#include "Gfx_GBufferPass.h"

#include "../Gfx_Vertex.h"

#include <array>

namespace Gfx_GBufferPass {
namespace {

    constexpr Rhi_Format kAlbedoFormat          = Rhi_Format::RGBA8_Unorm;
    constexpr Rhi_Format kNormalRoughnessFormat = Rhi_Format::RGBA16_Sfloat;
    constexpr Rhi_Format kWorldPositionFormat   = Rhi_Format::RGBA16_Sfloat;
    constexpr Rhi_Format kMotionVectorFormat    = Rhi_Format::RG16_Sfloat;

    void DestroyResourcesOnly( Rhi_Device& aDevice, PassState& aState ) {
        if ( aState.myFramebuffer ) {
            Rhi::DeviceDestroyFramebuffer( aDevice, aState.myFramebuffer );
        }
        if ( aState.myRenderPass ) {
            Rhi::DeviceDestroyRenderPass( aDevice, aState.myRenderPass );
        }
        if ( aState.myDepth ) {
            Rhi::DeviceDestroyTexture( aDevice, aState.myDepth );
        }
        if ( aState.myEmissionOcclusion )
            Rhi::DeviceDestroyTexture( aDevice, aState.myEmissionOcclusion );
        if ( aState.myMotionVector ) {
            Rhi::DeviceDestroyTexture( aDevice, aState.myMotionVector );
        }
        if ( aState.myWorldPosition ) {
            Rhi::DeviceDestroyTexture( aDevice, aState.myWorldPosition );
        }
        if ( aState.myNormalRoughness ) {
            Rhi::DeviceDestroyTexture( aDevice, aState.myNormalRoughness );
        }
        if ( aState.myAlbedo ) {
            Rhi::DeviceDestroyTexture( aDevice, aState.myAlbedo );
        }
        aState.myWidth          = 0;
        aState.myHeight         = 0;
        aState.myDepthFormat    = Rhi_Format::Undefined;
        aState.myResourcesReady = false;
    }

    Rhi_Texture CreateColorTarget( Rhi_Device& aDevice, uint32_t aWidth, uint32_t aHeight, Rhi_Format aFormat ) {
        Rhi::TextureDesc desc{};
        desc.myWidth  = aWidth;
        desc.myHeight = aHeight;
        desc.myFormat = aFormat;
        desc.myUsage  = Rhi_ImageUsage::ColorAttachment | Rhi_ImageUsage::Sampled | Rhi_ImageUsage::TransferSrc;
        desc.myMemory = Rhi_MemoryUsage::GpuOnly;
        return Rhi::DeviceCreateTexture( aDevice, desc );
    }

    Rhi_Pipeline CreatePipeline( Rhi_Device& aDevice, const PipelineInitDesc& aDesc, Rhi_PipelineLayout aLayout, const void* aFragSpirv, size_t aFragSpirvBytes,
                                 Rhi_RenderPass aRenderPass ) {
        if ( !aLayout || aDesc.myVertSpirv == nullptr || aDesc.myVertSpirvBytes == 0 || aFragSpirv == nullptr || aFragSpirvBytes == 0 ) {
            return {};
        }

        Rhi_ShaderModule vert = Rhi::DeviceCreateShaderModule( aDevice, aDesc.myVertSpirv, aDesc.myVertSpirvBytes );
        Rhi_ShaderModule frag = Rhi::DeviceCreateShaderModule( aDevice, aFragSpirv, aFragSpirvBytes );
        if ( !vert || !frag ) {
            Rhi::DeviceDestroyShaderModule( aDevice, vert );
            Rhi::DeviceDestroyShaderModule( aDevice, frag );
            return {};
        }

        Rhi::GraphicsPipelineDesc pipe{};
        pipe.myVertexShader           = vert;
        pipe.myFragmentShader         = frag;
        pipe.myLayout                 = aLayout;
        pipe.myRenderPass             = aRenderPass;
        pipe.myColorAttachmentCount   = 5;
        pipe.mySampleCount            = 1;
        pipe.myCullMode               = Rhi_CullMode::None;
        pipe.myTopology               = Rhi_PrimitiveTopology::TriangleList;
        pipe.myDepthTestEnable        = true;
        pipe.myDepthWriteEnable       = true;
        pipe.myDepthCompareOp         = Rhi_CompareOp::Less;
        pipe.myBlendEnable            = false;
        pipe.myDynamicViewportScissor = true;
        pipe.myVertexInput            = Gfx_MakeStandardVertexInputDesc();

        Rhi_Pipeline pipeline = Rhi::DeviceCreateGraphicsPipeline( aDevice, pipe );
        Rhi::DeviceDestroyShaderModule( aDevice, vert );
        Rhi::DeviceDestroyShaderModule( aDevice, frag );
        return pipeline;
    }

}  // namespace

bool CreateOrRecreateResources( Rhi_Device& aDevice, const ResourcesInitDesc& aDesc, PassState& aState ) {
    if ( !Rhi::DeviceHasLogicalDevice( aDevice ) || aDesc.myWidth == 0 || aDesc.myHeight == 0 || aDesc.myDepthFormat == Rhi_Format::Undefined ) {
        return false;
    }
    if ( aState.myResourcesReady && aState.myWidth == aDesc.myWidth && aState.myHeight == aDesc.myHeight && aState.myDepthFormat == aDesc.myDepthFormat ) {
        return true;
    }

    Destroy( aDevice, aState );

    aState.myAlbedo          = CreateColorTarget( aDevice, aDesc.myWidth, aDesc.myHeight, kAlbedoFormat );
    aState.myNormalRoughness = CreateColorTarget( aDevice, aDesc.myWidth, aDesc.myHeight, kNormalRoughnessFormat );
    aState.myWorldPosition   = CreateColorTarget( aDevice, aDesc.myWidth, aDesc.myHeight, kWorldPositionFormat );
    aState.myMotionVector    = CreateColorTarget( aDevice, aDesc.myWidth, aDesc.myHeight, kMotionVectorFormat );

    aState.myEmissionOcclusion = CreateColorTarget( aDevice, aDesc.myWidth, aDesc.myHeight, kNormalRoughnessFormat );

    Rhi::TextureDesc depthDesc{};
    depthDesc.myWidth  = aDesc.myWidth;
    depthDesc.myHeight = aDesc.myHeight;
    depthDesc.myFormat = aDesc.myDepthFormat;
    depthDesc.myUsage  = Rhi_ImageUsage::DepthStencilAttachment | Rhi_ImageUsage::TransferSrc | Rhi_ImageUsage::Sampled;
    depthDesc.myMemory = Rhi_MemoryUsage::GpuOnly;
    aState.myDepth     = Rhi::DeviceCreateTexture( aDevice, depthDesc );

    if ( !aState.myAlbedo || !aState.myNormalRoughness || !aState.myWorldPosition || !aState.myEmissionOcclusion || !aState.myMotionVector || !aState.myDepth ) {
        DestroyResourcesOnly( aDevice, aState );
        return false;
    }

    const std::array< Rhi::AttachmentDesc, 6 > attachments  = { {
        { kAlbedoFormat, Rhi_AttachmentLoadOp::Clear, Rhi_AttachmentStoreOp::Store, Rhi_ImageLayout::Undefined, Rhi_ImageLayout::ShaderReadOnly, 1 },
        { kNormalRoughnessFormat, Rhi_AttachmentLoadOp::Clear, Rhi_AttachmentStoreOp::Store, Rhi_ImageLayout::Undefined, Rhi_ImageLayout::ShaderReadOnly, 1 },
        { kWorldPositionFormat, Rhi_AttachmentLoadOp::Clear, Rhi_AttachmentStoreOp::Store, Rhi_ImageLayout::Undefined, Rhi_ImageLayout::ShaderReadOnly, 1 },
        { kMotionVectorFormat, Rhi_AttachmentLoadOp::Clear, Rhi_AttachmentStoreOp::Store, Rhi_ImageLayout::Undefined, Rhi_ImageLayout::ShaderReadOnly, 1 },
        { kNormalRoughnessFormat, Rhi_AttachmentLoadOp::Clear, Rhi_AttachmentStoreOp::Store, Rhi_ImageLayout::Undefined, Rhi_ImageLayout::ShaderReadOnly, 1 },
        { aDesc.myDepthFormat, Rhi_AttachmentLoadOp::Clear, Rhi_AttachmentStoreOp::Store, Rhi_ImageLayout::Undefined, Rhi_ImageLayout::DepthStencilAttachment, 1 },
    } };
    const std::array< uint32_t, 5 >            colorIndices = { 0, 1, 2, 3, 4 };

    Rhi::RenderPassDesc rpDesc{};
    rpDesc.myAttachments                 = attachments.data();
    rpDesc.myAttachmentCount             = static_cast< uint32_t >( attachments.size() );
    rpDesc.myColorAttachmentIndices      = colorIndices.data();
    rpDesc.myColorAttachmentCount        = static_cast< uint32_t >( colorIndices.size() );
    rpDesc.myHasDepthStencil             = true;
    rpDesc.myDepthStencilAttachmentIndex = 5;
    aState.myRenderPass                  = Rhi::DeviceCreateRenderPass( aDevice, rpDesc );
    if ( !aState.myRenderPass ) {
        DestroyResourcesOnly( aDevice, aState );
        return false;
    }

    const std::array< Rhi_Texture, 6 > fbAttachments = { aState.myAlbedo,       aState.myNormalRoughness,   aState.myWorldPosition,
                                                         aState.myMotionVector, aState.myEmissionOcclusion, aState.myDepth };
    Rhi::FramebufferDesc               fbDesc{};
    fbDesc.myRenderPass      = aState.myRenderPass;
    fbDesc.myAttachments     = fbAttachments.data();
    fbDesc.myAttachmentCount = static_cast< uint32_t >( fbAttachments.size() );
    fbDesc.myWidth           = aDesc.myWidth;
    fbDesc.myHeight          = aDesc.myHeight;
    aState.myFramebuffer     = Rhi::DeviceCreateFramebuffer( aDevice, fbDesc );
    if ( !aState.myFramebuffer ) {
        DestroyResourcesOnly( aDevice, aState );
        return false;
    }

    aState.myWidth          = aDesc.myWidth;
    aState.myHeight         = aDesc.myHeight;
    aState.myDepthFormat    = aDesc.myDepthFormat;
    aState.myResourcesReady = true;
    return true;
}

bool RecreatePipelines( Rhi_Device& aDevice, const PipelineInitDesc& aDesc, PassState& aState ) {
    if ( !aState.myResourcesReady || !aState.myRenderPass || !aDesc.myBatchLayout ) {
        return false;
    }

    DestroyPipelines( aDevice, aState );

    aState.myPipeline = CreatePipeline( aDevice, aDesc, aDesc.myBatchLayout, aDesc.myFragSpirv, aDesc.myFragSpirvBytes, aState.myRenderPass );
    if ( !aState.myPipeline ) {
        return false;
    }

    if ( aDesc.myCreateBindless ) {
        aState.myBindlessPipeline = CreatePipeline( aDevice, aDesc, aDesc.myBindlessLayout, aDesc.myBindlessFragSpirv, aDesc.myBindlessFragBytes, aState.myRenderPass );
        if ( !aState.myBindlessPipeline ) {
            return false;
        }
    }
    return true;
}

void DestroyPipelines( Rhi_Device& aDevice, PassState& aState ) {
    if ( aState.myPipeline ) {
        Rhi::DeviceDestroyPipeline( aDevice, aState.myPipeline );
    }
    if ( aState.myBindlessPipeline ) {
        Rhi::DeviceDestroyPipeline( aDevice, aState.myBindlessPipeline );
    }
}

void Destroy( Rhi_Device& aDevice, PassState& aState ) {
    DestroyPipelines( aDevice, aState );
    DestroyResourcesOnly( aDevice, aState );
}

}  // namespace Gfx_GBufferPass
