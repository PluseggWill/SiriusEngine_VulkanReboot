#include "Vk_ResourceContext.h"

#include "../Util/Util_Logger.h"
#include "Vk_Initializer.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <stdexcept>
#include <vector>

void Vk_ResourceContext::Bind( VkDevice aDevice, VmaAllocator aAllocator, VkPhysicalDevice aPhysicalDevice, VkQueue aGraphicsQueue, VkQueue aTransferQueue,
                               VkCommandPool aGraphicsCommandPool, VkCommandPool aTransferCommandPool, uint32_t aGraphicsQueueFamily, uint32_t aTransferQueueFamily ) {
    myDevice              = aDevice;
    myAllocator           = aAllocator;
    myPhysicalDevice      = aPhysicalDevice;
    myGraphicsQueue       = aGraphicsQueue;
    myTransferQueue       = aTransferQueue;
    myGraphicsCommandPool = aGraphicsCommandPool;
    myTransferCommandPool = aTransferCommandPool;
    myGraphicsQueueFamily = aGraphicsQueueFamily;
    myTransferQueueFamily = aTransferQueueFamily;
}

void Vk_ResourceContext::InitUploadSystem( bool aTimelineSupported ) {
    if ( myStagingRing.Capacity() != 0 ) {
        return;
    }
    myStagingRing.Init( myAllocator, kStagingRingBytes, myGraphicsQueueFamily, myTransferQueueFamily );
    myUploadTimeline.Init( myDevice, aTimelineSupported );
    myUploadStats                = {};
    myUploadStats.myRingCapacity = kStagingRingBytes;
    UtilLogger::Info( "STREAM", "Persistent staging ring initialized: capacityMiB=" + std::to_string( kStagingRingBytes / ( 1024 * 1024 ) )
                                    + " chunkBudgetMiB=" + std::to_string( kUploadChunkBytes / ( 1024 * 1024 ) )
                                    + " completion=" + ( myUploadTimeline.IsEnabled() ? "timeline" : "fence-compatibility" ) );
}

void Vk_ResourceContext::ShutdownUploadSystem() {
    myUploadBatch = {};
    myUploadTimeline.Shutdown();
    myStagingRing.Shutdown();
    myUploadStats = {};
}

void Vk_ResourceContext::BeginSceneUploadBatch() const {
    if ( myUploadBatch.myActive ) {
        throw std::runtime_error( "Vk_ResourceContext: nested BeginSceneUploadBatch" );
    }
    myUploadBatch                         = UploadBatchState{};
    myUploadBatch.myActive                = true;
    myUploadBatch.myWaitStartMilliseconds = myUploadStats.myCpuWaitMilliseconds;
}

void Vk_ResourceContext::EndSceneUploadBatch() const {
    if ( !myUploadBatch.myActive ) {
        return;
    }

    FlushUploadBatchChunk();

    UtilLogger::Info( "STREAM", "GPU upload batch bytes=" + std::to_string( myUploadBatch.myTotalBytes ) + " submits=" + std::to_string( myUploadBatch.mySubmitCount )
                                    + " waitMs=" + std::to_string( myUploadStats.myCpuWaitMilliseconds - myUploadBatch.myWaitStartMilliseconds ) );

    myUploadBatch = UploadBatchState{};
}

Vk_StagingSlice Vk_ResourceContext::StageBytes( const void* someData, VkDeviceSize aSize, VkDeviceSize anAlignment ) const {
    if ( myStagingRing.Capacity() == 0 ) {
        throw std::runtime_error( "Vk_ResourceContext: upload system is not initialized" );
    }
    if ( aSize > myStagingRing.Capacity() ) {
        throw std::runtime_error( "Vk_ResourceContext: one upload is larger than the staging ring" );
    }

    if ( myUploadBatch.myActive && myUploadBatch.myRecording && myUploadBatch.myChunkBytes + aSize > kUploadChunkBytes ) {
        FlushUploadBatchChunk();
    }

    myStagingRing.Collect( myUploadTimeline.CompletedValue() );
    Vk_StagingSlice slice{};
    if ( !myStagingRing.Stage( someData, aSize, anAlignment, slice ) && myUploadBatch.myActive && myUploadBatch.myRecording ) {
        FlushUploadBatchChunk();
    }
    if ( !slice.IsValid() && !myStagingRing.Stage( someData, aSize, anAlignment, slice ) ) {
        throw std::runtime_error( "Vk_ResourceContext: staging ring exhausted before prior uploads completed" );
    }

    if ( myUploadBatch.myActive ) {
        myUploadBatch.myChunkBytes += aSize;
        myUploadBatch.myTotalBytes += aSize;
    }
    myUploadStats.myBytesUploaded += static_cast< uint64_t >( aSize );
    myUploadStats.myRingPeakUsed = std::max( myUploadStats.myRingPeakUsed, myStagingRing.PeakUsedBytes() );
    return slice;
}

