#pragma once

#include "../Rhi/Rhi_Device.h"
#include "../Rhi/Rhi_Query.h"

#include <cstdint>
#include <vector>

// Module: RhiUtil_GpuProfiler — non-blocking per-frame GPU timestamp profiler (zero vulkan.h).

struct RhiUtil_GpuPassSample {
    uint32_t myPassIndex    = 0;
    float    myMilliseconds = 0.0f;
};

class RhiUtil_GpuProfiler {
public:
    bool Init( const Rhi_Device& aDevice, uint32_t aFrameCount, uint32_t aPassCount );
    void Shutdown();

    [[nodiscard]] bool IsEnabled() const noexcept {
        return myEnabled;
    }

    [[nodiscard]] uint32_t QueryCountPerFrame() const noexcept {
        return 2u + myPassCount * 2u;
    }

    [[nodiscard]] static constexpr uint32_t FrameBeginQuery() noexcept {
        return 0;
    }
    [[nodiscard]] static constexpr uint32_t FrameEndQuery() noexcept {
        return 1;
    }
    [[nodiscard]] static constexpr uint32_t PassBeginQuery( uint32_t aPassIndex ) noexcept {
        return 2u + aPassIndex * 2u;
    }
    [[nodiscard]] static constexpr uint32_t PassEndQuery( uint32_t aPassIndex ) noexcept {
        return 3u + aPassIndex * 2u;
    }

    [[nodiscard]] const Rhi_QueryPool* GetFrameQueryPool( uint32_t aFrameIndex ) const noexcept;

    void MarkFrameBegin( uint32_t aFrameIndex );
    void MarkPassWritten( uint32_t aFrameIndex, uint32_t aPassIndex );
    void MarkFrameEnd( uint32_t aFrameIndex );

    // Reads completed timestamps without stalling. Returns true when frame begin/end are available.
    [[nodiscard]] bool ResolveFrame( uint32_t aFrameIndex, float& aOutFrameMs, RhiUtil_GpuPassSample* aOutPasses, uint32_t aMaxPasses, uint32_t& aOutPassCount );

private:
    struct FrameSlot {
        Rhi_QueryPool          myPool;
        std::vector< uint8_t > myPassWritten;
        bool                   myPendingResults = false;
    };

    float                                   myTimestampPeriodNs  = 0.0f;
    uint32_t                                myTimestampValidBits = 0;
    uint32_t                                myPassCount          = 0;
    bool                                    myEnabled            = false;
    std::vector< FrameSlot >                myFrames;
    std::vector< Rhi_QueryTimestampResult > myScratchResults;
};
