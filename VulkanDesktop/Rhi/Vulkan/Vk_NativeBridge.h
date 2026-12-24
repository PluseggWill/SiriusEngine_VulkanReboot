#pragma once

#include "../Rhi_Device.h"
#include "../Rhi_Instance.h"
#include "../Rhi_Query.h"
#include "../Rhi_Queue.h"
#include "../Rhi_SwapChain.h"

#include <vk_mem_alloc.h>
#include <vulkan/vulkan.h>

#include <array>
#include <cstdint>
#include <vector>

// Module: Rhi/Vulkan/Vk_NativeBridge — explicit Vulkan 1.4 escape hatch and internal Fast-PImpl layouts.
// Allowed consumers: Rhi/Vulkan/*.cpp, ImGui/RenderDoc adapters, and transitional RenderCore bridges.

namespace RhiVkInternal {

struct InstanceImpl {
    VkInstance myInstance            = VK_NULL_HANDLE;
    uint32_t   myLoaderApiVersion    = VK_API_VERSION_1_4;
    uint32_t   myRequestedApiVersion = VK_API_VERSION_1_4;
    bool       myValidationEnabled   = false;
    bool       myDebugUtilsEnabled   = false;
    bool       myOwnsDebugMessenger  = false;
};

struct TimelineFenceImpl {
    VkDevice                         myDevice             = VK_NULL_HANDLE;
    VkSemaphore                      mySemaphore          = VK_NULL_HANDLE;
    PFN_vkSetDebugUtilsObjectNameEXT mySetDebugName       = nullptr;
    uint64_t                         myNextSignalValue    = 1;
    uint64_t                         myLastSubmittedValue = 0;
};

struct QueueImpl {
    VkDevice                         myDevice       = VK_NULL_HANDLE;
    VkQueue                          myQueue        = VK_NULL_HANDLE;
    PFN_vkSetDebugUtilsObjectNameEXT mySetDebugName = nullptr;
    uint32_t                         myFamilyIndex  = 0;
    Rhi_QueueType                    myType         = Rhi_QueueType::Graphics;
    bool                             myIsDedicated  = false;
};

struct QueryPoolImpl {
    VkDevice                         myDevice       = VK_NULL_HANDLE;
    VkQueryPool                      myPool         = VK_NULL_HANDLE;
    PFN_vkSetDebugUtilsObjectNameEXT mySetDebugName = nullptr;
    uint32_t                         myQueryCount   = 0;
    Rhi_QueryType                    myType         = Rhi_QueryType::Timestamp;
};

struct SwapChainImpl {
    VkDevice                         myDevice              = VK_NULL_HANDLE;
    VkPhysicalDevice                 myPhysicalDevice      = VK_NULL_HANDLE;
    VkSurfaceKHR                     mySurface             = VK_NULL_HANDLE;
    VkSwapchainKHR                   mySwapchain           = VK_NULL_HANDLE;
    VkQueue                          myPresentQueue        = VK_NULL_HANDLE;
    PFN_vkSetDebugUtilsObjectNameEXT mySetDebugName        = nullptr;
    uint32_t                         myGraphicsFamily      = 0;
    uint32_t                         myPresentFamily       = 0;
    VkFormat                         myFormat              = VK_FORMAT_UNDEFINED;
    VkColorSpaceKHR                  myColorSpace          = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    VkExtent2D                       myExtent              = { 0, 0 };
    Rhi_PresentMode                  myPresentMode         = Rhi_PresentMode::Fifo;
    uint32_t                         myPreferredImageCount = 3;
    uint32_t                         myMinImageCountFloor  = 2;
    uint32_t                         myFramesInFlight      = 2;
    bool                             myAllowTransferSrc    = false;

    std::vector< VkImage >     myImages;
    std::vector< VkImageView > myImageViews;
    std::vector< VkSemaphore > myAcquireSemaphores;
    std::vector< VkSemaphore > myRenderFinishedSemaphores;
};

struct DeviceImpl {
    VkInstance       myInstance       = VK_NULL_HANDLE;
    VkPhysicalDevice myPhysicalDevice = VK_NULL_HANDLE;
    VkDevice         myDevice         = VK_NULL_HANDLE;
    VmaAllocator     myAllocator      = VK_NULL_HANDLE;
    VkQueue          myPresentQueue   = VK_NULL_HANDLE;
    uint32_t         myPresentFamily  = 0;

    std::array< Rhi_Queue, static_cast< size_t >( Rhi_QueueType::Count ) > myQueues;

    PFN_vkSetDebugUtilsObjectNameEXT mySetDebugName       = nullptr;
    PFN_vkCmdBeginDebugUtilsLabelEXT myCmdBeginDebugLabel = nullptr;
    PFN_vkCmdEndDebugUtilsLabelEXT   myCmdEndDebugLabel   = nullptr;

