#include "Gfx_ShadowMapPass.h"

#include "../Gfx_Vertex.h"
#include "../Lighting/Gfx_LightingMath.h"

#include <algorithm>

namespace {

struct ShadowPushConstants {
    alignas( 16 ) glm::mat4 myLightViewProj;
};
static_assert( sizeof( ShadowPushConstants ) == 64, "ShadowPushConstants must match ShadowMap.vert push block" );

}  // namespace

namespace Gfx_ShadowMapPass {

bool CreateResources( Rhi_Device& aDevice, const ResourcesInitDesc& aDesc, PassState& aState ) {
    if ( aState.myResourcesReady ) {
        return true;
    }
    if ( !Rhi::DeviceHasLogicalDevice( aDevice ) || aDesc.myDepthFormat == Rhi_Format::Undefined || !aDesc.myObjectSetLayout || !aDesc.myMaterialSetLayout
         || aDesc.myVertSpirv == nullptr || aDesc.myVertSpirvBytes == 0 || aDesc.myFragSpirv == nullptr || aDesc.myFragSpirvBytes == 0 ) {
        return false;
    }

    const uint32_t cascadeCount = std::max( 1u, std::min( aDesc.myCascadeCount, kMaxCascades ) );
    const uint32_t mapSize      = aDesc.myMapSize > 0u ? aDesc.myMapSize : kMapSizePreferred;

    Rhi::TextureDesc texDesc{};
    texDesc.myWidth       = mapSize;
    texDesc.myHeight      = mapSize;
    texDesc.myArrayLayers = cascadeCount;
    texDesc.myFormat      = aDesc.myDepthFormat;
    texDesc.myUsage       = Rhi_ImageUsage::DepthStencilAttachment | Rhi_ImageUsage::Sampled;
    texDesc.myMemory      = Rhi_MemoryUsage::GpuOnly;
    aState.myDepth        = Rhi::DeviceCreateTexture( aDevice, texDesc );
    if ( !aState.myDepth ) {
        if ( mapSize > kMapSizeFallback ) {
            ResourcesInitDesc fallbackDesc = aDesc;
            fallbackDesc.myMapSize         = kMapSizeFallback;
            return CreateResources( aDevice, fallbackDesc, aState );
        }
        DestroyResources( aDevice, aState );
        return false;
    }

    aState.myMapSize      = mapSize;
    aState.myCascadeCount = cascadeCount;

    Rhi::AttachmentDesc depthAttachment{};
    depthAttachment.myFormat        = aDesc.myDepthFormat;
    depthAttachment.myLoadOp        = Rhi_AttachmentLoadOp::Clear;
    depthAttachment.myStoreOp       = Rhi_AttachmentStoreOp::Store;
    depthAttachment.myInitialLayout = Rhi_ImageLayout::DepthStencilAttachment;
    depthAttachment.myFinalLayout   = Rhi_ImageLayout::DepthStencilReadOnly;
    depthAttachment.mySampleCount   = 1;

    Rhi::RenderPassDesc rpDesc{};
    rpDesc.myAttachments                 = &depthAttachment;
    rpDesc.myAttachmentCount             = 1;
    rpDesc.myColorAttachmentCount        = 0;
    rpDesc.myHasDepthStencil             = true;
    rpDesc.myDepthStencilAttachmentIndex = 0;
    aState.myRenderPass                  = Rhi::DeviceCreateRenderPass( aDevice, rpDesc );
    if ( !aState.myRenderPass ) {
        DestroyResources( aDevice, aState );
        return false;
    }

    for ( uint32_t layer = 0; layer < cascadeCount; ++layer ) {
        aState.myCascadeLayerViews[ layer ] = Rhi::DeviceCreateTextureArrayLayerView( aDevice, aState.myDepth, layer );
        if ( !aState.myCascadeLayerViews[ layer ] ) {
            DestroyResources( aDevice, aState );
            return false;
        }

        const Rhi_Texture    fbAttachments[] = { aState.myCascadeLayerViews[ layer ] };
        Rhi::FramebufferDesc fbDesc{};
        fbDesc.myRenderPass            = aState.myRenderPass;
        fbDesc.myAttachments           = fbAttachments;
        fbDesc.myAttachmentCount       = 1;
        fbDesc.myWidth                 = mapSize;
        fbDesc.myHeight                = mapSize;
        aState.myFramebuffers[ layer ] = Rhi::DeviceCreateFramebuffer( aDevice, fbDesc );
        if ( !aState.myFramebuffers[ layer ] ) {
            DestroyResources( aDevice, aState );
            return false;
        }
    }

    Rhi::PushConstantRangeDesc push{};
    push.myStages      = Rhi_ShaderStage::Vertex;
    push.myOffsetBytes = 0;
    push.mySizeBytes   = static_cast< uint32_t >( sizeof( ShadowPushConstants ) );

    Rhi::PipelineLayoutDesc       layoutDesc{};
    const Rhi_DescriptorSetLayout setLayouts[] = { aDesc.myObjectSetLayout, aDesc.myMaterialSetLayout };
    layoutDesc.mySetLayouts                    = setLayouts;
    layoutDesc.mySetLayoutCount                = 2;
    layoutDesc.myPushRanges                    = &push;
    layoutDesc.myPushRangeCount                = 1;
    aState.myLayout                            = Rhi::DeviceCreatePipelineLayout( aDevice, layoutDesc );
    if ( !aState.myLayout ) {
        DestroyResources( aDevice, aState );
        return false;
    }

    Rhi::SamplerDesc compareSampler{};
    compareSampler.myMagFilter     = Rhi_Filter::Linear;
    compareSampler.myMinFilter     = Rhi_Filter::Linear;
    compareSampler.myAddressU      = Rhi_AddressMode::ClampToBorder;
    compareSampler.myAddressV      = Rhi_AddressMode::ClampToBorder;
    compareSampler.myAddressW      = Rhi_AddressMode::ClampToBorder;
    compareSampler.myCompareEnable = true;
    compareSampler.myCompareOp     = Rhi_CompareOp::GreaterOrEqual;
    aState.myCompareSampler        = Rhi::DeviceCreateSampler( aDevice, compareSampler );
    if ( !aState.myCompareSampler ) {
        DestroyResources( aDevice, aState );
        return false;
    }

    Rhi::SamplerDesc readSampler{};
    readSampler.myMagFilter   = Rhi_Filter::Nearest;
    readSampler.myMinFilter   = Rhi_Filter::Nearest;
    readSampler.myAddressU    = Rhi_AddressMode::ClampToBorder;
    readSampler.myAddressV    = Rhi_AddressMode::ClampToBorder;
    readSampler.myAddressW    = Rhi_AddressMode::ClampToBorder;
    aState.myDepthReadSampler = Rhi::DeviceCreateSampler( aDevice, readSampler );
    if ( !aState.myDepthReadSampler ) {
        DestroyResources( aDevice, aState );
        return false;
    }

    Rhi_ShaderModule vert = Rhi::DeviceCreateShaderModule( aDevice, aDesc.myVertSpirv, aDesc.myVertSpirvBytes );
    Rhi_ShaderModule frag = Rhi::DeviceCreateShaderModule( aDevice, aDesc.myFragSpirv, aDesc.myFragSpirvBytes );
    if ( !vert || !frag ) {
        Rhi::DeviceDestroyShaderModule( aDevice, vert );
        Rhi::DeviceDestroyShaderModule( aDevice, frag );
        DestroyResources( aDevice, aState );
        return false;
    }

    Rhi::GraphicsPipelineDesc pipeDesc{};
    pipeDesc.myVertexShader           = vert;
    pipeDesc.myFragmentShader         = frag;
    pipeDesc.myLayout                 = aState.myLayout;
    pipeDesc.myRenderPass             = aState.myRenderPass;
    pipeDesc.myColorAttachmentCount   = 0;
    pipeDesc.mySampleCount            = 1;
    pipeDesc.myCullMode               = Rhi_CullMode::None;
    pipeDesc.myDepthTestEnable        = true;
    pipeDesc.myDepthWriteEnable       = true;
    pipeDesc.myDepthCompareOp         = Rhi_CompareOp::Greater;
    pipeDesc.myBlendEnable            = false;
    pipeDesc.myDynamicViewportScissor = true;
    pipeDesc.myDynamicDepthBias       = true;
    pipeDesc.myVertexInput            = Gfx_MakeStandardVertexInputDesc();

    aState.myPipeline = Rhi::DeviceCreateGraphicsPipeline( aDevice, pipeDesc );
    Rhi::DeviceDestroyShaderModule( aDevice, vert );
    Rhi::DeviceDestroyShaderModule( aDevice, frag );
    if ( !aState.myPipeline ) {
        DestroyResources( aDevice, aState );
        return false;
    }

    aState.myResourcesReady = true;
    return true;
}

void DestroyResources( Rhi_Device& aDevice, PassState& aState ) {
    if ( aState.myPipeline ) {
        Rhi::DeviceDestroyPipeline( aDevice, aState.myPipeline );
    }
    if ( aState.myLayout ) {
        Rhi::DeviceDestroyPipelineLayout( aDevice, aState.myLayout );
    }
    if ( aState.myCompareSampler ) {
        Rhi::DeviceDestroySampler( aDevice, aState.myCompareSampler );
    }
    if ( aState.myDepthReadSampler ) {
        Rhi::DeviceDestroySampler( aDevice, aState.myDepthReadSampler );
    }
    for ( uint32_t i = 0; i < kMaxCascades; ++i ) {
        if ( aState.myFramebuffers[ i ] ) {
            Rhi::DeviceDestroyFramebuffer( aDevice, aState.myFramebuffers[ i ] );
        }
        if ( aState.myCascadeLayerViews[ i ] ) {
            Rhi::DeviceDestroyTexture( aDevice, aState.myCascadeLayerViews[ i ] );
        }
    }
    if ( aState.myRenderPass ) {
        Rhi::DeviceDestroyRenderPass( aDevice, aState.myRenderPass );
    }
    if ( aState.myDepth ) {
        Rhi::DeviceDestroyTexture( aDevice, aState.myDepth );
    }
    aState.myResourcesReady = false;
}

void Record( Rhi_CommandList& aCmd, const GpuResources& aGpu, const RecordInput& aInput ) {
    if ( !Rhi::CommandListIsRecordingReady( aCmd ) ) {
        return;
    }

    const Rhi::ClearValue clear = Rhi::MakeClearDepthStencil( 0.0f, 0 );

    Rhi::RenderPassBeginInfo begin{};
    begin.myRenderPass  = aGpu.myRenderPass;
    begin.myFramebuffer = aGpu.myFramebuffer;
    begin.myClears      = &clear;
    begin.myClearCount  = 1;

    const uint32_t mapSize = aInput.myMapSize > 0u ? aInput.myMapSize : kMapSizePreferred;
    begin.myWidth          = mapSize;
    begin.myHeight         = mapSize;

    if ( aInput.myDebugLabels ) {
        if ( aInput.myCascadeDebugName != nullptr ) {
            Rhi::CommandListBeginDebugLabel( aCmd, aInput.myCascadeDebugName );
        }
        else {
            Rhi::CommandListBeginDebugLabel( aCmd, "Pass=ShadowMap" );
        }
    }

    Rhi::CommandListBeginRenderPass( aCmd, begin );
    Rhi::CommandListBindPipeline( aCmd, Rhi_PipelineBindPoint::Graphics, aGpu.myPipeline );
    Rhi::CommandListSetViewport( aCmd, Rhi::Viewport{ 0.f, 0.f, static_cast< float >( mapSize ), static_cast< float >( mapSize ), 0.f, 1.f } );
    Rhi::CommandListSetScissor( aCmd, Rhi::Scissor{ 0, 0, mapSize, mapSize } );
    Rhi::CommandListSetDepthBias( aCmd, aInput.myDepthBiasConstant, 0.0f, aInput.myDepthBiasSlope );
    Rhi::CommandListPushConstants( aCmd, aGpu.myLayout, Rhi_ShaderStage::Vertex, 0, sizeof( aInput.myLightViewProj ), &aInput.myLightViewProj );

    Rhi_DescriptorSet lastMaterial{};
    for ( uint32_t i = 0; i < aInput.myDrawCount; ++i ) {
        const DrawItem& draw = aInput.myDraws[ i ];
        // Per-draw light-clip cull: cheap reject only; far cascades still keep most outdoor casters.
        if ( draw.myHasWorldBounds && !Gfx_LightingMath::Gfx_BoundsOverlapsLightClip( aInput.myLightViewProj, draw.myWorldBounds ) ) {
            continue;
        }
        Rhi::CommandListBindVertexBuffer( aCmd, 0, draw.myVertexBuffer, 0 );
        Rhi::CommandListBindIndexBuffer( aCmd, draw.myIndexBuffer, 0, Rhi_IndexType::Uint32 );
        Rhi::CommandListBindDescriptorSet( aCmd, Rhi_PipelineBindPoint::Graphics, aGpu.myLayout, 0, aGpu.myObjectSet, &draw.myDynamicOffset, 1 );
        if ( lastMaterial.myId != draw.myMaterialSet.myId ) {
            Rhi::CommandListBindDescriptorSet( aCmd, Rhi_PipelineBindPoint::Graphics, aGpu.myLayout, 1, draw.myMaterialSet );
            lastMaterial = draw.myMaterialSet;
        }
        if ( aInput.myDrawCallsOut != nullptr ) {
            ( *aInput.myDrawCallsOut )++;
        }
        Rhi::CommandListDrawIndexed( aCmd, draw.myIndexCount, 1, 0, 0, 0 );
    }

    Rhi::CommandListEndRenderPass( aCmd );

    if ( aInput.myDebugLabels ) {
        Rhi::CommandListEndDebugLabel( aCmd );
    }
}

}  // namespace Gfx_ShadowMapPass
