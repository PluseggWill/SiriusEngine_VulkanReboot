#include "Gfx_ShadowMapPass.h"

#include "../../RenderContract/Gpu_DrawTemplate.h"
#include "../Gfx_Vertex.h"

#include <algorithm>
#include <array>

namespace {

constexpr uint32_t kMaterialIndexOffset = sizeof( glm::mat4 );
static_assert( kMaterialIndexOffset == 64, "ShadowMapObjectTable.vert materialIndex follows lightViewProj" );

}  // namespace

namespace Gfx_ShadowMapPass {

bool CreateResources( Rhi_Device& aDevice, const ResourcesInitDesc& aDesc, PassState& aState ) {
    if ( aState.myResourcesReady ) {
        return true;
    }
    if ( !Rhi::DeviceHasLogicalDevice( aDevice ) || aDesc.myDepthFormat == Rhi_Format::Undefined || !aDesc.myObjectSetLayout || !aDesc.myMaterialSetLayout
         || aDesc.myVertSpirv == nullptr || aDesc.myVertSpirvBytes == 0 || aDesc.myObjectTableVertSpirv == nullptr || aDesc.myObjectTableVertSpirvBytes == 0
         || aDesc.myFragSpirv == nullptr || aDesc.myFragSpirvBytes == 0 || aDesc.myShadowObjectBuffers == nullptr || aDesc.myFramesInFlight == 0u ) {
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
    push.mySizeBytes   = sizeof( glm::mat4 );

    Rhi::PipelineLayoutDesc layoutDesc{};
    Rhi_DescriptorSetLayout setLayouts[] = { aDesc.myObjectSetLayout, aDesc.myMaterialSetLayout };
    layoutDesc.mySetLayouts              = setLayouts;
    layoutDesc.mySetLayoutCount          = 2;
    layoutDesc.myPushRanges              = &push;
    layoutDesc.myPushRangeCount          = 1;
    aState.myLayout                      = Rhi::DeviceCreatePipelineLayout( aDevice, layoutDesc );
    if ( !aState.myLayout ) {
        DestroyResources( aDevice, aState );
        return false;
    }

    const std::array< Rhi::DescriptorSetLayoutBinding, 1 > objectTableBindings = { {
        { 0, Rhi_DescriptorType::StorageBuffer, 1, Rhi_ShaderStage::Vertex },
    } };
    Rhi::DescriptorSetLayoutDesc                           objectTableLayoutDesc{};
    objectTableLayoutDesc.myBindings     = objectTableBindings.data();
    objectTableLayoutDesc.myBindingCount = static_cast< uint32_t >( objectTableBindings.size() );
    aState.myObjectTableSetLayout        = Rhi::DeviceCreateDescriptorSetLayout( aDevice, objectTableLayoutDesc );
    if ( !aState.myObjectTableSetLayout ) {
        DestroyResources( aDevice, aState );
        return false;
    }

    // The table stores transforms only. Supply the material per draw or homogeneous indirect run.
    setLayouts[ 0 ]            = aState.myObjectTableSetLayout;
    push.mySizeBytes           = kMaterialIndexOffset + sizeof( uint32_t );
    aState.myObjectTableLayout = Rhi::DeviceCreatePipelineLayout( aDevice, layoutDesc );
    if ( !aState.myObjectTableLayout ) {
        DestroyResources( aDevice, aState );
        return false;
    }

    const std::array< Rhi::DescriptorPoolSize, 1 > objectTablePoolSizes = { {
        { Rhi_DescriptorType::StorageBuffer, aDesc.myFramesInFlight },
    } };
    Rhi::DescriptorPoolDesc                        objectTablePoolDesc{};
    objectTablePoolDesc.myMaxSets       = aDesc.myFramesInFlight;
    objectTablePoolDesc.myPoolSizes     = objectTablePoolSizes.data();
    objectTablePoolDesc.myPoolSizeCount = static_cast< uint32_t >( objectTablePoolSizes.size() );
    aState.myObjectTablePool            = Rhi::DeviceCreateDescriptorPool( aDevice, objectTablePoolDesc );
    if ( !aState.myObjectTablePool ) {
        DestroyResources( aDevice, aState );
        return false;
    }

    aState.myObjectTableSets.assign( aDesc.myFramesInFlight, Rhi_DescriptorSet{} );
    for ( uint32_t frame = 0; frame < aDesc.myFramesInFlight; ++frame ) {
        aState.myObjectTableSets[ frame ] = Rhi::DeviceAllocateDescriptorSet( aDevice, aState.myObjectTablePool, aState.myObjectTableSetLayout );
        if ( !aState.myObjectTableSets[ frame ] || !aDesc.myShadowObjectBuffers[ frame ] ) {
            DestroyResources( aDevice, aState );
            return false;
        }
        Rhi::DescriptorBufferWrite write{};
        write.mySet        = aState.myObjectTableSets[ frame ];
        write.myBinding    = 0;
        write.myType       = Rhi_DescriptorType::StorageBuffer;
        write.myBuffer     = aDesc.myShadowObjectBuffers[ frame ];
        write.myRangeBytes = 0;
        Rhi::DeviceUpdateDescriptorBuffers( aDevice, &write, 1 );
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

    Rhi_ShaderModule vert            = Rhi::DeviceCreateShaderModule( aDevice, aDesc.myVertSpirv, aDesc.myVertSpirvBytes );
    Rhi_ShaderModule objectTableVert = Rhi::DeviceCreateShaderModule( aDevice, aDesc.myObjectTableVertSpirv, aDesc.myObjectTableVertSpirvBytes );
    Rhi_ShaderModule frag            = Rhi::DeviceCreateShaderModule( aDevice, aDesc.myFragSpirv, aDesc.myFragSpirvBytes );
    if ( !vert || !objectTableVert || !frag ) {
        Rhi::DeviceDestroyShaderModule( aDevice, vert );
        Rhi::DeviceDestroyShaderModule( aDevice, objectTableVert );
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

    pipeDesc.myVertexShader      = objectTableVert;
    pipeDesc.myLayout            = aState.myObjectTableLayout;
    aState.myObjectTablePipeline = Rhi::DeviceCreateGraphicsPipeline( aDevice, pipeDesc );

    Rhi::DeviceDestroyShaderModule( aDevice, vert );
    Rhi::DeviceDestroyShaderModule( aDevice, objectTableVert );
    Rhi::DeviceDestroyShaderModule( aDevice, frag );
    if ( !aState.myPipeline || !aState.myObjectTablePipeline ) {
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
    if ( aState.myObjectTablePipeline ) {
        Rhi::DeviceDestroyPipeline( aDevice, aState.myObjectTablePipeline );
    }
    if ( aState.myLayout ) {
        Rhi::DeviceDestroyPipelineLayout( aDevice, aState.myLayout );
    }
    if ( aState.myObjectTableLayout ) {
        Rhi::DeviceDestroyPipelineLayout( aDevice, aState.myObjectTableLayout );
    }
    for ( Rhi_DescriptorSet& set : aState.myObjectTableSets ) {
        if ( set ) {
            Rhi::DeviceDestroyDescriptorSet( aDevice, set );
        }
    }
    aState.myObjectTableSets.clear();
    if ( aState.myObjectTablePool ) {
        Rhi::DeviceDestroyDescriptorPool( aDevice, aState.myObjectTablePool );
    }
    if ( aState.myObjectTableSetLayout ) {
        Rhi::DeviceDestroyDescriptorSetLayout( aDevice, aState.myObjectTableSetLayout );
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

RecordStats Record( Rhi_CommandList& aCmd, const GpuResources& aGpu, const RecordInput& aInput ) {
    if ( !Rhi::CommandListIsRecordingReady( aCmd ) ) {
        return {};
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
    const bool usesTable = aGpu.myRecordMode != RecordMode::DirectDynamicUbo;
    if ( usesTable ) {
        Rhi::CommandListBindDescriptorSet( aCmd, Rhi_PipelineBindPoint::Graphics, aGpu.myLayout, 0, aGpu.myObjectSet );
    }
    Rhi::CommandListSetViewport( aCmd, Rhi::Viewport{ 0.f, 0.f, static_cast< float >( mapSize ), static_cast< float >( mapSize ), 0.f, 1.f } );
    Rhi::CommandListSetScissor( aCmd, Rhi::Scissor{ 0, 0, mapSize, mapSize } );
    Rhi::CommandListSetDepthBias( aCmd, aInput.myDepthBiasConstant, 0.0f, aInput.myDepthBiasSlope );
    Rhi::CommandListPushConstants( aCmd, aGpu.myLayout, Rhi_ShaderStage::Vertex, 0, sizeof( aInput.myLightViewProj ), &aInput.myLightViewProj );

    RecordStats       stats{};
    Rhi_Buffer        boundVertexBuffer{};
    Rhi_Buffer        boundIndexBuffer{};
    Rhi_DescriptorSet lastMaterial{};
    uint32_t          boundDynamicOffset = UINT32_MAX;
    uint32_t          lastMaterialIndex  = UINT32_MAX;
    for ( uint32_t i = 0; i < aInput.myDrawCount; ) {
        const DrawItem& draw = aInput.myDraws[ i ];
        if ( ( draw.myCascadeMask & aInput.myCascadeBit ) == 0u ) {
            ++i;
            continue;
        }
        if ( boundVertexBuffer.myId != draw.myVertexBuffer.myId ) {
            Rhi::CommandListBindVertexBuffer( aCmd, 0, draw.myVertexBuffer, 0 );
            boundVertexBuffer = draw.myVertexBuffer;
        }
        if ( boundIndexBuffer.myId != draw.myIndexBuffer.myId ) {
            Rhi::CommandListBindIndexBuffer( aCmd, draw.myIndexBuffer, 0, Rhi_IndexType::Uint32 );
            boundIndexBuffer = draw.myIndexBuffer;
        }
        if ( !usesTable && boundDynamicOffset != draw.myDynamicOffset ) {
            Rhi::CommandListBindDescriptorSet( aCmd, Rhi_PipelineBindPoint::Graphics, aGpu.myLayout, 0, aGpu.myObjectSet, &draw.myDynamicOffset, 1 );
            boundDynamicOffset = draw.myDynamicOffset;
        }
        if ( lastMaterial.myId != draw.myMaterialSet.myId ) {
            Rhi::CommandListBindDescriptorSet( aCmd, Rhi_PipelineBindPoint::Graphics, aGpu.myLayout, 1, draw.myMaterialSet );
            lastMaterial = draw.myMaterialSet;
        }
        if ( usesTable && lastMaterialIndex != draw.myMaterialIndex ) {
            Rhi::CommandListPushConstants( aCmd, aGpu.myLayout, Rhi_ShaderStage::Vertex, kMaterialIndexOffset, sizeof( draw.myMaterialIndex ), &draw.myMaterialIndex );
            lastMaterialIndex = draw.myMaterialIndex;
        }

        uint32_t count = 1;
        if ( aGpu.myRecordMode == RecordMode::IndirectCpu ) {
            // Keep command and object slots stable across layers. A culled slot breaks a run.
            while ( count < aInput.myMaxIndirectCount && i + count < aInput.myDrawCount ) {
                const DrawItem& next = aInput.myDraws[ i + count ];
                if ( next.myVertexBuffer.myId != draw.myVertexBuffer.myId || next.myIndexBuffer.myId != draw.myIndexBuffer.myId || next.myMaterialIndex != draw.myMaterialIndex
                     || ( next.myCascadeMask & aInput.myCascadeBit ) == 0u ) {
                    break;
                }
                ++count;
            }
            constexpr uint32_t stride = sizeof( Gpu_DrawIndirectCommand );
            Rhi::CommandListDrawIndexedIndirect( aCmd, aInput.myIndirectBuffer, static_cast< uint64_t >( i ) * stride, count, stride );
        }
        else {
            Rhi::CommandListDrawIndexed( aCmd, draw.myIndexCount, 1, 0, 0, usesTable ? i : 0u );
        }
        ++stats.myDrawCalls;
        stats.myCommandCount += count;
        stats.myIndexCount += static_cast< uint64_t >( draw.myIndexCount ) * count;
        i += count;
    }

    Rhi::CommandListEndRenderPass( aCmd );

    if ( aInput.myDebugLabels ) {
        Rhi::CommandListEndDebugLabel( aCmd );
    }
    return stats;
}

}  // namespace Gfx_ShadowMapPass
