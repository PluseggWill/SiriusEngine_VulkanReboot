#pragma once

#include "Rhi_Enums.h"
#include "Rhi_Handles.h"
#include "Rhi_Instance.h"
#include "Rhi_Query.h"
#include "Rhi_Queue.h"
#include "Rhi_Storage.h"
#include "Rhi_SwapChain.h"
#include "Rhi_Types.h"

#include <cstddef>
#include <cstdint>

// Module: Rhi_Device — RHI v2 Fast-PImpl logical device + transitional legacy Rhi:: factory (zero vulkan.h).

struct Rhi_DeviceCapabilities {
    uint32_t myLoaderApiVersion                = 0;
    uint32_t myRequestedInstanceApiVersion     = 0;
    uint32_t myDeviceApiVersion                = 0;
    uint32_t myDriverVersion                   = 0;
    uint32_t myVendorId                        = 0;
    uint32_t myDeviceId                        = 0;
    uint32_t myGraphicsTimestampValidBits      = 0;
    float    myTimestampPeriodNanoseconds      = 0.0f;
    uint32_t myMaxPushConstantsSize            = 128;
    uint64_t myMinUniformBufferOffsetAlignment = 256;
    float    myMaxSamplerAnisotropy            = 1.0f;
    uint32_t myMaxBindlessSampledImages        = 0;

    bool myTimestampQueries          = false;
    bool myDescriptorIndexing        = false;
    bool myBufferDeviceAddress       = false;
    bool myPushDescriptor            = false;
    bool myDrawIndirectCount         = false;
    bool myMultiDrawIndirect         = false;
    bool myDrawIndirectFirstInstance = false;
    bool myDedicatedComputeQueue     = false;
    bool myDedicatedCopyQueue        = false;
};

struct Rhi_DeviceDesc {
    uint32_t           myAdapterIndex              = UINT32_MAX;  // UINT32_MAX = auto-select best Vulkan 1.4 adapter.
    void*              myNativeSurface             = nullptr;     // Optional opaque VkSurfaceKHR for WSI present.
    bool               myRequireSwapChain          = false;
    bool               myEnableBindless            = true;
    const char* const* myExtraDeviceExtensions     = nullptr;
    uint32_t           myExtraDeviceExtensionCount = 0;
    const char*        myDebugName                 = nullptr;
};

struct Rhi_Device {
    static constexpr size_t kStorageSize  = 512;
    static constexpr size_t kStorageAlign = 8;

    // Transitional legacy handle for RenderCore/Vk_RhiBackend (removed in Phase E).
    void* myImpl = nullptr;

    Rhi_Device() = default;
    ~Rhi_Device();

    Rhi_Device( const Rhi_Device& )            = delete;
    Rhi_Device& operator=( const Rhi_Device& ) = delete;
    Rhi_Device( Rhi_Device&& aOther ) noexcept;
    Rhi_Device& operator=( Rhi_Device&& aOther ) noexcept;

    [[nodiscard]] bool Init( const Rhi_Instance& aInstance, const Rhi_DeviceDesc& aDesc );
    void               Shutdown();

    [[nodiscard]] bool IsV2Valid() const noexcept {
        return myStorage.IsValid();
    }

    [[nodiscard]] explicit operator bool() const noexcept {
        return myStorage.IsValid() || myImpl != nullptr;
    }

    [[nodiscard]] const Rhi_DeviceCapabilities& GetCapabilities() const;
    [[nodiscard]] Rhi_Queue&                    GetQueue( Rhi_QueueType aType );
    [[nodiscard]] const Rhi_Queue&              GetQueue( Rhi_QueueType aType ) const;
    [[nodiscard]] bool                          HasDedicatedQueue( Rhi_QueueType aType ) const;

    [[nodiscard]] Rhi_TimelineFence CreateTimelineFence( uint64_t aInitialValue = 0, const char* aDebugName = nullptr ) const;
    [[nodiscard]] Rhi_QueryPool     CreateQueryPool( const Rhi_QueryPoolDesc& aDesc ) const;
    [[nodiscard]] Rhi_SwapChain     CreateSwapChain( const Rhi_SwapChainDesc& aDesc ) const;

    [[nodiscard]] bool WaitIdle() const;
    void               SetDebugName( const char* aName );

    Rhi_OpaqueStorage< kStorageSize, kStorageAlign >& Storage() noexcept {
        return myStorage;
    }
    const Rhi_OpaqueStorage< kStorageSize, kStorageAlign >& Storage() const noexcept {
        return myStorage;
    }

private:
    Rhi_OpaqueStorage< kStorageSize, kStorageAlign > myStorage;
};

