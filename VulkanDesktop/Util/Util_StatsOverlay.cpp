#include "Util_StatsOverlay.h"

#include "../Util/Util_FrameStats.h"

#include <algorithm>
#include <imgui.h>

void UtilStatsOverlay::BuildContents( const Util_FrameStats& aStats ) {
    ImGui::Text( "Hello, Sirius Engine" );
    ImGui::Separator();
    ImGui::Text( "FPS: %.1f", aStats.myFps );
    ImGui::Text( "Avg FPS: %.1f  (last %d frames)", aStats.myAvgFps, std::min( aStats.myHistorySampleCount, FRAME_HISTORY_COUNT ) );
    ImGui::Text( "1%% Low: %.1f", aStats.myFps1PercentLow );
    ImGui::Text( "Frame: %.2f ms", aStats.myFrameMs );
    ImGui::PlotLines( "Frame ms", aStats.myFrameHistory.data(), FRAME_HISTORY_COUNT, aStats.myFrameHistoryIndex, nullptr, 0.f, 33.f, ImVec2( -1.f, 80.f ) );

    if ( aStats.myVsyncFifo && ImGui::CollapsingHeader( "Vsync breakdown", ImGuiTreeNodeFlags_None ) ) {
        ImGui::Text( "Work ms: %.2f   Present wait ms: %.2f", aStats.myFrameWorkMs, aStats.myPresentWaitMs );
        ImGui::TextDisabled( "Work = loop start through submit; Present = vkQueuePresentKHR block." );
        ImGui::TextDisabled( "Frame ms ~ Work + Present (+ small gap before next loop)." );
        ImGui::PlotLines( "Work ms", aStats.myFrameWorkHistory.data(), FRAME_HISTORY_COUNT, aStats.myFrameHistoryIndex, nullptr, 0.f, 20.f, ImVec2( -1.f, 48.f ) );
        ImGui::PlotLines( "Present wait ms", aStats.myPresentWaitHistory.data(), FRAME_HISTORY_COUNT, aStats.myFrameHistoryIndex, nullptr, 0.f, 20.f, ImVec2( -1.f, 48.f ) );
    }

    if ( ImGui::CollapsingHeader( "Input latency", ImGuiTreeNodeFlags_None ) ) {
        ImGui::Text( "  sample -> present: %.2f ms", aStats.myInputToPresentMs );
        ImGui::Text( "  GPU fence wait:     %.2f ms", aStats.myGpuFenceWaitMs );
        ImGui::Text( "  display (vsync):    %.2f ms", aStats.myEstimatedDisplayLagMs );
        ImGui::Text( "  total (est.):       %.2f ms", aStats.myEstimatedTotalLagMs );
        ImGui::PlotLines( "Input lag est. ms", aStats.myInputLagHistory.data(), FRAME_HISTORY_COUNT, aStats.myFrameHistoryIndex, nullptr, 0.f, 50.f, ImVec2( -1.f, 48.f ) );
        ImGui::TextDisabled( "Total = sample->present + ~1 frame if vsync FIFO." );
        ImGui::TextDisabled( "Try --no-vsync to compare present mode." );
    }

    ImGui::PlotLines( "GPU fence wait ms", aStats.myGpuFenceWaitHistory.data(), FRAME_HISTORY_COUNT, aStats.myFrameHistoryIndex, nullptr, 0.f, 20.f, ImVec2( -1.f, 48.f ) );

    if ( ImGui::CollapsingHeader( "GPU timings", ImGuiTreeNodeFlags_DefaultOpen ) ) {
        if ( !aStats.myGpuTimingsValid ) {
            ImGui::TextDisabled( "Waiting for the first completed GPU frame..." );
        }
        else {
            ImGui::Text( "GPU frame: %.3f ms", aStats.myGpuFrameMs );
            ImGui::PlotLines( "GPU frame ms", aStats.myGpuFrameHistory.data(), FRAME_HISTORY_COUNT, aStats.myGpuHistoryIndex, nullptr, 0.f, 20.f, ImVec2( -1.f, 48.f ) );
            for ( uint32_t i = 0; i < aStats.myGpuPassTimingCount; ++i ) {
                const Util_GpuPassTiming& timing = aStats.myGpuPassTimings[ i ];
                ImGui::Text( "  %-22s %.3f ms", timing.myName != nullptr ? timing.myName : "Unknown", timing.myMilliseconds );
            }
            ImGui::TextDisabled( "Timestamp scopes may overlap; pass values need not sum to the frame value." );
        }
    }

    if ( ImGui::CollapsingHeader( "Draw stats", ImGuiTreeNodeFlags_None ) ) {
        const uint32_t visibleDraws = aStats.myVisibleOpaqueDraws + aStats.myVisibleTransparentDraws;
        const uint32_t batchRuns    = aStats.myOpaqueBatchRuns + aStats.myTransparentBatchRuns;
        ImGui::Text( "Entities: %u  visible draws: %u", aStats.myActiveEntities, visibleDraws );
        ImGui::Text( "Batch runs: %u (opaque %u + transparent %u)", batchRuns, aStats.myOpaqueBatchRuns, aStats.myTransparentBatchRuns );
        ImGui::Text( "Draw calls: %u", aStats.myDrawCalls );
        ImGui::Text( "Pipeline binds: %u", aStats.myPipelineBinds );
        ImGui::Text( "Material set binds: %u", aStats.myMaterialSetBinds );
        if ( batchRuns > 0 && aStats.myMaterialSetBinds <= batchRuns ) {
            ImGui::TextDisabled( "Set 1 binds <= batch runs (batched path)" );
        }
    }

    if ( ImGui::CollapsingHeader( "Shadow stats", ImGuiTreeNodeFlags_None ) ) {
        ImGui::Text( "Shadow pass: %s", aStats.myShadowPassActive ? "active" : "inactive" );
        ImGui::Text( "Record mode: requested=%s effective=%s", Gpu_ShadowRecordModeLabel( aStats.myShadowRequestedRecordMode ),
                     Gpu_ShadowRecordModeLabel( aStats.myShadowEffectiveRecordMode ) );
        if ( aStats.myShadowFallbackReason != Gpu_ShadowRecordFallbackReason::None ) {
            ImGui::TextColored( ImVec4( 1.0f, 0.72f, 0.25f, 1.0f ), "Fallback: %s", Gpu_ShadowRecordFallbackReasonLabel( aStats.myShadowFallbackReason ) );
        }
        ImGui::Text( "Map: %u  cascades: %u", aStats.myShadowMapSize, aStats.myShadowCascadeCount );
        ImGui::Text( "Candidates: %u  culled: %u", aStats.myShadowCandidateDraws, aStats.myShadowCulledDraws );
        ImGui::Text( "Casters: %u draws  %llu indices", aStats.myShadowCasterDraws, static_cast< unsigned long long >( aStats.myShadowIndexCount ) );
        ImGui::Text( "Objects: %u  indirect cmds: %u  mesh groups: %u", aStats.myShadowObjectCount, aStats.myShadowIndirectCommands, aStats.myShadowMeshGroups );
        ImGui::Text( "Cascade cmds: [%u, %u, %u, %u]", aStats.myShadowCommandsPerCascade[ 0 ], aStats.myShadowCommandsPerCascade[ 1 ], aStats.myShadowCommandsPerCascade[ 2 ],
                     aStats.myShadowCommandsPerCascade[ 3 ] );
        ImGui::Text( "Ortho: %.2f x %.2f  texel: %.4f wu", aStats.myShadowOrthoWidth, aStats.myShadowOrthoHeight, aStats.myShadowWorldTexelSize );
        ImGui::Separator();
        ImGui::Text( "Contact soft: %s", aStats.myContactSoftActive ? "active" : "inactive" );
        ImGui::Text( "Dispatches: %u  pixels/dispatch: %u", aStats.myContactSoftDispatches, aStats.myContactSoftPixelCount );
        ImGui::TextDisabled( "SHD-A1 CPU counters only; GPU timestamps are a later track." );
    }
}
