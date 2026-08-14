#pragma once

#include "../Gfx/Culling/Gfx_GpuCull.h"
#include "Vk_FrameCpuPrepResult.h"

struct VkCommandBuffer_T;
using VkCommandBuffer = VkCommandBuffer_T*;
class Vk_Renderer;

struct Vk_GpuCullState {
    Gfx_GpuCull::PassState myGfx{};
};

// P3 compute frustum cull: entity-record SSBO → per-slot indirect buffer (instanceCount = 0 when culled).
namespace Vk_GpuCull {

void Init( Vk_Renderer& aCore );

void CreateFrameBuffers( Vk_Renderer& aCore );

void Destroy( Vk_Renderer& aCore );

void RecordDispatches( Vk_Renderer& aCore, VkCommandBuffer aCommandBuffer, const Vk_FrameCpuPrepResult& aPrep, bool aGpuCullEnabled );

}  // namespace Vk_GpuCull
