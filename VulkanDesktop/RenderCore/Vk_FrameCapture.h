#pragma once

#include "Vk_AllocatedResource.h"
#include <filesystem>

// One-shot diagnostic readback. No allocations or GPU waits unless Record is requested.
class Vk_FrameCapture {
public:
    Vk_FrameCapture( VkDevice aDevice, VmaAllocator aAllocator );
    ~Vk_FrameCapture();
    Vk_FrameCapture( const Vk_FrameCapture& )            = delete;
    Vk_FrameCapture& operator=( const Vk_FrameCapture& ) = delete;
    void             Record( VkCommandBuffer aCommandBuffer, VkImage anImage, VkFormat aFormat, VkExtent2D anExtent );
    void             Save( const std::filesystem::path& aPath );

private:
    VkDevice           myDevice;
    VmaAllocator       myAllocator;
    Vk_AllocatedBuffer myReadback{};
    VkExtent2D         myExtent{};
    bool               myBgra = false;
};
