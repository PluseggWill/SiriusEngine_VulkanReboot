#pragma once

#include "../Rhi/Rhi_SwapChain.h"
#include "Vk_Types.h"

#include <vector>
#include <vulkan/vulkan.h>

// Swapchain / render pass / MSAA targets — WSI lifecycle is owned by myRhiSwapChain.
struct Vk_SwapchainContext {
    Rhi_SwapChain myRhiSwapChain;

    VkSampleCountFlagBits myMSAASamples = VK_SAMPLE_COUNT_1_BIT;

    VkSwapchainKHR mySwapChain = VK_NULL_HANDLE;
    VkFormat       mySwapChainImageFormat{};
    VkExtent2D     mySwapChainExtent{};

    std::vector< VkImage >       mySwapChainImages;
    std::vector< VkImageView >   mySwapChainImageViews;
    std::vector< VkFramebuffer > mySwapChainFrameBuffers;

    VkRenderPass myRenderPass = VK_NULL_HANDLE;

    Vk_TextureResource myDepthTexture;
    Vk_TextureResource myColorTexture;

    // Extent-dependent attachments only (render pass, color, depth, framebuffers).
    Vk_DeletionQueue mySwapChainDeletionQueue;

    bool myFramebufferResized = false;
};