void Vk_ResourceContext::RetireStagingSlice( Vk_StagingSlice& aSlice, uint64_t aCompletionValue ) const {
    if ( !aSlice.IsValid() ) {
        return;
    }
    if ( myUploadBatch.myActive && aCompletionValue == 0 ) {
        myUploadBatch.myPendingStagingSlices.push_back( aSlice );
    }
    else {
        myStagingRing.Commit( aSlice, aCompletionValue );
        // SubmitAndWaitForUpload already proved this exact value complete.
        myStagingRing.Collect( aCompletionValue );
    }
    aSlice = {};
}

Vk_UploadStats Vk_ResourceContext::GetUploadStats() const {
    Vk_UploadStats stats = myUploadStats;
    stats.myRingCapacity = myStagingRing.Capacity();
    stats.myRingPeakUsed = std::max( stats.myRingPeakUsed, myStagingRing.PeakUsedBytes() );
    return stats;
}

void Vk_ResourceContext::CreateBuffer( VkDeviceSize aSize, VkBufferUsageFlags aBufferUsage, VmaMemoryUsage aMemoryUsage, Vk_AllocatedBuffer& aBuffer,
                                       bool aIsExclusive ) const {
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size  = aSize;
    bufferInfo.usage = aBufferUsage;

    if ( aIsExclusive || myGraphicsQueueFamily == myTransferQueueFamily ) {
        bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    }
    else {
        const uint32_t queueFamilyIndices[] = { myGraphicsQueueFamily, myTransferQueueFamily };
        bufferInfo.sharingMode              = VK_SHARING_MODE_CONCURRENT;
        bufferInfo.queueFamilyIndexCount    = 2;
        bufferInfo.pQueueFamilyIndices      = queueFamilyIndices;
    }

    VmaAllocationCreateInfo vmaAllocInfo{};
    vmaAllocInfo.usage = aMemoryUsage;

    if ( vmaCreateBuffer( myAllocator, &bufferInfo, &vmaAllocInfo, &aBuffer.myBuffer, &aBuffer.myAllocation, nullptr ) != VK_SUCCESS ) {
        throw std::runtime_error( "failed to create buffer through VMA!" );
    }
}

void Vk_ResourceContext::CreateImage( VkExtent2D anExtent, VkFormat aFormat, VkImageTiling aTiling, VkImageUsageFlags anImageUsage, VmaMemoryUsage aMemoryUsage,
                                      uint32_t aMipLevel, VkSampleCountFlagBits aNumSamples, Vk_AllocatedImage& anImage, const uint32_t aArrayLayers ) const {
    const VkExtent3D extent = { anExtent.width, anExtent.height, 1 };
    CreateImage( extent, aFormat, aTiling, anImageUsage, aMemoryUsage, aMipLevel, aNumSamples, anImage, aArrayLayers );
}

void Vk_ResourceContext::CreateImage( VkExtent3D anExtent, VkFormat aFormat, VkImageTiling aTiling, VkImageUsageFlags anImageUsage, VmaMemoryUsage aMemoryUsage,
                                      uint32_t aMipLevel, VkSampleCountFlagBits aNumSamples, Vk_AllocatedImage& anImage, const uint32_t aArrayLayers ) const {
    VkImageCreateInfo imageInfo = VkInit::ImageCreateInfo( aFormat, anImageUsage, anExtent );
    imageInfo.mipLevels         = aMipLevel;
    imageInfo.arrayLayers       = std::max( 1u, aArrayLayers );
    imageInfo.tiling            = aTiling;
    imageInfo.samples           = aNumSamples;
    imageInfo.flags             = 0;
    std::array< uint32_t, 2 > queueFamilyIndices{};
    VkInit::FillImageSharingMode( myGraphicsQueueFamily, myTransferQueueFamily, queueFamilyIndices, imageInfo );

    VmaAllocationCreateInfo vmaAllocInfo{};
    vmaAllocInfo.usage = aMemoryUsage;

    if ( vmaCreateImage( myAllocator, &imageInfo, &vmaAllocInfo, &anImage.myImage, &anImage.myAllocation, nullptr ) != VK_SUCCESS ) {
        throw std::runtime_error( "failed to create image through VMA!" );
    }
}

