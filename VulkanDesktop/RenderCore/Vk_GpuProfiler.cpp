#include "Vk_GpuProfiler.h"

#include "../Util/Util_FrameStats.h"
#include "../Util/Util_Logger.h"

#include <algorithm>
#include <limits>

namespace {

struct QueryResult {
    uint64_t myTimestamp    = 0;
    uint64_t myAvailability = 0;
};

}  // namespace

void Vk_GpuProfiler::Init( VkDevice aDevice, const Vk_DeviceCapabilities& aCapabilities, uint32_t aFrameCount ) {
    Shutdown();
    if ( aDevice == VK_NULL_HANDLE || !aCapabilities.myTimestampQueries || aFrameCount == 0 ) {
        UtilLogger::Warn( "GPU-PROF", "GPU timestamps unavailable; profiler disabled." );
        return;
    }

    myDevice             = aDevice;
    myTimestampPeriodNs  = aCapabilities.myTimestampPeriodNanoseconds;
    myTimestampValidBits = aCapabilities.myGraphicsTimestampValidBits;
    myFrames.resize( aFrameCount );

    VkQueryPoolCreateInfo createInfo{};
    createInfo.sType      = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    createInfo.queryType  = VK_QUERY_TYPE_TIMESTAMP;
    createInfo.queryCount = kQueryCount;

    for ( FrameQueries& frame : myFrames ) {
        if ( vkCreateQueryPool( myDevice, &createInfo, nullptr, &frame.myPool ) != VK_SUCCESS ) {
            UtilLogger::Warn( "GPU-PROF", "Failed to create timestamp query pools; profiler disabled." );
            Shutdown();
            return;
        }
    }

    myEnabled = true;
    UtilLogger::Info( "GPU-PROF", "Timestamp profiler ready: frames=" + std::to_string( aFrameCount ) + " passes=" + std::to_string( kPassCount ) );
}

void Vk_GpuProfiler::Shutdown() {
    if ( myDevice != VK_NULL_HANDLE ) {
        for ( FrameQueries& frame : myFrames ) {
            if ( frame.myPool != VK_NULL_HANDLE ) {
                vkDestroyQueryPool( myDevice, frame.myPool, nullptr );
            }
        }
    }
    myFrames.clear();
    myDevice             = VK_NULL_HANDLE;
    myTimestampPeriodNs  = 0.0f;
    myTimestampValidBits = 0;
    myEnabled            = false;
}

void Vk_GpuProfiler::ResolveFrame( uint32_t aFrameIndex, Util_FrameStats& aStats ) {
    FrameQueries* frame = GetFrame( aFrameIndex );
    if ( frame == nullptr || !frame->myPendingResults ) {
        return;
    }

    std::array< QueryResult, kQueryCount > results{};
    const VkResult                         result = vkGetQueryPoolResults( myDevice, frame->myPool, 0, kQueryCount, sizeof( results ), results.data(), sizeof( QueryResult ),
                                                                           VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT );
    if ( result != VK_SUCCESS && result != VK_NOT_READY ) {
        UtilLogger::Warn( "GPU-PROF", "vkGetQueryPoolResults failed; dropping one frame of GPU timings." );
        frame->myPendingResults = false;
        return;
    }

    const bool                                   frameAvailable = results[ 0 ].myAvailability != 0 && results[ 1 ].myAvailability != 0;
    std::array< Util_GpuPassTiming, kPassCount > passTimings{};
    uint32_t                                     timingCount = 0;
    for ( uint32_t i = 0; i < kPassCount; ++i ) {
        if ( !frame->myPassWritten[ i ] ) {
            continue;
        }
        const uint32_t beginIndex = PassBeginQuery( static_cast< Gfx_PassId >( i ) );
        const uint32_t endIndex   = PassEndQuery( static_cast< Gfx_PassId >( i ) );
        if ( results[ beginIndex ].myAvailability == 0 || results[ endIndex ].myAvailability == 0 ) {
            continue;
        }
        passTimings[ timingCount ].myName         = PassName( static_cast< Gfx_PassId >( i ) );
        passTimings[ timingCount ].myMilliseconds = static_cast< float >( ElapsedMilliseconds( results[ beginIndex ].myTimestamp, results[ endIndex ].myTimestamp ) );
        ++timingCount;
    }

    if ( frameAvailable ) {
        aStats.SetGpuTimings( static_cast< float >( ElapsedMilliseconds( results[ 0 ].myTimestamp, results[ 1 ].myTimestamp ) ), passTimings.data(), timingCount );
    }
    frame->myPendingResults = false;
}