    Rhi_DeviceCapabilities myCapabilities{};
};

inline uint64_t ScorePhysicalDevice( VkPhysicalDevice aPhysicalDevice ) noexcept {
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties( aPhysicalDevice, &props );

    VkPhysicalDeviceMemoryProperties memProps{};
    vkGetPhysicalDeviceMemoryProperties( aPhysicalDevice, &memProps );
    uint64_t vramBytes = 0;
    for ( uint32_t i = 0; i < memProps.memoryHeapCount; ++i ) {
        if ( ( memProps.memoryHeaps[ i ].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT ) != 0 ) {
            vramBytes += memProps.memoryHeaps[ i ].size;
        }
    }

    uint64_t score = 1;
    switch ( props.deviceType ) {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
        score += 10000;
        break;
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
        score += 5000;
        break;
    case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
        score += 2000;
        break;
    case VK_PHYSICAL_DEVICE_TYPE_CPU:
        score += 500;
        break;
    default:
        score += 100;
        break;
    }
    const uint64_t vramBonus = vramBytes / ( 256ull * 1024ull * 1024ull );
    return score + ( vramBonus < 1000ull ? vramBonus : 1000ull );
}

inline void SetObjectDebugName( VkDevice aDevice, PFN_vkSetDebugUtilsObjectNameEXT aFn, VkObjectType aType, uint64_t aHandle, const char* aName ) noexcept {
    if ( aFn == nullptr || aHandle == 0 || aName == nullptr || aName[ 0 ] == '\0' ) {
        return;
    }
    VkDebugUtilsObjectNameInfoEXT nameInfo{ VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT };
    nameInfo.objectType   = aType;
    nameInfo.objectHandle = aHandle;
    nameInfo.pObjectName  = aName;
    ( void )aFn( aDevice, &nameInfo );
}

[[nodiscard]] Rhi_TimelineFence CreateTimelineFenceFromVk( VkDevice aDevice, uint64_t aInitialValue, PFN_vkSetDebugUtilsObjectNameEXT aSetDebugName, const char* aDebugName );
[[nodiscard]] Rhi_QueryPool     CreateQueryPoolFromVk( VkDevice aDevice, const Rhi_QueryPoolDesc& aDesc, PFN_vkSetDebugUtilsObjectNameEXT aSetDebugName );
[[nodiscard]] Rhi_SwapChain     CreateSwapChainFromVk( const DeviceImpl& aDevice, const Rhi_SwapChainDesc& aDesc );
void                            InitQueueImpl( Rhi_Queue& aOutQueue, const QueueImpl& aData );

}  // namespace RhiVkInternal

namespace RhiVkBridge {

[[nodiscard]] VkInstance       GetVkInstance( const Rhi_Instance& aInstance ) noexcept;
[[nodiscard]] VkPhysicalDevice GetVkPhysicalDevice( const Rhi_Device& aDevice ) noexcept;
[[nodiscard]] VkDevice         GetVkDevice( const Rhi_Device& aDevice ) noexcept;
[[nodiscard]] VmaAllocator     GetVmaAllocator( const Rhi_Device& aDevice ) noexcept;
[[nodiscard]] VkQueue          GetVkQueue( const Rhi_Queue& aQueue ) noexcept;

[[nodiscard]] PFN_vkCmdBeginDebugUtilsLabelEXT GetCmdBeginDebugLabel( const Rhi_Device& aDevice ) noexcept;
[[nodiscard]] PFN_vkCmdEndDebugUtilsLabelEXT   GetCmdEndDebugLabel( const Rhi_Device& aDevice ) noexcept;

[[nodiscard]] Rhi_TimelineFence CreateTimelineFence( VkDevice aDevice, uint64_t aInitialValue = 0, const char* aDebugName = nullptr );
[[nodiscard]] VkSemaphore       GetVkSemaphore( const Rhi_TimelineFence& aFence ) noexcept;

void CmdResetQueryPool( VkCommandBuffer aCommandBuffer, const Rhi_QueryPool& aPool, uint32_t aFirstQuery, uint32_t aQueryCount ) noexcept;
void CmdWriteTimestamp( VkCommandBuffer aCommandBuffer, Rhi_PipelineStage aStage, const Rhi_QueryPool& aPool, uint32_t aQueryIndex ) noexcept;

[[nodiscard]] VkSwapchainKHR                    GetVkSwapchain( const Rhi_SwapChain& aSwapChain ) noexcept;
[[nodiscard]] const std::vector< VkImage >&     GetSwapchainImages( const Rhi_SwapChain& aSwapChain ) noexcept;
[[nodiscard]] const std::vector< VkImageView >& GetSwapchainImageViews( const Rhi_SwapChain& aSwapChain ) noexcept;
[[nodiscard]] VkFormat                          GetSwapchainVkFormat( const Rhi_SwapChain& aSwapChain ) noexcept;
[[nodiscard]] VkExtent2D                        GetSwapchainVkExtent( const Rhi_SwapChain& aSwapChain ) noexcept;
[[nodiscard]] VkSemaphore                       GetAcquireSemaphore( const Rhi_SwapChain& aSwapChain, uint32_t aFrameSlot ) noexcept;
[[nodiscard]] VkSemaphore                       GetRenderFinishedSemaphore( const Rhi_SwapChain& aSwapChain, uint32_t aImageIndex ) noexcept;

}  // namespace RhiVkBridge