namespace Rhi {

// Headless Vulkan instance for tests/probes (no logical device / no WSI).
[[nodiscard]] Rhi_Device DeviceCreateHeadless( bool aEnableValidationLayers );

void DeviceDestroy( Rhi_Device& aDevice );

[[nodiscard]] bool DeviceIsValid( const Rhi_Device& aDevice );

// True when a logical device is available (wrap path or future full create).
[[nodiscard]] bool DeviceHasLogicalDevice( const Rhi_Device& aDevice );

[[nodiscard]] bool DeviceSupportsDrawIndexedIndirectCount( const Rhi_Device& aDevice );

[[nodiscard]] Rhi_CommandList DeviceCreateCommandList( Rhi_Device& aDevice );

void CommandListDestroy( Rhi_CommandList& aList );

// --- Resource factory (requires logical device; returns empty if unavailable) ---

struct BufferDesc {
    uint64_t        mySizeBytes = 0;
    Rhi_BufferUsage myUsage     = Rhi_BufferUsage::Uniform;
    Rhi_MemoryUsage myMemory    = Rhi_MemoryUsage::CpuToGpu;
};

[[nodiscard]] Rhi_Buffer DeviceCreateBuffer( Rhi_Device& aDevice, const BufferDesc& aDesc );
void                     DeviceDestroyBuffer( Rhi_Device& aDevice, Rhi_Buffer& aBuffer );

struct TextureDesc {
    uint32_t        myWidth       = 1;
    uint32_t        myHeight      = 1;
    uint32_t        myMipLevels   = 1;
    uint32_t        myArrayLayers = 1;
    Rhi_Format      myFormat      = Rhi_Format::RGBA8_Unorm;
    Rhi_ImageUsage  myUsage       = Rhi_ImageUsage::Sampled;
    Rhi_MemoryUsage myMemory      = Rhi_MemoryUsage::GpuOnly;
};

[[nodiscard]] Rhi_Texture DeviceCreateTexture( Rhi_Device& aDevice, const TextureDesc& aDesc );
void                      DeviceDestroyTexture( Rhi_Device& aDevice, Rhi_Texture& aTexture );

// Immediate whole-texture transition for initialization/setup paths (all mips/layers).
// Pass Auto for oldLayout to use backend-tracked state; pass Undefined only when
// intentionally discarding prior contents.
void DeviceTransitionTextureLayout( Rhi_Device& aDevice, Rhi_Texture aTexture, Rhi_ImageLayout aOldLayout, Rhi_ImageLayout aNewLayout );

// Initial staging upload for a tightly packed 2D texture; leaves it in ShaderReadOnly.
// The dimensions and byte count must exactly match a single-mip, single-layer
// texture created with TransferDst usage. This is intentionally not a general
// texture streaming/update API.
[[nodiscard]] bool DeviceUploadTexture2D( Rhi_Device& aDevice, Rhi_Texture aTexture, const void* aPixels, size_t aByteCount, uint32_t aWidth, uint32_t aHeight );

[[nodiscard]] Rhi_ShaderModule DeviceCreateShaderModule( Rhi_Device& aDevice, const void* aSpirvCode, size_t aSpirvBytes );
void                           DeviceDestroyShaderModule( Rhi_Device& aDevice, Rhi_ShaderModule& aModule );

// --- Samplers / descriptors / compute pipelines (requires logical device) ---

struct SamplerDesc {
    Rhi_Filter      myMagFilter     = Rhi_Filter::Nearest;
    Rhi_Filter      myMinFilter     = Rhi_Filter::Nearest;
    Rhi_MipmapMode  myMipmapMode    = Rhi_MipmapMode::Nearest;
    Rhi_AddressMode myAddressU      = Rhi_AddressMode::ClampToEdge;
    Rhi_AddressMode myAddressV      = Rhi_AddressMode::ClampToEdge;
    Rhi_AddressMode myAddressW      = Rhi_AddressMode::ClampToEdge;
    float           myMaxLod        = 1000.0f;
    bool            myCompareEnable = false;
    Rhi_CompareOp   myCompareOp     = Rhi_CompareOp::GreaterOrEqual;
};

[[nodiscard]] Rhi_Sampler DeviceCreateSampler( Rhi_Device& aDevice, const SamplerDesc& aDesc );
void                      DeviceDestroySampler( Rhi_Device& aDevice, Rhi_Sampler& aSampler );

struct DescriptorSetLayoutBinding {
    uint32_t           myBinding = 0;
    Rhi_DescriptorType myType    = Rhi_DescriptorType::CombinedImageSampler;
    uint32_t           myCount   = 1;
    Rhi_ShaderStage    myStages  = Rhi_ShaderStage::Compute;
};

struct DescriptorSetLayoutDesc {
    const DescriptorSetLayoutBinding* myBindings     = nullptr;
    uint32_t                          myBindingCount = 0;
};

[[nodiscard]] Rhi_DescriptorSetLayout DeviceCreateDescriptorSetLayout( Rhi_Device& aDevice, const DescriptorSetLayoutDesc& aDesc );
void                                  DeviceDestroyDescriptorSetLayout( Rhi_Device& aDevice, Rhi_DescriptorSetLayout& aLayout );

struct DescriptorPoolSize {
    Rhi_DescriptorType myType  = Rhi_DescriptorType::CombinedImageSampler;
    uint32_t           myCount = 0;
};

struct DescriptorPoolDesc {
    uint32_t                  myMaxSets       = 0;
    const DescriptorPoolSize* myPoolSizes     = nullptr;
    uint32_t                  myPoolSizeCount = 0;
};

[[nodiscard]] Rhi_DescriptorPool DeviceCreateDescriptorPool( Rhi_Device& aDevice, const DescriptorPoolDesc& aDesc );
void                             DeviceDestroyDescriptorPool( Rhi_Device& aDevice, Rhi_DescriptorPool& aPool );

// Allocated sets are freed when the pool is destroyed.
[[nodiscard]] Rhi_DescriptorSet DeviceAllocateDescriptorSet( Rhi_Device& aDevice, Rhi_DescriptorPool aPool, Rhi_DescriptorSetLayout aLayout );

// Drops a set's handle mapping (allocated or adopted). Set storage is owned by its pool
// (allocated) or by an external owner (adopted) — this never frees the set itself.
void DeviceDestroyDescriptorSet( Rhi_Device& aDevice, Rhi_DescriptorSet& aSet );

struct PushConstantRangeDesc {
    Rhi_ShaderStage myStages      = Rhi_ShaderStage::Compute;
    uint32_t        myOffsetBytes = 0;
    uint32_t        mySizeBytes   = 0;
};

struct PipelineLayoutDesc {
    const Rhi_DescriptorSetLayout* mySetLayouts     = nullptr;
    uint32_t                       mySetLayoutCount = 0;
    const PushConstantRangeDesc*   myPushRanges     = nullptr;
    uint32_t                       myPushRangeCount = 0;
};

[[nodiscard]] Rhi_PipelineLayout DeviceCreatePipelineLayout( Rhi_Device& aDevice, const PipelineLayoutDesc& aDesc );
void                             DeviceDestroyPipelineLayout( Rhi_Device& aDevice, Rhi_PipelineLayout& aLayout );

struct ComputePipelineDesc {
    Rhi_ShaderModule   myShader{};
    Rhi_PipelineLayout myLayout{};
    const char*        myEntry = "main";
};

[[nodiscard]] Rhi_Pipeline DeviceCreateComputePipeline( Rhi_Device& aDevice, const ComputePipelineDesc& aDesc );
void                       DeviceDestroyPipeline( Rhi_Device& aDevice, Rhi_Pipeline& aPipeline );

// --- Graphics create (RP / FB / graphics PSO) ---

struct AttachmentDesc {
    Rhi_Format            myFormat        = Rhi_Format::RGBA8_Unorm;
    Rhi_AttachmentLoadOp  myLoadOp        = Rhi_AttachmentLoadOp::Clear;
    Rhi_AttachmentStoreOp myStoreOp       = Rhi_AttachmentStoreOp::Store;
    Rhi_ImageLayout       myInitialLayout = Rhi_ImageLayout::Undefined;
    Rhi_ImageLayout       myFinalLayout   = Rhi_ImageLayout::ColorAttachment;
    uint32_t              mySampleCount   = 1;
};

struct RenderPassDesc {
    const AttachmentDesc* myAttachments                 = nullptr;
    uint32_t              myAttachmentCount             = 0;
    const uint32_t*       myColorAttachmentIndices      = nullptr;
    uint32_t              myColorAttachmentCount        = 0;
    bool                  myHasDepthStencil             = false;
    uint32_t              myDepthStencilAttachmentIndex = 0;
};

[[nodiscard]] Rhi_RenderPass DeviceCreateRenderPass( Rhi_Device& aDevice, const RenderPassDesc& aDesc );
void                         DeviceDestroyRenderPass( Rhi_Device& aDevice, Rhi_RenderPass& aRenderPass );

struct FramebufferDesc {
    Rhi_RenderPass     myRenderPass{};
    const Rhi_Texture* myAttachments     = nullptr;
    uint32_t           myAttachmentCount = 0;
    uint32_t           myWidth           = 0;
    uint32_t           myHeight          = 0;
};

[[nodiscard]] Rhi_Framebuffer DeviceCreateFramebuffer( Rhi_Device& aDevice, const FramebufferDesc& aDesc );
void                          DeviceDestroyFramebuffer( Rhi_Device& aDevice, Rhi_Framebuffer& aFramebuffer );

struct GraphicsPipelineDesc {
    Rhi_ShaderModule      myVertexShader{};
    Rhi_ShaderModule      myFragmentShader{};
    Rhi_PipelineLayout    myLayout{};
    Rhi_RenderPass        myRenderPass{};
    uint32_t              mySubpass                = 0;
    uint32_t              myColorAttachmentCount   = 1;
    uint32_t              mySampleCount            = 1;
    Rhi_CullMode          myCullMode               = Rhi_CullMode::None;
    Rhi_PrimitiveTopology myTopology               = Rhi_PrimitiveTopology::TriangleList;
    bool                  myDepthTestEnable        = false;
    bool                  myDepthWriteEnable       = false;
    Rhi_CompareOp         myDepthCompareOp         = Rhi_CompareOp::LessOrEqual;
    bool                  myBlendEnable            = false;
    bool                  myDynamicViewportScissor = true;
    bool                  myDynamicDepthBias       = false;

