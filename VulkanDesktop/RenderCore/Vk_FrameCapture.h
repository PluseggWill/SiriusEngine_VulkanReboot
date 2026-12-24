#pragma once

#include "Vk_AllocatedResource.h"

#include <cstdint>
#include <filesystem>

class Rhi_TimelineFence;

// One-shot diagnostic readback. No allocations or GPU waits unless Record is requested.
class Vk_FrameCapture {
public:
    Vk_FrameCapture( VkDevice aDevice, VmaAllocator aAllocator, const Rhi_TimelineFence* aTimeline = nullptr );
    ~Vk_FrameCapture();
    Vk_FrameCapture( const Vk_FrameCapture& )            = delete;
    Vk_FrameCapture& operator=( const Vk_FrameCapture& ) = delete;
    void             Record( VkCommandBuffer aCommandBuffer, VkImage anImage, VkFormat aFormat, VkExtent2D anExtent );
    void             Save( const std::filesystem::path& aPath, uint64_t aWaitValue = 0 );

private:
    bool WaitForReadback( uint64_t aWaitValue ) const;

    VkDevice                 myDevice;
    VmaAllocator             myAllocator;
    const Rhi_TimelineFence* myTimeline  = nullptr;
    uint64_t                 myLastWait  = 0;
    bool                     myCompleted = false;
    Vk_AllocatedBuffer       myReadback{};
    VkExtent2D               myExtent{};
    bool                     myBgra = false;
};