void Vk_ResourceContext::CreateCubemapImage( VkExtent2D anExtent, VkFormat aFormat, VkImageUsageFlags anImageUsage, VmaMemoryUsage aMemoryUsage, uint32_t aMipLevel,
                                             Vk_AllocatedImage& anImage ) const {
    VkImageCreateInfo imageInfo = VkInit::ImageCreateInfo( aFormat, anImageUsage, { anExtent.width, anExtent.height, 1 } );
    imageInfo.mipLevels         = aMipLevel;
    imageInfo.arrayLayers       = 6;
    imageInfo.flags             = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    std::array< uint32_t, 2 > queueFamilyIndices{};
    VkInit::FillImageSharingMode( myGraphicsQueueFamily, myTransferQueueFamily, queueFamilyIndices, imageInfo );

    VmaAllocationCreateInfo vmaAllocInfo{};
    vmaAllocInfo.usage = aMemoryUsage;

    if ( vmaCreateImage( myAllocator, &imageInfo, &vmaAllocInfo, &anImage.myImage, &anImage.myAllocation, nullptr ) != VK_SUCCESS ) {
        throw std::runtime_error( "Vk_ResourceContext: failed to create cubemap image through VMA" );
    }
}

void Vk_ResourceContext::TransitionCubemapLayout( VkImage aImage, VkFormat aFormat, VkImageLayout anOldLayout, VkImageLayout aNewLayout, uint32_t aMipLevel ) const {
    VkCommandBuffer commandBuffer = BeginSingleTimeCommands( myGraphicsCommandPool, true );

    VkImageMemoryBarrier barrier{};
    barrier.sType                           = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout                       = anOldLayout;
    barrier.newLayout                       = aNewLayout;
    barrier.srcQueueFamilyIndex             = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex             = VK_QUEUE_FAMILY_IGNORED;
    barrier.image                           = aImage;
    barrier.subresourceRange.baseMipLevel   = 0;
    barrier.subresourceRange.levelCount     = aMipLevel;
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount     = 6;
    barrier.subresourceRange.aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT;

    VkPipelineStageFlags srcStage;
    VkPipelineStageFlags dstStage;

    if ( anOldLayout == VK_IMAGE_LAYOUT_UNDEFINED && aNewLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL ) {
        barrier.srcAccessMask = 0;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        srcStage              = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        dstStage              = VK_PIPELINE_STAGE_TRANSFER_BIT;
    }
    else if ( anOldLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL && aNewLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL ) {
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        srcStage              = VK_PIPELINE_STAGE_TRANSFER_BIT;
        dstStage              = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    }
    else {
        throw std::invalid_argument( "Vk_ResourceContext: unsupported cubemap layout transition" );
    }

    vkCmdPipelineBarrier( commandBuffer, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &barrier );
    EndSingleTimeCommands( commandBuffer, myGraphicsCommandPool, myGraphicsQueue, true );
}

