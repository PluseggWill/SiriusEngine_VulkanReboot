#pragma once

#include <array>
#include <cstdint>

constexpr int FRAME_HISTORY_COUNT      = 120;
constexpr int GPU_PASS_TIMING_CAPACITY = 16;

struct Util_GpuPassTiming {
    const char* myName         = nullptr;
    float       myMilliseconds = 0.f;
};

// Rolling frame metrics for ImGui Performance overlay and optional --perf-log.
// CONTRACT: DrawFrameGpu calls SetPendingFrameBreakdown; next PushFrameTime (BeginPlatformFrame) commits
// Frame / Work / Present / Fence samples to the same ring slot.
struct Util_FrameStats {
    float    myFps              = 0.f;
    float    myAvgFps           = 0.f;
    float    myFps1PercentLow   = 0.f;
    float    myFrameMs          = 0.f;
    float    myFrameWorkMs      = 0.f;  // loop start -> present call (excludes present block).
    float    myPresentWaitMs    = 0.f;  // vkQueuePresentKHR wall time (last committed frame).
    bool     myVsyncFifo        = false;
    uint32_t myDrawCalls        = 0;
    uint32_t myShadowDrawCalls  = 0;
    float    myShadowRecordMs   = 0.f;  // CPU command recording, not GPU execution.
    uint32_t myPipelineBinds    = 0;
    uint32_t myMaterialSetBinds = 0;

    // Timestamp-query results. They arrive when an in-flight frame slot's fence
    // signals, so these are the most recently completed GPU frame, not a CPU estimate.
    float                                                      myGpuFrameMs         = 0.f;
    bool                                                       myGpuTimingsValid    = false;
    uint32_t                                                   myGpuPassTimingCount = 0;
    std::array< Util_GpuPassTiming, GPU_PASS_TIMING_CAPACITY > myGpuPassTimings{};

    // Post-cull draw stream (set each frame before record; not cleared by ResetPerFrameCounters).
    uint32_t myActiveEntities          = 0;
    uint32_t myVisibleOpaqueDraws      = 0;
    uint32_t myVisibleTransparentDraws = 0;
    uint32_t myOpaqueBatchRuns         = 0;
    uint32_t myTransparentBatchRuns    = 0;

    // Input latency (last completed frame; see RecordInputLatency).
    float myInputToPresentMs      = 0.f;  // Sample() end → vkQueuePresentKHR return (CPU+GPU queue).
    float myGpuFenceWaitMs        = 0.f;  // vkWaitForFences at frame start (GPU back-pressure).
    float myEstimatedDisplayLagMs = 0.f;  // Heuristic: ~1 frame when vsync FIFO is on.
    float myEstimatedTotalLagMs   = 0.f;  // inputToPresent + display lag estimate.
    float mySmoothedTotalLagMs    = 0.f;  // EMA for overlay plot.

    std::array< float, FRAME_HISTORY_COUNT > myFrameHistory{};
    std::array< float, FRAME_HISTORY_COUNT > myFrameWorkHistory{};
    std::array< float, FRAME_HISTORY_COUNT > myPresentWaitHistory{};
    std::array< float, FRAME_HISTORY_COUNT > myGpuFenceWaitHistory{};
    std::array< float, FRAME_HISTORY_COUNT > myInputLagHistory{};
    std::array< float, FRAME_HISTORY_COUNT > myGpuFrameHistory{};
    int                                      myFrameHistoryIndex  = 0;
    int                                      myHistorySampleCount = 0;
    int                                      myGpuHistoryIndex    = 0;
    int                                      myGpuHistoryCount    = 0;

    void ResetPerFrameCounters();
    void PushFrameTime( float aFrameMs );
    // Called at end of DrawFrameGpu; values land in ring on the following PushFrameTime.
    void SetPendingFrameBreakdown( float aWorkMs, float aPresentWaitMs, float aGpuFenceWaitMs, bool aVsyncFifo );
    void SetDrawStreamMetrics( uint32_t aActiveEntities, uint32_t aVisibleOpaqueDraws, uint32_t aVisibleTransparentDraws, uint32_t aOpaqueBatchRuns,
                               uint32_t aTransparentBatchRuns );
    void SetGpuTimings( float aFrameMs, const Util_GpuPassTiming* somePassTimings, uint32_t aPassTimingCount );
    void RecordInputLatency( float aInputToPresentMs, float aGpuFenceWaitMs, bool aVsyncFifo, float aFrameMs );

private:
    void UpdateAggregates();

    float myPendingFrameWorkMs    = 0.f;
    float myPendingPresentWaitMs  = 0.f;
    float myPendingGpuFenceWaitMs = 0.f;
};
