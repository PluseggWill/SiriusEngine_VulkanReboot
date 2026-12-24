#pragma once

#include "../Gfx/Gfx_PassId.h"
#include "../Rhi/Rhi_Device.h"
#include "../RhiUtil/RhiUtil_GpuProfiler.h"

#include <cstdint>
#include <vulkan/vulkan.h>

struct Util_FrameStats;

// Module: Vk_GpuProfiler — thin RenderCore adapter over RhiUtil_GpuProfiler + Rhi_QueryPool.
// Command-buffer timestamp writes stay bridged via RhiVkBridge until Phase C Rhi_GraphicsCmdList.
class Vk_GpuProfiler {
public:
    Vk_GpuProfiler()  = default;
    ~Vk_GpuProfiler() = default;

    Vk_GpuProfiler( const Vk_GpuProfiler& )            = delete;
    Vk_GpuProfiler& operator=( const Vk_GpuProfiler& ) = delete;

    void Init( const Rhi_Device& aDevice, uint32_t aFrameCount );
    void Shutdown();

    void ResolveFrame( uint32_t aFrameIndex, Util_FrameStats& aStats );

    void BeginFrame( VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex );
    void BeginPass( VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex, Gfx_PassId aPass );
    void EndPass( VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex, Gfx_PassId aPass );
    void EndFrame( VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex );

    [[nodiscard]] bool IsEnabled() const {
        return myProfiler.IsEnabled();
    }

private:
    static constexpr uint32_t kPassCount = static_cast< uint32_t >( Gfx_PassId::Count );

    static const char* PassName( Gfx_PassId aPass );

    RhiUtil_GpuProfiler myProfiler;
};
