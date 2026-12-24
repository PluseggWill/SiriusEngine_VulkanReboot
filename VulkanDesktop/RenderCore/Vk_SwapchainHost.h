#pragma once

#include "Vk_FrameResult.h"

#include <cstdint>
#include <vulkan/vulkan.h>

class Vk_Renderer;
struct Vk_FrameData;

// Module: Vk_SwapchainHost — WSI swapchain & extent-dependent attachment orchestration.
// Delegates WSI swapchain, image views, and binary semaphores to Rhi_SwapChain.
class Vk_SwapchainHost {
public:
    static void Init( Vk_Renderer& aCore );
    static void Recreate( Vk_Renderer& aCore );
    static void RecreateWsiOnly( Vk_Renderer& aCore );
    static void RebuildExtentDependentResources( Vk_Renderer& aCore, bool aIncludeRenderPass );
    static void RebuildScenePipelinesIfNeeded( Vk_Renderer& aCore );
    static bool HandleSurfaceLost( Vk_Renderer& aCore );

    static Vk_FrameResult AcquireNextImage( Vk_Renderer& aCore, uint32_t& anOutImageIndex );
    static Vk_FrameResult SubmitAndPresent( Vk_Renderer& aCore, Vk_FrameData& aFrameData, uint32_t anImageIndex, float* aOutPresentWaitMs = nullptr );

    static void CreateSwapChain( Vk_Renderer& aCore );
    static void CreateRenderPass( Vk_Renderer& aCore );
    static void CreateFrameBuffers( Vk_Renderer& aCore );
    static void CreateDepthResources( Vk_Renderer& aCore );
    static void CreateColorResources( Vk_Renderer& aCore );
};