    struct VertexBindingDesc {
        uint32_t myBinding     = 0;
        uint32_t myStrideBytes = 0;
    };

    struct VertexAttributeDesc {
        uint32_t         myLocation    = 0;
        uint32_t         myBinding     = 0;
        Rhi_VertexFormat myFormat      = Rhi_VertexFormat::Undefined;
        uint32_t         myOffsetBytes = 0;
    };

    struct VertexInputDesc {
        const VertexBindingDesc*   myBindings       = nullptr;
        uint32_t                   myBindingCount   = 0;
        const VertexAttributeDesc* myAttributes     = nullptr;
        uint32_t                   myAttributeCount = 0;
    };

    VertexInputDesc myVertexInput{};
};

[[nodiscard]] Rhi_Pipeline DeviceCreateGraphicsPipeline( Rhi_Device& aDevice, const GraphicsPipelineDesc& aDesc );

// Single-mip view of an existing texture (owns the view; does not own the image).
[[nodiscard]] Rhi_Texture DeviceCreateTextureMipView( Rhi_Device& aDevice, Rhi_Texture aParent, uint32_t aBaseMip );

// Single array layer (2D) view for layered attachments (e.g. CSM cascade framebuffer).
[[nodiscard]] Rhi_Texture DeviceCreateTextureArrayLayerView( Rhi_Device& aDevice, Rhi_Texture aParent, uint32_t aArrayLayer );

struct DescriptorImageWrite {
    Rhi_DescriptorSet  mySet{};
    uint32_t           myBinding = 0;
    Rhi_DescriptorType myType    = Rhi_DescriptorType::CombinedImageSampler;
    Rhi_Sampler        mySampler{};
    Rhi_Texture        myTexture{};
    Rhi_ImageLayout    myLayout = Rhi_ImageLayout::General;
};

void DeviceUpdateDescriptorImages( Rhi_Device& aDevice, const DescriptorImageWrite* aWrites, uint32_t aWriteCount );

struct DescriptorBufferWrite {
    Rhi_DescriptorSet  mySet{};
    uint32_t           myBinding = 0;
    Rhi_DescriptorType myType    = Rhi_DescriptorType::StorageBuffer;
    Rhi_Buffer         myBuffer{};
    uint64_t           myOffsetBytes = 0;
    uint64_t           myRangeBytes  = 0;  // 0 = VK_WHOLE_SIZE
};

void DeviceUpdateDescriptorBuffers( Rhi_Device& aDevice, const DescriptorBufferWrite* aWrites, uint32_t aWriteCount );

[[nodiscard]] void* DeviceMapBuffer( Rhi_Device& aDevice, Rhi_Buffer aBuffer );
void                DeviceUnmapBuffer( Rhi_Device& aDevice, Rhi_Buffer aBuffer );

}  // namespace Rhi
