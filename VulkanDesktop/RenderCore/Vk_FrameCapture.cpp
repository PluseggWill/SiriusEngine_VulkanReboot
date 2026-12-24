#include "Vk_FrameCapture.h"
#include "../Rhi/Rhi_Queue.h"
#include "../Util/Util_Logger.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#pragma warning( push )
#pragma warning( disable : 4996 )
#include <stb-master/stb_image_write.h>
#pragma warning( pop )

#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <vector>

Vk_FrameCapture::Vk_FrameCapture( VkDevice aDevice, VmaAllocator aAllocator, const Rhi_TimelineFence* aTimeline )
    : myDevice( aDevice ), myAllocator( aAllocator ), myTimeline( aTimeline ) {}

Vk_FrameCapture::~Vk_FrameCapture() {
    if ( myReadback.myBuffer != VK_NULL_HANDLE ) {
        if ( !myCompleted ) {
            ( void )WaitForReadback( myLastWait );
        }
        vmaDestroyBuffer( myAllocator, myReadback.myBuffer, myReadback.myAllocation );
    }
}

bool Vk_FrameCapture::WaitForReadback( uint64_t aWaitValue ) const {
    if ( myTimeline != nullptr && myTimeline->IsValid() ) {
        const uint64_t target = aWaitValue > 0 ? aWaitValue : myTimeline->LastSubmittedValue();
        return myTimeline->Wait( target );
    }
    return vkDeviceWaitIdle( myDevice ) == VK_SUCCESS;
}

void Vk_FrameCapture::Record( VkCommandBuffer aCommandBuffer, VkImage anImage, VkFormat aFormat, VkExtent2D anExtent ) {
    myBgra = aFormat == VK_FORMAT_B8G8R8A8_SRGB || aFormat == VK_FORMAT_B8G8R8A8_UNORM;
    if ( !myBgra && aFormat != VK_FORMAT_R8G8B8A8_SRGB && aFormat != VK_FORMAT_R8G8B8A8_UNORM ) {
        throw std::runtime_error( "Capture requires an RGBA8 or BGRA8 swapchain" );
    }
    myExtent = anExtent;
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size  = static_cast< VkDeviceSize >( anExtent.width ) * anExtent.height * 4;
    bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VmaAllocationCreateInfo allocInfo{};
    allocInfo.usage = VMA_MEMORY_USAGE_GPU_TO_CPU;
    if ( vmaCreateBuffer( myAllocator, &bufferInfo, &allocInfo, &myReadback.myBuffer, &myReadback.myAllocation, nullptr ) != VK_SUCCESS ) {
        throw std::runtime_error( "Capture readback allocation failed" );
    }

    VkImageMemoryBarrier barrier{};
    barrier.sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image               = anImage;
    barrier.subresourceRange    = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    barrier.oldLayout           = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    barrier.newLayout           = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.srcAccessMask       = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.dstAccessMask       = VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier( aCommandBuffer, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier );
    VkBufferImageCopy copy{};
    copy.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    copy.imageExtent      = { anExtent.width, anExtent.height, 1 };
    vkCmdCopyImageToBuffer( aCommandBuffer, anImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, myReadback.myBuffer, 1, &copy );
    barrier.oldLayout     = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.newLayout     = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    vkCmdPipelineBarrier( aCommandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier );

    VkMemoryBarrier hostBarrier{};
    hostBarrier.sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    hostBarrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    hostBarrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier( aCommandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &hostBarrier, 0, nullptr, 0, nullptr );
}

void Vk_FrameCapture::Save( const std::filesystem::path& aPath, uint64_t aWaitValue ) {
    if ( myReadback.myBuffer == VK_NULL_HANDLE )
        return;
    myLastWait = aWaitValue;
    if ( !WaitForReadback( aWaitValue ) )
        throw std::runtime_error( "Capture GPU wait failed" );
    myCompleted  = true;
    void* mapped = nullptr;
    if ( vmaMapMemory( myAllocator, myReadback.myAllocation, &mapped ) != VK_SUCCESS )
        throw std::runtime_error( "Capture mapping failed" );
    const VkResult invalidate = vmaInvalidateAllocation( myAllocator, myReadback.myAllocation, 0, VK_WHOLE_SIZE );
    if ( invalidate != VK_SUCCESS ) {
        vmaUnmapMemory( myAllocator, myReadback.myAllocation );
        throw std::runtime_error( "Capture invalidate failed" );
    }
    const size_t                 size = static_cast< size_t >( myExtent.width ) * myExtent.height * 4;
    std::vector< unsigned char > pixels( static_cast< unsigned char* >( mapped ), static_cast< unsigned char* >( mapped ) + size );
    vmaUnmapMemory( myAllocator, myReadback.myAllocation );
    for ( size_t i = 0; i < size; i += 4 ) {
        if ( myBgra )
            std::swap( pixels[ i ], pixels[ i + 2 ] );
        pixels[ i + 3 ] = 255;
    }
    std::filesystem::create_directories( aPath.parent_path() );
    std::ofstream file( aPath, std::ios::binary );
    const auto    write  = []( void* context, void* data, int bytes ) { static_cast< std::ofstream* >( context )->write( static_cast< const char* >( data ), bytes ); };
    const int     result = stbi_write_png_to_func( write, &file, static_cast< int >( myExtent.width ), static_cast< int >( myExtent.height ), 4, pixels.data(),
                                                   static_cast< int >( myExtent.width * 4 ) );
    file.flush();
    if ( !result || !file )
        throw std::runtime_error( "Capture PNG write failed: " + aPath.string() );
    UtilLogger::Info( "CAPTURE", "Saved frame PNG: " + aPath.string() );
}