void Vk_ResourceContext::TransitionImageLayout( VkImage aImage, VkFormat aFormat, VkImageLayout anOldLayout, VkImageLayout aNewLayout, uint32_t aMipLevel,
                                                uint32_t aArrayLayers ) const {
    VkCommandBuffer commandBuffer = BeginSingleTimeCommands( myGraphicsCommandPool, true );

    VkImageMemoryBarrier barrier{};
    barrier.sType                           = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout                       = anOldLayout;
    barrier.newLayout                       = aNewLayout;
    barrier.srcQueueFamilyIndex             = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex             = VK_QUEUE_FAMILY_IGNORED;
    barrier.image                           = aImage;
    barrier.subresourceRange.baseMipLevel   = 0;
    barrier.subresourceRange.levelCount     = aMipLevel;
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount     = aArrayLayers;

    if ( aNewLayout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL ) {
        barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        if ( HasStencilComponent( aFormat ) ) {
            barrier.subresourceRange.aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
        }
    }
    else {
        barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    }

    VkPipelineStageFlags srcStage;
    VkPipelineStageFlags dstStage;

    if ( anOldLayout == VK_IMAGE_LAYOUT_UNDEFINED && aNewLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL ) {
        barrier.srcAccessMask = 0;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        srcStage              = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        dstStage              = VK_PIPELINE_STAGE_TRANSFER_BIT;
    }
    else if ( anOldLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL && aNewLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL ) {
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        srcStage              = VK_PIPELINE_STAGE_TRANSFER_BIT;
        dstStage              = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    }
    else if ( anOldLayout == VK_IMAGE_LAYOUT_UNDEFINED && aNewLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL ) {
        // Discard contents; used for feature atlases sampled when the producer pass is skipped.
        barrier.srcAccessMask = 0;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        srcStage              = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        dstStage              = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    }
    else if ( anOldLayout == VK_IMAGE_LAYOUT_UNDEFINED && aNewLayout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL ) {
        barrier.srcAccessMask = 0;
        barrier.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        srcStage              = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        dstStage              = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    }
    else {
        throw std::invalid_argument( "unsupported layout transition!" );
    }

    vkCmdPipelineBarrier( commandBuffer, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &barrier );
    EndSingleTimeCommands( commandBuffer, myGraphicsCommandPool, myGraphicsQueue, true );
}

uint64_t Vk_ResourceContext::CopyBufferToImage( VkBuffer aBuffer, VkImage aImage, uint32_t aWidth, uint32_t aHeight, VkDeviceSize aBufferOffset ) const {
    const size_t mip0Offset = 0;
    return CopyBufferToImageMips( aBuffer, aImage, aWidth, aHeight, 1u, &mip0Offset, aBufferOffset );
}

uint64_t Vk_ResourceContext::CopyBufferToImageMips( VkBuffer aBuffer, VkImage aImage, uint32_t aWidth, uint32_t aHeight, uint32_t aMipCount, const size_t* aMipByteOffsets,
                                                    VkDeviceSize aBufferBaseOffset ) const {
    if ( aMipCount == 0u || aMipByteOffsets == nullptr ) {
        throw std::invalid_argument( "CopyBufferToImageMips: mipCount/offsets invalid" );
    }

    std::vector< VkBufferImageCopy > regions( aMipCount );
    for ( uint32_t mip = 0; mip < aMipCount; ++mip ) {
        const uint32_t     mipW                = std::max( 1u, aWidth >> mip );
        const uint32_t     mipH                = std::max( 1u, aHeight >> mip );
        VkBufferImageCopy& region              = regions[ mip ];
        region                                 = {};
        region.bufferOffset                    = aBufferBaseOffset + static_cast< VkDeviceSize >( aMipByteOffsets[ mip ] );
        region.bufferRowLength                 = 0;
        region.bufferImageHeight               = 0;
        region.imageSubresource.aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT;
        region.imageSubresource.mipLevel       = mip;
        region.imageSubresource.baseArrayLayer = 0;
        region.imageSubresource.layerCount     = 1;
        region.imageOffset                     = { 0, 0, 0 };
        region.imageExtent                     = { mipW, mipH, 1 };
    }

    const bool      batched       = myUploadBatch.myActive;
    VkCommandPool   commandPool   = batched ? myGraphicsCommandPool : myTransferCommandPool;
    VkQueue         queue         = batched ? myGraphicsQueue : myTransferQueue;
    VkCommandBuffer commandBuffer = BeginSingleTimeCommands( commandPool, batched );
    vkCmdCopyBufferToImage( commandBuffer, aBuffer, aImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, aMipCount, regions.data() );
    return EndSingleTimeCommands( commandBuffer, commandPool, queue, batched );
}

