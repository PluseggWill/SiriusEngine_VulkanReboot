#pragma once

#include "Vk_StagingRing.h"
#include "Vk_SubmissionTimeline.h"
#include "Vk_Types.h"
#include <cstdint>
#include <vector>
#include <vk_mem_alloc.h>
#include <vulkan/vulkan.h>

// Narrow GPU resource factory surface for load-time paths (meshes, textures, tables).
// Vk_Renderer fills this after device + VMA init; single owner for upload/barrier/alloc helpers.
//
// The persistent staging ring is the only CPU→GPU scratch allocation used by
// streamed scene resources. CPU workers decode files; the render thread stages
// their bytes here and records Vulkan copies.
struct Vk_UploadStats {
    uint64_t     myBytesUploaded       = 0;
    uint64_t     mySubmitCount         = 0;
    double       myCpuWaitMilliseconds = 0.0;
    VkDeviceSize myRingCapacity        = 0;
    VkDeviceSize myRingPeakUsed        = 0;
};

struct Vk_ResourceContext {
    VkDevice         myDevice              = VK_NULL_HANDLE;
    VmaAllocator     myAllocator           = VK_NULL_HANDLE;
    VkPhysicalDevice myPhysicalDevice      = VK_NULL_HANDLE;
    VkQueue          myGraphicsQueue       = VK_NULL_HANDLE;
    VkQueue          myTransferQueue       = VK_NULL_HANDLE;
    VkCommandPool    myGraphicsCommandPool = VK_NULL_HANDLE;
    VkCommandPool    myTransferCommandPool = VK_NULL_HANDLE;
    uint32_t         myGraphicsQueueFamily = 0;
    uint32_t         myTransferQueueFamily = 0;

    void Bind( VkDevice aDevice, VmaAllocator aAllocator, VkPhysicalDevice aPhysicalDevice, VkQueue aGraphicsQueue, VkQueue aTransferQueue, VkCommandPool aGraphicsCommandPool,
               VkCommandPool aTransferCommandPool, uint32_t aGraphicsQueueFamily, uint32_t aTransferQueueFamily );

    // Called once after VMA is created and once before it is destroyed.
    void InitUploadSystem( bool aTimelineSupported );
    void ShutdownUploadSystem();

    void BeginSceneUploadBatch() const;
    void EndSceneUploadBatch() const;

    // Copies bytes into the persistent mapped ring. The returned offset must be
    // passed to the matching copy command, then retired with its completion value.
    Vk_StagingSlice StageBytes( const void* someData, VkDeviceSize aSize, VkDeviceSize anAlignment = 16 ) const;
    void            RetireStagingSlice( Vk_StagingSlice& aSlice, uint64_t aCompletionValue ) const;
    Vk_UploadStats  GetUploadStats() const;

