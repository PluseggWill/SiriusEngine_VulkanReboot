// Module: Vk_GpuCull — compute frustum cull from entity-record SSBO to slot-indexed indirect buffer.
#include "Vk_GpuCull.h"

#include "../Util/Util_Loader.h"
#include "../Util/Util_Logger.h"
#include "Vk_DescriptorPolicy.h"
#include "Vk_FrameCmd.h"
#include "Vk_Renderer.h"
#include "Vk_RhiBackend.h"

#include <array>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <vulkan/vulkan.h>

static_assert( MAX_FRAMES_IN_FLIGHT <= static_cast< int >( Gfx_GpuCull::kMaxFramesInFlight ), "Gfx_GpuCull frame slots must cover MAX_FRAMES_IN_FLIGHT" );

namespace {

constexpr char kEntityCullShaderPath[] = "VulkanDesktop/Shader_Generated/EntityCull.spv";

std::vector< char > LoadSpirvBytes( const std::string& aPath ) {
    std::ifstream file( aPath, std::ios::ate | std::ios::binary );
    if ( !file.is_open() ) {
        throw std::runtime_error( "Vk_GpuCull: failed to open shader " + aPath );
    }
    const size_t        fileSize = static_cast< size_t >( file.tellg() );
    std::vector< char > buffer( fileSize );
    file.seekg( 0 );
    file.read( buffer.data(), static_cast< std::streamsize >( fileSize ) );
    return buffer;
}

}  // namespace

void Vk_GpuCull::Init( Vk_Renderer& aCore ) {
    if ( aCore.myPasses.myGpuCullState.myGfx.myPipelineReady ) {
        return;
    }
    if ( !aCore.myGfxRhiDevice ) {
        throw std::runtime_error( "Vk_GpuCull: myGfxRhiDevice required for Gfx Init" );
    }

    const std::string         spvPath = UtilLoader::ResolvePath( aCore.EngineConfig(), kEntityCullShaderPath );
    const std::vector< char > spirv   = LoadSpirvBytes( spvPath );

    Gfx_GpuCull::PipelineInitDesc pipeDesc{};
    pipeDesc.mySpirvCode      = spirv.data();
    pipeDesc.mySpirvBytes     = spirv.size();
    pipeDesc.myFramesInFlight = MAX_FRAMES_IN_FLIGHT;
    if ( !Gfx_GpuCull::CreatePipeline( aCore.myGfxRhiDevice, pipeDesc, aCore.myPasses.myGpuCullState.myGfx ) ) {
        throw std::runtime_error( "Vk_GpuCull: Gfx CreatePipeline failed" );
    }

    UtilLogger::Info( "PIPELINE", "GPU cull compute pipeline created (Gfx)." );
}