uint64_t Vk_ResourceContext::CopyBufferToCubemapFace( VkBuffer aBuffer, VkImage aImage, uint32_t aWidth, uint32_t aHeight, uint32_t aFaceIndex, uint32_t aMipLevel,
                                                      VkDeviceSize aBufferOffset ) const {
    const bool        batched       = myUploadBatch.myActive;
    VkCommandPool     commandPool   = batched ? myGraphicsCommandPool : myTransferCommandPool;
    VkQueue           queue         = batched ? myGraphicsQueue : myTransferQueue;
    VkCommandBuffer   commandBuffer = BeginSingleTimeCommands( commandPool, batched );
    VkBufferImageCopy region{};
    region.bufferOffset                    = aBufferOffset;
    region.bufferRowLength                 = 0;
    region.bufferImageHeight               = 0;
    region.imageSubresource.aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.mipLevel       = aMipLevel;
    region.imageSubresource.baseArrayLayer = aFaceIndex;
    region.imageSubresource.layerCount     = 1;
    region.imageOffset                     = { 0, 0, 0 };
    region.imageExtent                     = { aWidth, aHeight, 1 };

    vkCmdCopyBufferToImage( commandBuffer, aBuffer, aImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region );
    return EndSingleTimeCommands( commandBuffer, commandPool, queue, batched );
}

uint64_t Vk_ResourceContext::CopyBuffer( VkBuffer aSrcBuffer, VkBuffer aDstBuffer, VkDeviceSize aSize, VkDeviceSize aSrcOffset, VkDeviceSize aDstOffset ) const {
    const bool      batched       = myUploadBatch.myActive;
    VkCommandPool   commandPool   = batched ? myGraphicsCommandPool : myTransferCommandPool;
    VkQueue         queue         = batched ? myGraphicsQueue : myTransferQueue;
    VkCommandBuffer commandBuffer = BeginSingleTimeCommands( commandPool, batched );
    VkBufferCopy    copyRegion{};
    copyRegion.srcOffset = aSrcOffset;
    copyRegion.dstOffset = aDstOffset;
    copyRegion.size      = aSize;
    vkCmdCopyBuffer( commandBuffer, aSrcBuffer, aDstBuffer, 1, &copyRegion );
    return EndSingleTimeCommands( commandBuffer, commandPool, queue, batched );
}

void Vk_ResourceContext::GenerateMipmaps( VkImage aImage, VkFormat aImageFormat, int32_t aTexWidth, int32_t aTexHeight, uint32_t aMipLevel ) const {
    VkFormatProperties formatProperties{};
    vkGetPhysicalDeviceFormatProperties( myPhysicalDevice, aImageFormat, &formatProperties );
    if ( !( formatProperties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT ) ) {
        throw std::runtime_error( "texture image does not support linear blitting!" );
    }

    VkCommandBuffer      commandBuffer = BeginSingleTimeCommands( myGraphicsCommandPool, true );
    VkImageMemoryBarrier barrier{};
    barrier.sType                           = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.image                           = aImage;
    barrier.srcQueueFamilyIndex             = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex             = VK_QUEUE_FAMILY_IGNORED;
    barrier.subresourceRange.aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount     = 1;
    barrier.subresourceRange.levelCount     = 1;

    int32_t mipWidth  = aTexWidth;
    int32_t mipHeight = aTexHeight;
    for ( uint32_t i = 1; i < aMipLevel; ++i ) {
        barrier.subresourceRange.baseMipLevel = i - 1;
        barrier.oldLayout                     = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.newLayout                     = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        barrier.srcAccessMask                 = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask                 = VK_ACCESS_TRANSFER_READ_BIT;
        vkCmdPipelineBarrier( commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier );

        VkImageBlit blit{};
        blit.srcOffsets[ 0 ]               = { 0, 0, 0 };
        blit.srcOffsets[ 1 ]               = { mipWidth, mipHeight, 1 };
        blit.srcSubresource.aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT;
        blit.srcSubresource.mipLevel       = i - 1;
        blit.srcSubresource.baseArrayLayer = 0;
        blit.srcSubresource.layerCount     = 1;
        blit.dstOffsets[ 0 ]               = { 0, 0, 0 };
        blit.dstOffsets[ 1 ]               = { mipWidth > 1 ? mipWidth / 2 : 1, mipHeight > 1 ? mipHeight / 2 : 1, 1 };
        blit.dstSubresource.aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT;
        blit.dstSubresource.mipLevel       = i;
        blit.dstSubresource.baseArrayLayer = 0;
        blit.dstSubresource.layerCount     = 1;
        vkCmdBlitImage( commandBuffer, aImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, aImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR );

        barrier.oldLayout     = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        barrier.newLayout     = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier( commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0,
                              nullptr, 1, &barrier );

        if ( mipWidth > 1 ) {
            mipWidth /= 2;
        }
        if ( mipHeight > 1 ) {
            mipHeight /= 2;
        }
    }

    barrier.subresourceRange.baseMipLevel = aMipLevel - 1;
    barrier.oldLayout                     = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout                     = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.srcAccessMask                 = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask                 = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier( commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0,
                          nullptr, 1, &barrier );

    EndSingleTimeCommands( commandBuffer, myGraphicsCommandPool, myGraphicsQueue, true );
}

