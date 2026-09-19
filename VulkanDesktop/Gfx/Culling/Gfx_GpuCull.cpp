// Module: Gfx_GpuCull — CPU reference for EntityCull.comp (G1 parity vs CPU draw-stream cull).
#include "Gfx_GpuCull.h"

#include "../Gfx_DrawExtract.h"
#include "../Scene/Gfx_SceneSoA.h"
#include "Gfx_DrawCullSort.h"

#include <algorithm>
#include <array>

namespace {

bool IsEntitySlotVisibleForGpuCull( const Gfx_SceneSoA& aScene, const Gfx_CullViewParams& aView, uint32_t aSlot, const Gfx_FrustumPlanes& aFrustum ) {
    // Inactive slots upload layerMask == 0 in entity-record SSBO; shader rejects before frustum test.
    if ( !aScene.IsSlotActive( aSlot ) ) {
        return false;
    }

    const uint32_t layerMask = aScene.GetLayerMask( aSlot );
    if ( layerMask == 0u || ( layerMask & aView.myViewLayerMask ) == 0u ) {
        return false;
    }

    return Gfx_IsBoundsVisible( aScene.GetBounds( aSlot ), aFrustum );
}

void AppendCullVisibleEntitySlots( const Gfx_ExtractResult& aPass, std::vector< uint32_t >& aOutSlots ) {
    for ( const Gfx_DrawInstance& draw : aPass.myDrawInstances ) {
        aOutSlots.push_back( draw.myEntityIndex );
    }
}

void SortUniqueInPlace( std::vector< uint32_t >& aSlots ) {
    std::sort( aSlots.begin(), aSlots.end() );
    aSlots.erase( std::unique( aSlots.begin(), aSlots.end() ), aSlots.end() );
}

}  // namespace

bool Gfx_IsEntitySlotVisibleForGpuCull( const Gfx_SceneSoA& aScene, const Gfx_CullViewParams& aView, uint32_t aSlot ) {
    const Gfx_FrustumPlanes frustum = Gfx_BuildFrustumFromViewProj( aView.myProj * aView.myView );
    return IsEntitySlotVisibleForGpuCull( aScene, aView, aSlot, frustum );
}

void Gfx_CollectCpuCullVisibleSlots( const Gfx_SceneSoA& aScene, const Gfx_CullViewParams& aView, std::vector< uint32_t >& aOutSlots ) {
    aOutSlots.clear();

    Gfx_FrameExtract extract{};
    Gfx_ExtractDrawInstances( aScene, aView, 0, extract );
    Gfx_CullDrawInstancesInPlace( aScene, aView, extract.myOpaque );
    Gfx_CullDrawInstancesInPlace( aScene, aView, extract.myTransparent );

    aOutSlots.reserve( extract.myOpaque.myDrawInstances.size() + extract.myTransparent.myDrawInstances.size() );
    AppendCullVisibleEntitySlots( extract.myOpaque, aOutSlots );
    AppendCullVisibleEntitySlots( extract.myTransparent, aOutSlots );
    SortUniqueInPlace( aOutSlots );
}

void Gfx_CollectGpuCullVisibleSlots( const Gfx_SceneSoA& aScene, const Gfx_CullViewParams& aView, std::vector< uint32_t >& aOutSlots ) {
    aOutSlots.clear();

    const Gfx_FrustumPlanes frustum   = Gfx_BuildFrustumFromViewProj( aView.myProj * aView.myView );
    const uint32_t          slotCount = aScene.GetSlotCount();
    for ( uint32_t slot = 0; slot < slotCount; ++slot ) {
        if ( IsEntitySlotVisibleForGpuCull( aScene, aView, slot, frustum ) ) {
            aOutSlots.push_back( slot );
        }
    }
}

bool Gfx_AreCpuGpuCullVisibleSlotsEqual( const Gfx_SceneSoA& aScene, const Gfx_CullViewParams& aView ) {
    std::vector< uint32_t > cpuSlots;
    std::vector< uint32_t > gpuSlots;
    Gfx_CollectCpuCullVisibleSlots( aScene, aView, cpuSlots );
    Gfx_CollectGpuCullVisibleSlots( aScene, aView, gpuSlots );
    return cpuSlots == gpuSlots;
}

namespace Gfx_GpuCull {

namespace {

    uint32_t ClampFrameCount( uint32_t aFramesInFlight ) {
        return aFramesInFlight > 0u && aFramesInFlight < kMaxFramesInFlight ? aFramesInFlight : kMaxFramesInFlight;
    }