void Vk_GpuCull::CreateFrameBuffers( Vk_Renderer& aCore ) {
    const VkDeviceSize                             indirectBytes = static_cast< VkDeviceSize >( VkDescriptorPolicy::kMaxEntitySlots ) * sizeof( VkDrawIndexedIndirectCommand );
    std::array< Rhi_Buffer, MAX_FRAMES_IN_FLIGHT > entityBuffers{};
    std::array< Rhi_Buffer, MAX_FRAMES_IN_FLIGHT > indirectBuffers{};
    std::array< Rhi_Buffer, MAX_FRAMES_IN_FLIGHT > counterBuffers{};

    for ( int i = 0; i < MAX_FRAMES_IN_FLIGHT; i++ ) {
        Vk_FrameData& frame = aCore.myFrameCtx.myFrameDatas[ i ];

        aCore.Resources().CreateBuffer( indirectBytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT, VMA_MEMORY_USAGE_CPU_TO_GPU,
                                        frame.myGpuCullIndirectBuffer, true );
        aCore.Resources().CreateBuffer( sizeof( uint32_t ), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VMA_MEMORY_USAGE_CPU_TO_GPU,
                                        frame.myGpuCullVisibleCountBuffer, true );

        void* indirectMapped = nullptr;
        vmaMapMemory( aCore.myRhi.myDeviceCtx.myAllocator, frame.myGpuCullIndirectBuffer.myAllocation, &indirectMapped );
        frame.myGpuCullIndirectMapped = indirectMapped;

        entityBuffers[ i ]   = RhiVulkan::BufferAdopt( aCore.myGfxRhiDevice, frame.myEntityRecordBuffer.myBuffer );
        indirectBuffers[ i ] = RhiVulkan::BufferAdopt( aCore.myGfxRhiDevice, frame.myGpuCullIndirectBuffer.myBuffer );
        counterBuffers[ i ]  = RhiVulkan::BufferAdopt( aCore.myGfxRhiDevice, frame.myGpuCullVisibleCountBuffer.myBuffer );

        const VmaAllocator       allocator         = aCore.myRhi.myDeviceCtx.myAllocator;
        const Vk_AllocatedBuffer indirectBuffer    = frame.myGpuCullIndirectBuffer;
        const Vk_AllocatedBuffer counterBuffer     = frame.myGpuCullVisibleCountBuffer;
        void* const              indirectMappedPtr = frame.myGpuCullIndirectMapped;
        aCore.myRhi.myDeviceCtx.myDeletionQueue.pushFunction( [ allocator, indirectBuffer, counterBuffer, indirectMappedPtr ]() {
            if ( indirectMappedPtr != nullptr ) {
                vmaUnmapMemory( allocator, indirectBuffer.myAllocation );
            }
            vmaDestroyBuffer( allocator, indirectBuffer.myBuffer, indirectBuffer.myAllocation );
            vmaDestroyBuffer( allocator, counterBuffer.myBuffer, counterBuffer.myAllocation );
        } );
    }

    Gfx_GpuCull::FrameResourcesInitDesc frameDesc{};
    frameDesc.myEntityRecordBuffers = entityBuffers.data();
    frameDesc.myIndirectBuffers     = indirectBuffers.data();
    frameDesc.myVisibleCountBuffers = counterBuffers.data();
    frameDesc.myFramesInFlight      = MAX_FRAMES_IN_FLIGHT;
    if ( !Gfx_GpuCull::CreateFrameResources( aCore.myGfxRhiDevice, frameDesc, aCore.myPasses.myGpuCullState.myGfx ) ) {
        Gfx_GpuCull::Destroy( aCore.myGfxRhiDevice, aCore.myPasses.myGpuCullState.myGfx );
        throw std::runtime_error( "Vk_GpuCull: Gfx CreateFrameResources failed" );
    }

    UtilLogger::Info( "RESOURCE",
                      "GPU cull buffers: slots=" + std::to_string( VkDescriptorPolicy::kMaxEntitySlots ) + " bytes/indirect/frame=" + std::to_string( indirectBytes ) );
}

void Vk_GpuCull::Destroy( Vk_Renderer& aCore ) {
    if ( aCore.myRhi.myDeviceCtx.myDevice != VK_NULL_HANDLE ) {
        vkDeviceWaitIdle( aCore.myRhi.myDeviceCtx.myDevice );
    }
    if ( aCore.myGfxRhiDevice ) {
        Gfx_GpuCull::Destroy( aCore.myGfxRhiDevice, aCore.myPasses.myGpuCullState.myGfx );
    }
}

void Vk_GpuCull::RecordDispatches( Vk_Renderer& aCore, VkCommandBuffer aCommandBuffer, const Vk_FrameCpuPrepResult& aPrep, bool aGpuCullEnabled ) {
    if ( !aGpuCullEnabled || aPrep.myFrameData == nullptr || !aCore.myGfxRhiDevice || !aCore.myPasses.myGpuCullState.myGfx.myInitialized ) {
        return;
    }

    static bool sDispatchLoggedOnce = false;

    Vk_FrameCmd::Scope frameCmd = Vk_FrameCmd::Bind( aCore, aCommandBuffer );
    if ( !frameCmd ) {
        return;
    }

    Gfx_GpuCull::GpuResources gpu = Gfx_GpuCull::MakeGpuResources( aCore.myPasses.myGpuCullState.myGfx, aCore.myFrameCtx.myCurrentFrame );

    Gfx_GpuCull::RecordInput input{};
    input.myViews           = aPrep.myGpuCullViews.data();
    input.myActiveViewCount = aPrep.myActiveViewCount;
    input.mySceneSlotCount  = aPrep.mySceneSlotCount;
    input.myDebugLabels     = aCore.AreCommandDebugLabelsEnabled();

    Gfx_GpuCull::RecordDispatches( frameCmd.Get(), gpu, input );

    if ( !sDispatchLoggedOnce ) {
        UtilLogger::Info( "CULL", "GPU cull dispatch: views=" + std::to_string( aPrep.myActiveViewCount ) + " slots=" + std::to_string( aPrep.mySceneSlotCount ) );
        sDispatchLoggedOnce = true;
    }
}