void Vk_ResourceContext::GenerateCubemapMipmaps( VkImage aImage, VkFormat aImageFormat, int32_t aFaceWidth, int32_t aFaceHeight, uint32_t aMipLevel ) const {
    VkFormatProperties formatProperties{};
    vkGetPhysicalDeviceFormatProperties( myPhysicalDevice, aImageFormat, &formatProperties );
    if ( !( formatProperties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT ) ) {
        throw std::runtime_error( "cubemap image does not support linear blitting!" );
    }

    VkCommandBuffer      commandBuffer = BeginSingleTimeCommands( myGraphicsCommandPool, true );
    VkImageMemoryBarrier barrier{};
    barrier.sType                           = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.image                           = aImage;
    barrier.srcQueueFamilyIndex             = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex             = VK_QUEUE_FAMILY_IGNORED;
    barrier.subresourceRange.aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount     = 6;
    barrier.subresourceRange.levelCount     = 1;

    int32_t mipWidth  = aFaceWidth;
    int32_t mipHeight = aFaceHeight;
    for ( uint32_t i = 1; i < aMipLevel; ++i ) {
        for ( uint32_t face = 0; face < 6; ++face ) {
            barrier.subresourceRange.baseMipLevel   = i - 1;
            barrier.subresourceRange.baseArrayLayer = face;
            barrier.subresourceRange.layerCount     = 1;
            barrier.oldLayout                       = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout                       = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            barrier.srcAccessMask                   = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask                   = VK_ACCESS_TRANSFER_READ_BIT;
            vkCmdPipelineBarrier( commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier );

            VkImageBlit blit{};
            blit.srcOffsets[ 0 ]               = { 0, 0, 0 };
            blit.srcOffsets[ 1 ]               = { mipWidth, mipHeight, 1 };
            blit.srcSubresource.aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT;
            blit.srcSubresource.mipLevel       = i - 1;
            blit.srcSubresource.baseArrayLayer = face;
            blit.srcSubresource.layerCount     = 1;
            blit.dstOffsets[ 0 ]               = { 0, 0, 0 };
            blit.dstOffsets[ 1 ]               = { mipWidth > 1 ? mipWidth / 2 : 1, mipHeight > 1 ? mipHeight / 2 : 1, 1 };
            blit.dstSubresource.aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT;
            blit.dstSubresource.mipLevel       = i;
            blit.dstSubresource.baseArrayLayer = face;
            blit.dstSubresource.layerCount     = 1;
            vkCmdBlitImage( commandBuffer, aImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, aImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR );

            barrier.oldLayout     = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            barrier.newLayout     = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            vkCmdPipelineBarrier( commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr,
                                  0, nullptr, 1, &barrier );
        }

        if ( mipWidth > 1 ) {
            mipWidth /= 2;
        }
        if ( mipHeight > 1 ) {
            mipHeight /= 2;
        }
    }

    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount     = 6;
    barrier.subresourceRange.baseMipLevel   = aMipLevel - 1;
    barrier.oldLayout                       = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout                       = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.srcAccessMask                   = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask                   = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier( commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0,
                          nullptr, 1, &barrier );

    EndSingleTimeCommands( commandBuffer, myGraphicsCommandPool, myGraphicsQueue, true );
}

VkImageView Vk_ResourceContext::CreateImageView( VkImage anImage, VkFormat aFormat, VkImageAspectFlags anAspect, uint32_t aMipLevel ) const {
    return CreateArrayImageView( anImage, aFormat, anAspect, aMipLevel, 1 );
}