    void CreateBuffer( VkDeviceSize aSize, VkBufferUsageFlags aBufferUsage, VmaMemoryUsage aMemoryUsage, Vk_AllocatedBuffer& aBuffer, bool aIsExclusive ) const;
    void CreateImage( VkExtent2D anExtent, VkFormat aFormat, VkImageTiling aTiling, VkImageUsageFlags anImageUsage, VmaMemoryUsage aMemoryUsage, uint32_t aMipLevel,
                      VkSampleCountFlagBits aNumSamples, Vk_AllocatedImage& anImage, uint32_t aArrayLayers = 1 ) const;
    void CreateImage( VkExtent3D anExtent, VkFormat aFormat, VkImageTiling aTiling, VkImageUsageFlags anImageUsage, VmaMemoryUsage aMemoryUsage, uint32_t aMipLevel,
                      VkSampleCountFlagBits aNumSamples, Vk_AllocatedImage& anImage, uint32_t aArrayLayers = 1 ) const;
    void CreateCubemapImage( VkExtent2D anExtent, VkFormat aFormat, VkImageUsageFlags anImageUsage, VmaMemoryUsage aMemoryUsage, uint32_t aMipLevel,
                             Vk_AllocatedImage& anImage ) const;
    // Transitions the complete image range used by the caller. Plain 2D images
    // keep the default layer count; array textures must pass their full count.
    void TransitionImageLayout( VkImage aImage, VkFormat aFormat, VkImageLayout anOldLayout, VkImageLayout aNewLayout, uint32_t aMipLevel, uint32_t aArrayLayers = 1 ) const;
    void TransitionCubemapLayout( VkImage aImage, VkFormat aFormat, VkImageLayout anOldLayout, VkImageLayout aNewLayout, uint32_t aMipLevel ) const;
    uint64_t CopyBufferToImage( VkBuffer aBuffer, VkImage aImage, uint32_t aWidth, uint32_t aHeight, VkDeviceSize aBufferOffset = 0 ) const;
    // Contiguous mip payload in aBuffer (mip0..); extents are texel sizes. Works for BC and uncompressed.
    uint64_t    CopyBufferToImageMips( VkBuffer aBuffer, VkImage aImage, uint32_t aWidth, uint32_t aHeight, uint32_t aMipCount, const size_t* aMipByteOffsets,
                                       VkDeviceSize aBufferBaseOffset = 0 ) const;
    uint64_t    CopyBufferToCubemapFace( VkBuffer aBuffer, VkImage aImage, uint32_t aWidth, uint32_t aHeight, uint32_t aFaceIndex, uint32_t aMipLevel = 0,
                                         VkDeviceSize aBufferOffset = 0 ) const;
    uint64_t    CopyBuffer( VkBuffer aSrcBuffer, VkBuffer aDstBuffer, VkDeviceSize aSize, VkDeviceSize aSrcOffset = 0, VkDeviceSize aDstOffset = 0 ) const;
    void        GenerateMipmaps( VkImage aImage, VkFormat aImageFormat, int32_t aTexWidth, int32_t aTexHeight, uint32_t aMipLevel ) const;
    void        GenerateCubemapMipmaps( VkImage aImage, VkFormat aImageFormat, int32_t aFaceWidth, int32_t aFaceHeight, uint32_t aMipLevel ) const;
    VkImageView CreateImageView( VkImage anImage, VkFormat aFormat, VkImageAspectFlags anAspect, uint32_t aMipLevel = 1 ) const;
    VkImageView CreateArrayImageView( VkImage anImage, VkFormat aFormat, VkImageAspectFlags anAspect, uint32_t aMipLevel, uint32_t aArrayLayers ) const;
    VkImageView CreateArrayLayerImageView( VkImage anImage, VkFormat aFormat, VkImageAspectFlags anAspect, uint32_t aMipLevel, uint32_t aArrayLayer ) const;
    VkImageView CreateCubemapImageView( VkImage anImage, VkFormat aFormat, VkImageAspectFlags anAspect, uint32_t aMipLevel ) const;

private:
    struct UploadBatchState {
        bool                           myActive                = false;
        VkCommandBuffer                myCommandBuffer         = VK_NULL_HANDLE;
        bool                           myRecording             = false;
        VkDeviceSize                   myChunkBytes            = 0;
        VkDeviceSize                   myTotalBytes            = 0;
        uint64_t                       mySubmitCount           = 0;
        double                         myWaitStartMilliseconds = 0.0;
        std::vector< Vk_StagingSlice > myPendingStagingSlices{};
    };

    static constexpr VkDeviceSize kStagingRingBytes = 64ull * 1024ull * 1024ull;
    static constexpr VkDeviceSize kUploadChunkBytes = 32ull * 1024ull * 1024ull;

    mutable UploadBatchState      myUploadBatch{};
    mutable Vk_StagingRing        myStagingRing{};
    mutable Vk_SubmissionTimeline myUploadTimeline{};
    mutable Vk_UploadStats        myUploadStats{};

    VkCommandBuffer BeginSingleTimeCommands( VkCommandPool aCommandPool, bool aDeferToBatch ) const;
    uint64_t        EndSingleTimeCommands( VkCommandBuffer aCommandBuffer, VkCommandPool aCommandPool, VkQueue aQueue, bool aDeferToBatch ) const;
    uint64_t        SubmitAndWaitForUpload( VkQueue aQueue, const VkSubmitInfo& aSubmitInfo ) const;
    void            FlushUploadBatchChunk() const;
    static bool     HasStencilComponent( VkFormat aFormat );
};