    void FillDescriptorSets( Rhi_Device& aDevice, PassState& aState, uint32_t aFramesInFlight ) {
        const uint32_t frames = ClampFrameCount( aFramesInFlight );
        for ( uint32_t frame = 0; frame < frames; ++frame ) {
            std::array< Rhi::DescriptorBufferWrite, 3 > writes{};
            writes[ 0 ].mySet        = aState.mySets[ frame ];
            writes[ 0 ].myBinding    = 0;
            writes[ 0 ].myType       = Rhi_DescriptorType::StorageBuffer;
            writes[ 0 ].myBuffer     = aState.myEntityRecordBuffers[ frame ];
            writes[ 0 ].myRangeBytes = 0;

            writes[ 1 ].mySet        = aState.mySets[ frame ];
            writes[ 1 ].myBinding    = 1;
            writes[ 1 ].myType       = Rhi_DescriptorType::StorageBuffer;
            writes[ 1 ].myBuffer     = aState.myIndirectBuffers[ frame ];
            writes[ 1 ].myRangeBytes = 0;

            writes[ 2 ].mySet         = aState.mySets[ frame ];
            writes[ 2 ].myBinding     = 2;
            writes[ 2 ].myType        = Rhi_DescriptorType::StorageBuffer;
            writes[ 2 ].myBuffer      = aState.myVisibleCountBuffers[ frame ];
            writes[ 2 ].myRangeBytes  = sizeof( uint32_t );
            writes[ 2 ].myOffsetBytes = 0;

            Rhi::DeviceUpdateDescriptorBuffers( aDevice, writes.data(), static_cast< uint32_t >( writes.size() ) );
        }
    }

}  // namespace

bool CreatePipeline( Rhi_Device& aDevice, const PipelineInitDesc& aDesc, PassState& aState ) {
    if ( aState.myPipelineReady ) {
        return true;
    }
    if ( !Rhi::DeviceHasLogicalDevice( aDevice ) || aDesc.mySpirvCode == nullptr || aDesc.mySpirvBytes == 0 ) {
        return false;
    }

    const std::array< Rhi::DescriptorSetLayoutBinding, 3 > bindings = { {
        { 0, Rhi_DescriptorType::StorageBuffer, 1, Rhi_ShaderStage::Compute },
        { 1, Rhi_DescriptorType::StorageBuffer, 1, Rhi_ShaderStage::Compute },
        { 2, Rhi_DescriptorType::StorageBuffer, 1, Rhi_ShaderStage::Compute },
    } };
    Rhi::DescriptorSetLayoutDesc                           setLayoutDesc{};
    setLayoutDesc.myBindings     = bindings.data();
    setLayoutDesc.myBindingCount = static_cast< uint32_t >( bindings.size() );
    aState.mySetLayout           = Rhi::DeviceCreateDescriptorSetLayout( aDevice, setLayoutDesc );
    if ( !aState.mySetLayout ) {
        DestroyPipeline( aDevice, aState );
        return false;
    }

    const uint32_t                                 frames    = ClampFrameCount( aDesc.myFramesInFlight );
    const std::array< Rhi::DescriptorPoolSize, 1 > poolSizes = { {
        { Rhi_DescriptorType::StorageBuffer, frames * 3u },
    } };
    Rhi::DescriptorPoolDesc                        poolDesc{};
    poolDesc.myMaxSets       = frames;
    poolDesc.myPoolSizes     = poolSizes.data();
    poolDesc.myPoolSizeCount = static_cast< uint32_t >( poolSizes.size() );
    aState.myPool            = Rhi::DeviceCreateDescriptorPool( aDevice, poolDesc );
    if ( !aState.myPool ) {
        DestroyPipeline( aDevice, aState );
        return false;
    }

    Rhi::PushConstantRangeDesc push{};
    push.myStages      = Rhi_ShaderStage::Compute;
    push.myOffsetBytes = 0;
    push.mySizeBytes   = sizeof( Gpu_CullPushConstants );

    Rhi::PipelineLayoutDesc layoutDesc{};
    layoutDesc.mySetLayouts     = &aState.mySetLayout;
    layoutDesc.mySetLayoutCount = 1;
    layoutDesc.myPushRanges     = &push;
    layoutDesc.myPushRangeCount = 1;
    aState.myLayout             = Rhi::DeviceCreatePipelineLayout( aDevice, layoutDesc );
    if ( !aState.myLayout ) {
        DestroyPipeline( aDevice, aState );
        return false;
    }

    Rhi_ShaderModule shader = Rhi::DeviceCreateShaderModule( aDevice, aDesc.mySpirvCode, aDesc.mySpirvBytes );
    if ( !shader ) {
        DestroyPipeline( aDevice, aState );
        return false;
    }
    Rhi::ComputePipelineDesc pipeDesc{};
    pipeDesc.myShader = shader;
    pipeDesc.myLayout = aState.myLayout;
    aState.myPipeline = Rhi::DeviceCreateComputePipeline( aDevice, pipeDesc );
    Rhi::DeviceDestroyShaderModule( aDevice, shader );
    if ( !aState.myPipeline ) {
        DestroyPipeline( aDevice, aState );
        return false;
    }

    aState.myFramesInFlight = frames;
    aState.myPipelineReady  = true;
    return true;
}

bool CreateFrameResources( Rhi_Device& aDevice, const FrameResourcesInitDesc& aDesc, PassState& aState ) {
    if ( !aState.myPipelineReady || aDesc.myEntityRecordBuffers == nullptr || aDesc.myIndirectBuffers == nullptr || aDesc.myVisibleCountBuffers == nullptr ) {
        return false;
    }

    const uint32_t frames = ClampFrameCount( aDesc.myFramesInFlight );
    for ( uint32_t frame = 0; frame < frames; ++frame ) {
        aState.myEntityRecordBuffers[ frame ] = aDesc.myEntityRecordBuffers[ frame ];
        aState.myIndirectBuffers[ frame ]     = aDesc.myIndirectBuffers[ frame ];
        aState.myVisibleCountBuffers[ frame ] = aDesc.myVisibleCountBuffers[ frame ];
        if ( !aState.myEntityRecordBuffers[ frame ] || !aState.myIndirectBuffers[ frame ] || !aState.myVisibleCountBuffers[ frame ] ) {
            DestroyFrameResources( aDevice, aState );
            return false;
        }
    }

    if ( !aState.mySetsAllocated ) {
        for ( uint32_t frame = 0; frame < frames; ++frame ) {
            aState.mySets[ frame ] = Rhi::DeviceAllocateDescriptorSet( aDevice, aState.myPool, aState.mySetLayout );
            if ( !aState.mySets[ frame ] ) {
                DestroyFrameResources( aDevice, aState );
                return false;
            }
        }
        aState.mySetsAllocated = true;
    }

    FillDescriptorSets( aDevice, aState, frames );
    aState.myFramesInFlight = frames;
    aState.myInitialized    = true;
    return true;
}

void DestroyFrameResources( Rhi_Device& aDevice, PassState& aState ) {
    for ( auto& set : aState.mySets ) {
        if ( set ) {
            Rhi::DeviceDestroyDescriptorSet( aDevice, set );
        }
    }
    for ( auto& buffer : aState.myEntityRecordBuffers ) {
        if ( buffer ) {
            Rhi::DeviceDestroyBuffer( aDevice, buffer );
        }
    }
    for ( auto& buffer : aState.myIndirectBuffers ) {
        if ( buffer ) {
            Rhi::DeviceDestroyBuffer( aDevice, buffer );
        }
    }
    for ( auto& buffer : aState.myVisibleCountBuffers ) {
        if ( buffer ) {
            Rhi::DeviceDestroyBuffer( aDevice, buffer );
        }
    }
    aState.myFramesInFlight = 0;
    aState.mySetsAllocated  = false;
    aState.myInitialized    = false;
}

void DestroyPipeline( Rhi_Device& aDevice, PassState& aState ) {
    DestroyFrameResources( aDevice, aState );
    if ( aState.myPipeline ) {
        Rhi::DeviceDestroyPipeline( aDevice, aState.myPipeline );
    }
    if ( aState.myLayout ) {
        Rhi::DeviceDestroyPipelineLayout( aDevice, aState.myLayout );
    }
    if ( aState.myPool ) {
        Rhi::DeviceDestroyDescriptorPool( aDevice, aState.myPool );
    }
    if ( aState.mySetLayout ) {
        Rhi::DeviceDestroyDescriptorSetLayout( aDevice, aState.mySetLayout );
    }
    aState.myPipelineReady = false;
}

void Destroy( Rhi_Device& aDevice, PassState& aState ) {
    DestroyPipeline( aDevice, aState );
}

GpuResources MakeGpuResources( const PassState& aState, uint32_t aFrameIndex ) {
    GpuResources out{};
    if ( !aState.myInitialized || !aState.myPipelineReady || aState.myFramesInFlight == 0 ) {
        return out;
    }
    const uint32_t frame     = aFrameIndex % aState.myFramesInFlight;
    out.myPipeline           = aState.myPipeline;
    out.myLayout             = aState.myLayout;
    out.mySet                = aState.mySets[ frame ];
    out.myEntityRecordBuffer = aState.myEntityRecordBuffers[ frame ];
    out.myIndirectBuffer     = aState.myIndirectBuffers[ frame ];
    out.myVisibleCountBuffer = aState.myVisibleCountBuffers[ frame ];
    return out;
}

void RecordDispatches( Rhi_CommandList& aCmd, const GpuResources& aGpu, const RecordInput& aInput ) {
    if ( aInput.myViews == nullptr || aInput.myActiveViewCount == 0 || !Rhi::CommandListIsRecordingReady( aCmd ) ) {
        return;
    }

    Rhi::BufferBarrier entityBarrier{};
    entityBarrier.myBuffer    = aGpu.myEntityRecordBuffer;
    entityBarrier.mySrcStage  = Rhi_PipelineStage::Host;
    entityBarrier.myDstStage  = Rhi_PipelineStage::ComputeShader;
    entityBarrier.mySrcAccess = Rhi_Access::HostWrite;
    entityBarrier.myDstAccess = Rhi_Access::ShaderRead;
    Rhi::CommandListPipelineBarrier( aCmd, &entityBarrier, 1 );

    Rhi::CommandListBindPipeline( aCmd, Rhi_PipelineBindPoint::Compute, aGpu.myPipeline );
    Rhi::CommandListBindDescriptorSet( aCmd, Rhi_PipelineBindPoint::Compute, aGpu.myLayout, 0, aGpu.mySet );

    if ( aInput.myDebugLabels ) {
        Rhi::CommandListBeginDebugLabel( aCmd, "Pass=GpuCull" );
    }

    for ( uint32_t viewIndex = 0; viewIndex < aInput.myActiveViewCount; ++viewIndex ) {
        if ( viewIndex > 0 ) {
            Rhi::BufferBarrier beforeReset{};
            beforeReset.myBuffer    = aGpu.myVisibleCountBuffer;
            beforeReset.mySrcStage  = Rhi_PipelineStage::ComputeShader;
            beforeReset.myDstStage  = Rhi_PipelineStage::Transfer;
            beforeReset.mySrcAccess = Rhi_Access::ShaderRead | Rhi_Access::ShaderWrite;
            beforeReset.myDstAccess = Rhi_Access::TransferWrite;
            Rhi::CommandListPipelineBarrier( aCmd, &beforeReset, 1 );
        }
        Rhi::CommandListFillBuffer( aCmd, aGpu.myVisibleCountBuffer, 0, sizeof( uint32_t ), 0 );

        Rhi::BufferBarrier counterBarrier{};
        counterBarrier.myBuffer    = aGpu.myVisibleCountBuffer;
        counterBarrier.mySrcStage  = Rhi_PipelineStage::Transfer;
        counterBarrier.myDstStage  = Rhi_PipelineStage::ComputeShader;
        counterBarrier.mySrcAccess = Rhi_Access::TransferWrite;
        counterBarrier.myDstAccess = Rhi_Access::ShaderRead | Rhi_Access::ShaderWrite;
        Rhi::CommandListPipelineBarrier( aCmd, &counterBarrier, 1 );

        const Gpu_CullPushConstants& params = aInput.myViews[ viewIndex ];
        Rhi::CommandListPushConstants( aCmd, aGpu.myLayout, Rhi_ShaderStage::Compute, 0, sizeof( Gpu_CullPushConstants ), &params );

        const uint32_t groupCount = ( params.slotCount + kCullWorkgroupSize - 1 ) / kCullWorkgroupSize;
        if ( groupCount > 0 ) {
            Rhi::CommandListDispatch( aCmd, groupCount, 1, 1 );
        }
    }

    if ( aInput.myDebugLabels ) {
        Rhi::CommandListEndDebugLabel( aCmd );
    }

    Rhi::BufferBarrier indirectBarrier{};
    indirectBarrier.myBuffer    = aGpu.myIndirectBuffer;
    indirectBarrier.mySrcStage  = Rhi_PipelineStage::ComputeShader;
    indirectBarrier.myDstStage  = Rhi_PipelineStage::DrawIndirect;
    indirectBarrier.mySrcAccess = Rhi_Access::ShaderWrite;
    indirectBarrier.myDstAccess = Rhi_Access::IndirectCommandRead;
    Rhi::CommandListPipelineBarrier( aCmd, &indirectBarrier, 1 );
}

}  // namespace Gfx_GpuCull