VkImageView Vk_ResourceContext::CreateArrayImageView( VkImage anImage, VkFormat aFormat, VkImageAspectFlags anAspect, uint32_t aMipLevel, uint32_t aArrayLayers ) const {
    VkImageViewCreateInfo viewInfo       = VkInit::ImageViewCreateInfo( aFormat, anImage, anAspect, aMipLevel );
    viewInfo.viewType                    = aArrayLayers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.subresourceRange.layerCount = std::max( 1u, aArrayLayers );

    VkImageView imageView;
    if ( vkCreateImageView( myDevice, &viewInfo, nullptr, &imageView ) != VK_SUCCESS ) {
        throw std::runtime_error( "Vk_ResourceContext: failed to create image view" );
    }

    return imageView;
}

VkImageView Vk_ResourceContext::CreateArrayLayerImageView( VkImage anImage, VkFormat aFormat, VkImageAspectFlags anAspect, uint32_t aMipLevel, uint32_t aArrayLayer ) const {
    VkImageViewCreateInfo viewInfo           = VkInit::ImageViewCreateInfo( aFormat, anImage, anAspect, aMipLevel );
    viewInfo.viewType                        = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.subresourceRange.baseArrayLayer = aArrayLayer;
    viewInfo.subresourceRange.layerCount     = 1;

    VkImageView imageView;
    if ( vkCreateImageView( myDevice, &viewInfo, nullptr, &imageView ) != VK_SUCCESS ) {
        throw std::runtime_error( "Vk_ResourceContext: failed to create array layer image view" );
    }

    return imageView;
}

VkImageView Vk_ResourceContext::CreateCubemapImageView( VkImage anImage, VkFormat aFormat, VkImageAspectFlags anAspect, uint32_t aMipLevel ) const {
    VkImageViewCreateInfo viewInfo       = VkInit::ImageViewCreateInfo( aFormat, anImage, anAspect, aMipLevel );
    viewInfo.viewType                    = VK_IMAGE_VIEW_TYPE_CUBE;
    viewInfo.subresourceRange.layerCount = 6;

    VkImageView imageView;
    if ( vkCreateImageView( myDevice, &viewInfo, nullptr, &imageView ) != VK_SUCCESS ) {
        throw std::runtime_error( "Vk_ResourceContext: failed to create cubemap image view" );
    }

    return imageView;
}

VkCommandBuffer Vk_ResourceContext::BeginSingleTimeCommands( VkCommandPool aCommandPool, bool aDeferToBatch ) const {
    if ( myUploadBatch.myActive && aDeferToBatch && aCommandPool == myGraphicsCommandPool ) {
        if ( !myUploadBatch.myRecording ) {
            const VkCommandBufferAllocateInfo allocInfo = VkInit::CommandBufferAllocInfo( aCommandPool, 1, VK_COMMAND_BUFFER_LEVEL_PRIMARY );
            vkAllocateCommandBuffers( myDevice, &allocInfo, &myUploadBatch.myCommandBuffer );
            const VkCommandBufferBeginInfo beginInfo = VkInit::CommandBufferBeginInfo( VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT );
            vkBeginCommandBuffer( myUploadBatch.myCommandBuffer, &beginInfo );
            myUploadBatch.myRecording = true;
        }
        return myUploadBatch.myCommandBuffer;
    }

    const VkCommandBufferAllocateInfo allocInfo = VkInit::CommandBufferAllocInfo( aCommandPool, 1, VK_COMMAND_BUFFER_LEVEL_PRIMARY );
    VkCommandBuffer                   commandBuffer;
    vkAllocateCommandBuffers( myDevice, &allocInfo, &commandBuffer );

    const VkCommandBufferBeginInfo beginInfo = VkInit::CommandBufferBeginInfo( VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT );
    vkBeginCommandBuffer( commandBuffer, &beginInfo );
    return commandBuffer;
}

uint64_t Vk_ResourceContext::EndSingleTimeCommands( VkCommandBuffer aCommandBuffer, VkCommandPool aCommandPool, VkQueue aQueue, bool aDeferToBatch ) const {
    if ( myUploadBatch.myActive && aDeferToBatch && aCommandPool == myGraphicsCommandPool ) {
        ( void )aCommandBuffer;
        ( void )aQueue;
        return 0;
    }

    vkEndCommandBuffer( aCommandBuffer );

    VkSubmitInfo submitInfo{};
    submitInfo.sType               = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.commandBufferCount  = 1;
    submitInfo.pCommandBuffers     = &aCommandBuffer;
    const uint64_t completionValue = SubmitAndWaitForUpload( aQueue, submitInfo );
    vkFreeCommandBuffers( myDevice, aCommandPool, 1, &aCommandBuffer );
    return completionValue;
}

