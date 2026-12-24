#include "Vk_GpuProfiler.h"

#include "../Rhi/Vulkan/Vk_NativeBridge.h"
#include "../Util/Util_FrameStats.h"
#include "../Util/Util_Logger.h"

#include <array>
#include <string>

void Vk_GpuProfiler::Init( const Rhi_Device& aDevice, uint32_t aFrameCount ) {
    if ( !myProfiler.Init( aDevice, aFrameCount, kPassCount ) ) {
        UtilLogger::Warn( "GPU-PROF", "GPU timestamps unavailable; profiler disabled." );
        return;
    }
    UtilLogger::Info( "GPU-PROF", "Timestamp profiler ready: frames=" + std::to_string( aFrameCount ) + " passes=" + std::to_string( kPassCount ) );
}

void Vk_GpuProfiler::Shutdown() {
    myProfiler.Shutdown();
}

void Vk_GpuProfiler::ResolveFrame( uint32_t aFrameIndex, Util_FrameStats& aStats ) {
    std::array< RhiUtil_GpuPassSample, kPassCount > samples{};
    float                                           frameMs     = 0.0f;
    uint32_t                                        sampleCount = 0;
    if ( !myProfiler.ResolveFrame( aFrameIndex, frameMs, samples.data(), kPassCount, sampleCount ) ) {
        return;
    }

    std::array< Util_GpuPassTiming, kPassCount > passTimings{};
    for ( uint32_t i = 0; i < sampleCount; ++i ) {
        passTimings[ i ] = { PassName( static_cast< Gfx_PassId >( samples[ i ].myPassIndex ) ), samples[ i ].myMilliseconds };
    }
    aStats.SetGpuTimings( frameMs, passTimings.data(), sampleCount );
}

void Vk_GpuProfiler::BeginFrame( VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex ) {
    const Rhi_QueryPool* pool = myProfiler.GetFrameQueryPool( aFrameIndex );
    if ( pool == nullptr ) {
        return;
    }
    myProfiler.MarkFrameBegin( aFrameIndex );
    RhiVkBridge::CmdResetQueryPool( aCommandBuffer, *pool, 0, myProfiler.QueryCountPerFrame() );
    RhiVkBridge::CmdWriteTimestamp( aCommandBuffer, Rhi_PipelineStage::TopOfPipe, *pool, RhiUtil_GpuProfiler::FrameBeginQuery() );
}

void Vk_GpuProfiler::BeginPass( VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex, Gfx_PassId aPass ) {
    const Rhi_QueryPool* pool      = myProfiler.GetFrameQueryPool( aFrameIndex );
    const uint32_t       passIndex = static_cast< uint32_t >( aPass );
    if ( pool == nullptr || passIndex >= kPassCount ) {
        return;
    }
    myProfiler.MarkPassWritten( aFrameIndex, passIndex );
    RhiVkBridge::CmdWriteTimestamp( aCommandBuffer, Rhi_PipelineStage::TopOfPipe, *pool, RhiUtil_GpuProfiler::PassBeginQuery( passIndex ) );
}

void Vk_GpuProfiler::EndPass( VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex, Gfx_PassId aPass ) {
    const Rhi_QueryPool* pool      = myProfiler.GetFrameQueryPool( aFrameIndex );
    const uint32_t       passIndex = static_cast< uint32_t >( aPass );
    if ( pool == nullptr || passIndex >= kPassCount ) {
        return;
    }
    RhiVkBridge::CmdWriteTimestamp( aCommandBuffer, Rhi_PipelineStage::BottomOfPipe, *pool, RhiUtil_GpuProfiler::PassEndQuery( passIndex ) );
}

void Vk_GpuProfiler::EndFrame( VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex ) {
    const Rhi_QueryPool* pool = myProfiler.GetFrameQueryPool( aFrameIndex );
    if ( pool == nullptr ) {
        return;
    }
    RhiVkBridge::CmdWriteTimestamp( aCommandBuffer, Rhi_PipelineStage::BottomOfPipe, *pool, RhiUtil_GpuProfiler::FrameEndQuery() );
    myProfiler.MarkFrameEnd( aFrameIndex );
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
