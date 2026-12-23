#pragma once

#include "../Gfx/Gfx_PassId.h"
#include "Vk_DeviceCapabilities.h"

#include <array>
#include <cstdint>
#include <vector>
#include <vulkan/vulkan.h>

struct Util_FrameStats;

// Non-blocking GPU timestamp profiler.
//
// Each in-flight frame owns a query pool. Results are read only after that
// frame slot's fence signals, so profiling never adds a CPU-side WAIT. Pass
// timestamps are intentionally recorded by the frame executor: the profiler
// observes scheduling without becoming another source of pass order.
class Vk_GpuProfiler {
public:
    Vk_GpuProfiler()  = default;
    ~Vk_GpuProfiler() = default;

    Vk_GpuProfiler( const Vk_GpuProfiler& )            = delete;
    Vk_GpuProfiler& operator=( const Vk_GpuProfiler& ) = delete;

    void Init( VkDevice aDevice, const Vk_DeviceCapabilities& aCapabilities, uint32_t aFrameCount );
    void Shutdown();

    // Call after waiting for the frame slot fence and before resetting its command buffer.
    void ResolveFrame( uint32_t aFrameIndex, Util_FrameStats& aStats );

    void BeginFrame( VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex );
    void BeginPass( VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex, Gfx_PassId aPass );
    void EndPass( VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex, Gfx_PassId aPass );
    void EndFrame( VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex );

    bool IsEnabled() const {
        return myEnabled;
    }

private:
    static constexpr uint32_t kPassCount  = static_cast< uint32_t >( Gfx_PassId::Count );
    static constexpr uint32_t kQueryCount = 2u + kPassCount * 2u;

    struct FrameQueries {
        VkQueryPool                    myPool = VK_NULL_HANDLE;
        std::array< bool, kPassCount > myPassWritten{};
        bool                           myPendingResults = false;
    };

    static const char* PassName( Gfx_PassId aPass );
    static uint32_t    PassBeginQuery( Gfx_PassId aPass );
    static uint32_t    PassEndQuery( Gfx_PassId aPass );
    double             ElapsedMilliseconds( uint64_t aBegin, uint64_t anEnd ) const;
    FrameQueries*      GetFrame( uint32_t aFrameIndex );

    VkDevice                    myDevice             = VK_NULL_HANDLE;
    float                       myTimestampPeriodNs  = 0.0f;
    uint32_t                    myTimestampValidBits = 0;
    bool                        myEnabled            = false;
    std::vector< FrameQueries > myFrames;
};