uint64_t Vk_ResourceContext::SubmitAndWaitForUpload( VkQueue aQueue, const VkSubmitInfo& aSubmitInfo ) const {
    const auto waitStart       = std::chrono::steady_clock::now();
    VkResult   submitResult    = VK_SUCCESS;
    VkResult   waitResult      = VK_SUCCESS;
    uint64_t   completionValue = myUploadTimeline.AcquireSignalValue();

    if ( myUploadTimeline.IsEnabled() ) {
        VkTimelineSemaphoreSubmitInfo timelineInfo{};
        timelineInfo.sType                     = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO;
        timelineInfo.signalSemaphoreValueCount = 1;
        timelineInfo.pSignalSemaphoreValues    = &completionValue;

        const VkSemaphore signalSemaphore = myUploadTimeline.Semaphore();
        VkSubmitInfo      submitInfo      = aSubmitInfo;
        timelineInfo.pNext                = submitInfo.pNext;
        submitInfo.pNext                  = &timelineInfo;
        submitInfo.signalSemaphoreCount   = 1;
        submitInfo.pSignalSemaphores      = &signalSemaphore;

        submitResult = vkQueueSubmit( aQueue, 1, &submitInfo, VK_NULL_HANDLE );
        if ( submitResult == VK_SUCCESS ) {
            myUploadTimeline.NotifySubmitted( completionValue );
            waitResult = myUploadTimeline.WaitFor( completionValue ) ? VK_SUCCESS : VK_ERROR_DEVICE_LOST;
        }
    }
    else {
        VkFenceCreateInfo fenceInfo{};
        fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;

        VkFence fence = VK_NULL_HANDLE;
        if ( vkCreateFence( myDevice, &fenceInfo, nullptr, &fence ) != VK_SUCCESS ) {
            throw std::runtime_error( "Vk_ResourceContext: upload fence creation failed" );
        }
        submitResult = vkQueueSubmit( aQueue, 1, &aSubmitInfo, fence );
        waitResult   = submitResult == VK_SUCCESS ? vkWaitForFences( myDevice, 1, &fence, VK_TRUE, UINT64_MAX ) : submitResult;
        vkDestroyFence( myDevice, fence, nullptr );
    }

    const auto waitEnd = std::chrono::steady_clock::now();
    myUploadStats.myCpuWaitMilliseconds += std::chrono::duration< double, std::milli >( waitEnd - waitStart ).count();
    ++myUploadStats.mySubmitCount;

    if ( submitResult != VK_SUCCESS || waitResult != VK_SUCCESS ) {
        throw std::runtime_error( "Vk_ResourceContext: upload submission failed" );
    }
    return completionValue;
}

void Vk_ResourceContext::FlushUploadBatchChunk() const {
    if ( myUploadBatch.myRecording ) {
        vkEndCommandBuffer( myUploadBatch.myCommandBuffer );

        VkSubmitInfo submitInfo{};
        submitInfo.sType               = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submitInfo.commandBufferCount  = 1;
        submitInfo.pCommandBuffers     = &myUploadBatch.myCommandBuffer;
        const uint64_t completionValue = SubmitAndWaitForUpload( myGraphicsQueue, submitInfo );
        vkFreeCommandBuffers( myDevice, myGraphicsCommandPool, 1, &myUploadBatch.myCommandBuffer );

        for ( const Vk_StagingSlice& slice : myUploadBatch.myPendingStagingSlices ) {
            myStagingRing.Commit( slice, completionValue );
        }
        myStagingRing.Collect( completionValue );
        ++myUploadBatch.mySubmitCount;
    }

    myUploadBatch.myCommandBuffer = VK_NULL_HANDLE;
    myUploadBatch.myRecording     = false;
    myUploadBatch.myChunkBytes    = 0;
    myUploadBatch.myPendingStagingSlices.clear();
}

bool Vk_ResourceContext::HasStencilComponent( VkFormat aFormat ) {
    return aFormat == VK_FORMAT_D32_SFLOAT_S8_UINT || aFormat == VK_FORMAT_D24_UNORM_S8_UINT;
}
