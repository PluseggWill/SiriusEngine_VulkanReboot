#pragma once

#include "../Rhi/Rhi_Device.h"
#include "../Rhi/Rhi_Instance.h"
#include "Vk_Bindless.h"
#include "Vk_DataStruct.h"
#include "Vk_DeviceCapabilities.h"
#include "Vk_Enum.h"
#include "Vk_SubmissionTimeline.h"
#include "Vk_Types.h"

#include <vector>
#include <vk_mem_alloc.h>
#include <vulkan/vulkan.h>

// Device / queue / VMA slice — Phase A owns Rhi_Instance + Rhi_Device and mirrors native handles
// via RhiVkBridge for transitional RenderCore passes until Phase E.
struct Vk_DeviceContext {
    Rhi_Instance myRhiInstance;
    Rhi_Device   myRhiDevice;

    VkInstance       myInstance       = VK_NULL_HANDLE;
    VkPhysicalDevice myPhysicalDevice = VK_NULL_HANDLE;
    VkDevice         myDevice         = VK_NULL_HANDLE;
    VkQueue          myGraphicsQueue  = VK_NULL_HANDLE;
    VkQueue          myComputeQueue   = VK_NULL_HANDLE;
    VkQueue          myTransferQueue  = VK_NULL_HANDLE;
    VkSurfaceKHR     mySurface        = VK_NULL_HANDLE;

    Vk_QueueFamilyIndices myQueueFamilyIndices{};

    mutable VkPhysicalDeviceProperties myPhysicalDeviceProperties{};

    VkCommandPool myGraphicsCommandPool = VK_NULL_HANDLE;
    VkCommandPool myTransferCommandPool = VK_NULL_HANDLE;

    bool                              myDrawIndirectFirstInstance   = false;
    bool                              myMultiDrawIndirect           = false;
    bool                              myDrawIndirectCountSupported  = false;
    PFN_vkCmdDrawIndexedIndirectCount myCmdDrawIndexedIndirectCount = nullptr;

    VmaAllocator myAllocator = VK_NULL_HANDLE;

    Vk_DeletionQueue myDeletionQueue;

    // Graphics completion clock used by submit and deferred destruction.
    Vk_SubmissionTimeline mySubmissionTimeline;

    // Vulkan 1.4 core symbol mirrored for legacy Vk_RhiBackend until Phase C/E deletes it.
    PFN_vkCmdPipelineBarrier2 myCmdPipelineBarrier2 = nullptr;

    std::vector< const char* > myValidationLayers;
    std::vector< const char* > myDeviceExtensions;
    bool                       myEnableValidationLayers = false;

    Vk_BindlessCapabilities myBindlessCaps{};
    Vk_DeviceCapabilities   myCapabilities{};
    Vk_RenderMaterialPath   myMaterialPath = Vk_RenderMaterialPath::Batch;

    // 1x1 RGBA uploaded at device init; bindless texture-array slots [sceneTextureCount, kMax) only (not scene texture 0).
    Vk_TextureResource myBindlessDefaultTexture{};

    VkPipelineCache myPipelineCache = VK_NULL_HANDLE;
};