void Vk_GpuProfiler::BeginFrame( VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex ) {
    FrameQueries* frame = GetFrame( aFrameIndex );
    if ( frame == nullptr || aCommandBuffer == VK_NULL_HANDLE ) {
        return;
    }
    frame->myPassWritten.fill( false );
    frame->myPendingResults = false;
    vkCmdResetQueryPool( aCommandBuffer, frame->myPool, 0, kQueryCount );
    vkCmdWriteTimestamp( aCommandBuffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, frame->myPool, 0 );
}

void Vk_GpuProfiler::BeginPass( VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex, Gfx_PassId aPass ) {
    FrameQueries*  frame     = GetFrame( aFrameIndex );
    const uint32_t passIndex = static_cast< uint32_t >( aPass );
    if ( frame == nullptr || aCommandBuffer == VK_NULL_HANDLE || passIndex >= kPassCount ) {
        return;
    }
    frame->myPassWritten[ passIndex ] = true;
    vkCmdWriteTimestamp( aCommandBuffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, frame->myPool, PassBeginQuery( aPass ) );
}

void Vk_GpuProfiler::EndPass( VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex, Gfx_PassId aPass ) {
    FrameQueries* frame = GetFrame( aFrameIndex );
    if ( frame == nullptr || aCommandBuffer == VK_NULL_HANDLE || static_cast< uint32_t >( aPass ) >= kPassCount ) {
        return;
    }
    vkCmdWriteTimestamp( aCommandBuffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, frame->myPool, PassEndQuery( aPass ) );
}

void Vk_GpuProfiler::EndFrame( VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex ) {
    FrameQueries* frame = GetFrame( aFrameIndex );
    if ( frame == nullptr || aCommandBuffer == VK_NULL_HANDLE ) {
        return;
    }
    vkCmdWriteTimestamp( aCommandBuffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, frame->myPool, 1 );
    frame->myPendingResults = true;
}

const char* Vk_GpuProfiler::PassName( Gfx_PassId aPass ) {
    switch ( aPass ) {
    case Gfx_PassId::Shadow:
        return "Shadow";
    case Gfx_PassId::GBuffer:
        return "GBuffer";
    case Gfx_PassId::ClusterBuild:
        return "ClusterBuild";
    case Gfx_PassId::DepthPyramid:
        return "DepthPyramid";
    case Gfx_PassId::SSR:
        return "SSR";
    case Gfx_PassId::SSAO:
        return "AO";
    case Gfx_PassId::DdgiProbeUpdate:
        return "DDGI";
    case Gfx_PassId::ShadowAoSoft:
        return "ShadowAoSoft";
    case Gfx_PassId::DeferredTransparent:
        return "Lighting+Transparent";
    case Gfx_PassId::Post:
        return "Post";
    case Gfx_PassId::Count:
        break;
    }
    return "Unknown";
}

uint32_t Vk_GpuProfiler::PassBeginQuery( Gfx_PassId aPass ) {
    return 2u + static_cast< uint32_t >( aPass ) * 2u;
}

uint32_t Vk_GpuProfiler::PassEndQuery( Gfx_PassId aPass ) {
    return PassBeginQuery( aPass ) + 1u;
}

double Vk_GpuProfiler::ElapsedMilliseconds( uint64_t aBegin, uint64_t anEnd ) const {
    uint64_t elapsedTicks = 0;
    if ( myTimestampValidBits == 0 || myTimestampValidBits >= 64 ) {
        elapsedTicks = anEnd - aBegin;
    }
    else {
        const uint64_t mask  = ( uint64_t{ 1 } << myTimestampValidBits ) - 1u;
        const uint64_t begin = aBegin & mask;
        const uint64_t end   = anEnd & mask;
        elapsedTicks         = end >= begin ? end - begin : ( mask - begin ) + 1u + end;
    }
    return static_cast< double >( elapsedTicks ) * static_cast< double >( myTimestampPeriodNs ) / 1'000'000.0;
}

Vk_GpuProfiler::FrameQueries* Vk_GpuProfiler::GetFrame( uint32_t aFrameIndex ) {
    if ( !myEnabled || aFrameIndex >= myFrames.size() ) {
        return nullptr;
    }
    return &myFrames[ aFrameIndex ];
}
