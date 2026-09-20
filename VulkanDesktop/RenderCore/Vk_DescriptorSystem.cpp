#include "Vk_DescriptorSystem.h"

#include "Vk_DescriptorPolicy.h"
#include "Vk_Enum.h"
#include "Vk_Initializer.h"
#include "Vk_Renderer.h"
#include "Vk_ResourceContext.h"
#include "Vk_RhiBackend.h"
#include "Vk_ShaderEffectMeta.h"

#include "../Gfx/Gfx_RenderView.h"
#include "../Gfx/Lighting/Gfx_LightingGlobals.h"
#include "../Util/Util_EngineConfig.h"
#include "../Util/Util_Logger.h"

#include <array>
#include <cmath>
#include <cstring>

namespace {

constexpr VkFormat kBindlessDefaultTextureFormat = VK_FORMAT_R8G8B8A8_SRGB;

uint32_t WithPoolHeadroom( uint32_t aCount ) {
    return static_cast< uint32_t >( std::ceil( static_cast< float >( aCount ) * 1.2f ) ) + 4;
}

struct DescriptorPoolPlan {
    std::array< VkDescriptorPoolSize, 4 > myPoolSizes{};
    uint32_t                              myMaxSets = 0;
};

DescriptorPoolPlan ComputeFrameDescriptorPoolPlan( const Vk_Renderer& aCore ) {
    const size_t materialCount = aCore.mySceneGpuCtx.myResourceTables.GetMaterialCount();
    const size_t textureCount  = aCore.mySceneGpuCtx.myResourceTables.GetTextureCount();

    if ( materialCount > VkDescriptorPolicy::kMaxSceneMaterials ) {
        throw std::runtime_error( "scene material count " + std::to_string( materialCount ) + " exceeds policy max "
                                  + std::to_string( VkDescriptorPolicy::kMaxSceneMaterials ) );
    }
    if ( textureCount > VkDescriptorPolicy::kMaxSceneTextures ) {
        throw std::runtime_error( "scene texture count " + std::to_string( textureCount ) + " exceeds policy max " + std::to_string( VkDescriptorPolicy::kMaxSceneTextures ) );
    }

    const uint32_t frameSets  = static_cast< uint32_t >( MAX_FRAMES_IN_FLIGHT ) * kGfxMaxRenderViews;
    const uint32_t objectSets = static_cast< uint32_t >( MAX_FRAMES_IN_FLIGHT );
    const uint32_t baseSets   = frameSets + objectSets;

    const uint32_t uniformStatic         = WithPoolHeadroom( frameSets * 3 );
    const uint32_t uniformDynamic        = WithPoolHeadroom( static_cast< uint32_t >( MAX_FRAMES_IN_FLIGHT ) );
    const uint32_t frameLightingSamplers = frameSets * 5;
    const uint32_t combinedSamplers      = WithPoolHeadroom( frameLightingSamplers );

    // One entry per descriptor type (Vulkan sums duplicates, but unique types keep plans readable).
    DescriptorPoolPlan plan{};
    plan.myPoolSizes[ 0 ].type            = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    plan.myPoolSizes[ 0 ].descriptorCount = uniformStatic + 1u;
    plan.myPoolSizes[ 1 ].type            = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    plan.myPoolSizes[ 1 ].descriptorCount = uniformDynamic;
    plan.myPoolSizes[ 2 ].type            = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    plan.myPoolSizes[ 2 ].descriptorCount = combinedSamplers;
    plan.myPoolSizes[ 3 ].type            = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    plan.myPoolSizes[ 3 ].descriptorCount = 1;
    plan.myMaxSets                        = WithPoolHeadroom( baseSets );
    return plan;
}

DescriptorPoolPlan ComputeMaterialDescriptorPoolPlan( const Vk_Renderer& aCore ) {
    const size_t   materialCount = aCore.mySceneGpuCtx.myResourceTables.GetMaterialCount();
    const bool     bindless      = aCore.myRhi.myDeviceCtx.myMaterialPath == Vk_RenderMaterialPath::Bindless;
    const uint32_t materialSets  = bindless ? 1u : static_cast< uint32_t >( materialCount );

    const uint32_t uniformStatic = WithPoolHeadroom( bindless ? 1u : static_cast< uint32_t >( materialCount ) );
    const uint32_t combinedSamplers =
        bindless ? WithPoolHeadroom( VkDescriptorPolicy::kMaxBindlessTextures ) : WithPoolHeadroom( static_cast< uint32_t >( materialCount ) * 5u );
    const uint32_t storageBuffers = WithPoolHeadroom( 1u );

    DescriptorPoolPlan plan{};
    plan.myPoolSizes[ 0 ].type            = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    plan.myPoolSizes[ 0 ].descriptorCount = uniformStatic + 1u;
    plan.myPoolSizes[ 1 ].type            = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    plan.myPoolSizes[ 1 ].descriptorCount = 1;
    plan.myPoolSizes[ 2 ].type            = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    plan.myPoolSizes[ 2 ].descriptorCount = combinedSamplers;
    plan.myPoolSizes[ 3 ].type            = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    plan.myPoolSizes[ 3 ].descriptorCount = storageBuffers;
    plan.myMaxSets                        = WithPoolHeadroom( materialSets );
    return plan;
}

}  // namespace

void Vk_DescriptorSystem::EnsureBindlessDefaultTexture( Vk_Renderer& aCore ) {
    if ( aCore.myRhi.myDeviceCtx.myBindlessDefaultTexture.ImageView() != VK_NULL_HANDLE ) {
        return;
    }
    if ( !aCore.myRhi.myDeviceCtx.myBindlessCaps.myDescriptorIndexingExtension ) {
        return;
    }

    Vk_ResourceContext context{};
    context.Bind( aCore.myRhi.myDeviceCtx.myDevice, aCore.myRhi.myDeviceCtx.myAllocator, aCore.myRhi.myDeviceCtx.myPhysicalDevice, aCore.myRhi.myDeviceCtx.myGraphicsQueue,
                  aCore.myRhi.myDeviceCtx.myTransferQueue, aCore.myRhi.myDeviceCtx.myGraphicsCommandPool, aCore.myRhi.myDeviceCtx.myTransferCommandPool,
                  aCore.myRhi.myDeviceCtx.myQueueFamilyIndices.myGraphicsFamily.value_or( 0 ), aCore.myRhi.myDeviceCtx.myQueueFamilyIndices.myTransferFamily.value_or( 0 ) );

    static constexpr uint8_t      kWhiteRgba[ 4 ] = { 255, 255, 255, 255 };
    static constexpr uint32_t     kWidth          = 1;
    static constexpr uint32_t     kHeight         = 1;
    static constexpr VkDeviceSize kImageSize      = 4;

    Vk_AllocatedBuffer stagingBuffer{};
    context.CreateBuffer( kImageSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VMA_MEMORY_USAGE_CPU_ONLY, stagingBuffer, true );

    void* mapped = nullptr;
    vmaMapMemory( aCore.myRhi.myDeviceCtx.myAllocator, stagingBuffer.myAllocation, &mapped );
    std::memcpy( mapped, kWhiteRgba, sizeof( kWhiteRgba ) );
    vmaUnmapMemory( aCore.myRhi.myDeviceCtx.myAllocator, stagingBuffer.myAllocation );

    const VkExtent3D    extent{ kWidth, kHeight, 1 };
    Vk_TextureResource& texture = aCore.myRhi.myDeviceCtx.myBindlessDefaultTexture;
    context.CreateImage( extent, kBindlessDefaultTextureFormat, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                         VMA_MEMORY_USAGE_GPU_ONLY, 1, VK_SAMPLE_COUNT_1_BIT, texture.AllocImage() );
    context.TransitionImageLayout( texture.Image(), kBindlessDefaultTextureFormat, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1 );
    context.CopyBufferToImage( stagingBuffer.myBuffer, texture.Image(), kWidth, kHeight );
    context.TransitionImageLayout( texture.Image(), kBindlessDefaultTextureFormat, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 1 );
    texture.ImageView() = context.CreateImageView( texture.Image(), kBindlessDefaultTextureFormat, VK_IMAGE_ASPECT_COLOR_BIT, 1 );

    vmaDestroyBuffer( aCore.myRhi.myDeviceCtx.myAllocator, stagingBuffer.myBuffer, stagingBuffer.myAllocation );

    const VmaAllocator  allocator  = aCore.myRhi.myDeviceCtx.myAllocator;
    const VkDevice      device     = aCore.myRhi.myDeviceCtx.myDevice;
    const VkImage       image      = texture.Image();
    const VmaAllocation allocation = texture.Allocation();
    const VkImageView   imageView  = texture.ImageView();
    aCore.myRhi.myDeviceCtx.myDeletionQueue.pushFunction( [ allocator, device, image, allocation, imageView ]() {
        vkDestroyImageView( device, imageView, nullptr );
        vmaDestroyImage( allocator, image, allocation );
    } );

    UtilLogger::Info( "BINDLESS", "Created 1x1 engine default texture for bindless array padding." );
}

void Vk_DescriptorSystem::InitDeviceLayouts( Vk_Renderer& aCore ) {
    EnsureBindlessDefaultTexture( aCore );
    CreateDescriptorSetLayout( aCore );
    if ( aCore.myRhi.myDeviceCtx.myMaterialPath == Vk_RenderMaterialPath::Bindless ) {
        CreateBindlessMaterialSetLayout( aCore );
        CreateBindlessPipelineLayout( aCore );
        // S2 2d: SPIR-V/contract already checked at build; catch hand-written layout drift at runtime on bindless GPUs.
        VkShaderEffectMeta::VerifyLitBindlessReflectionContract( aCore.EngineConfig() );
    }
    LogLayoutContract( aCore );
}

void Vk_DescriptorSystem::LogLayoutContract( const Vk_Renderer& aCore ) {
    const char* materialPath = aCore.myRhi.myDeviceCtx.myMaterialPath == Vk_RenderMaterialPath::Bindless ? "bindless" : "batch";
    const char* set1Summary  = aCore.myRhi.myDeviceCtx.myMaterialPath == Vk_RenderMaterialPath::Bindless
                                   ? "set1=textureArray+materialSSBO (TriangleFrag_Lit_Bindless.frag)"
                                   : "set1=texSampler+MaterialData UBO per materialId (TriangleFrag_Lit.frag)";
    UtilLogger::Info( "DESCRIPTOR", std::string( "layout contract: path=" ) + materialPath + " sets=0,1,2 (frame,material,object) "
                                        + "set0=camera+env+lighting+IBL+shadow (TriangleVertex/TriangleFrag_Lit) set2=Gpu_ObjectData DYNAMIC (TriangleVertex) " + set1Summary
                                        + " rebuild=LoadScene or ReloadMaterialGpuResources; swapchain=RefreshMaterialPipelines only" );
}

void Vk_DescriptorSystem::InitSceneDescriptors( Vk_Renderer& aCore ) {
    CreateTextureSampler( aCore );
    CreateDescriptorPool( aCore );
    CreateDescriptorSets( aCore );
    CreateMaterialDescriptorPool( aCore );

    if ( aCore.myRhi.myDeviceCtx.myMaterialPath == Vk_RenderMaterialPath::Batch ) {
        CreateMaterialDescriptorSets( aCore );
    }
    else {
        CreateBindlessDescriptorResources( aCore );
    }
}

void Vk_DescriptorSystem::CreateDescriptorSetLayout( Vk_Renderer& aCore ) {
    // Lit batch Set 0/1/2 from reflection_lit.json + layout hash cache (S2 phase 2b).
    const LitBatchDescriptorSetLayouts layouts = VkShaderEffectMeta::AcquireLitBatchDescriptorSetLayouts( aCore );
    aCore.mySceneGpuCtx.myGlobalSetLayout      = layouts.myGlobalSetLayout;
    aCore.mySceneGpuCtx.myMaterialSetLayout    = layouts.myMaterialSetLayout;
    aCore.mySceneGpuCtx.myObjectSetLayout      = layouts.myObjectSetLayout;

    if ( aCore.RenderFeatures().myDescriptorLayoutMismatchTest ) {
        VkShaderEffectMeta_RunLitBatchLayoutMismatchValidationTest( aCore.myRhi.myDeviceCtx, aCore.Resources(), aCore.RenderFeatures().myValidationEnabled );
    }
}

// POLICY_BINDLESS M2: hand-written until #18 codegen — must match TriangleFrag_Lit_Bindless.frag + DescriptorContract_LitBindless.json.
void Vk_DescriptorSystem::CreateBindlessMaterialSetLayout( Vk_Renderer& aCore ) {
    VkDescriptorSetLayoutBinding textureArrayBinding{};
    textureArrayBinding.binding         = eVk_BindlessTextureArrayBinding;
    textureArrayBinding.descriptorType  = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    textureArrayBinding.descriptorCount = VkDescriptorPolicy::kMaxBindlessTextures;
    textureArrayBinding.stageFlags      = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutBinding tableBinding =
        VkInit::DescriptorSetLayoutBindingCreateInfo( VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_FRAGMENT_BIT, eVk_BindlessMaterialTableBinding );
    std::array< VkDescriptorSetLayoutBinding, 2 > bindings = { textureArrayBinding, tableBinding };

    VkDescriptorSetLayoutBindingFlagsCreateInfo bindingFlagsInfo{};
    bindingFlagsInfo.sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO;
    VkDescriptorBindingFlags flags[ 2 ] = { VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT, 0 };
    bindingFlagsInfo.bindingCount       = static_cast< uint32_t >( bindings.size() );
    bindingFlagsInfo.pBindingFlags      = flags;

    VkDescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.sType        = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.bindingCount = static_cast< uint32_t >( bindings.size() );
    layoutInfo.pBindings    = bindings.data();
    layoutInfo.pNext        = &bindingFlagsInfo;
    if ( vkCreateDescriptorSetLayout( aCore.myRhi.myDeviceCtx.myDevice, &layoutInfo, nullptr, &aCore.mySceneGpuCtx.myBindlessMaterialSetLayout ) != VK_SUCCESS ) {
        throw std::runtime_error( "failed to create bindless material descriptor set layout!" );
    }

    const VkDevice              device         = aCore.myRhi.myDeviceCtx.myDevice;
    const VkDescriptorSetLayout bindlessLayout = aCore.mySceneGpuCtx.myBindlessMaterialSetLayout;
    aCore.myRhi.myDeviceCtx.myDeletionQueue.pushFunction( [ device, bindlessLayout ]() { vkDestroyDescriptorSetLayout( device, bindlessLayout, nullptr ); } );
}

void Vk_DescriptorSystem::CreateBindlessPipelineLayout( Vk_Renderer& aCore ) {
    const std::array< VkDescriptorSetLayout, 3 > setLayouts = { aCore.mySceneGpuCtx.myGlobalSetLayout, aCore.mySceneGpuCtx.myBindlessMaterialSetLayout,
                                                                aCore.mySceneGpuCtx.myObjectSetLayout };
    VkPipelineLayoutCreateInfo                   layoutInfo = VkInit::Pipeline_LayoutCreateInfo();
    layoutInfo.setLayoutCount                               = static_cast< uint32_t >( setLayouts.size() );
    layoutInfo.pSetLayouts                                  = setLayouts.data();
    if ( vkCreatePipelineLayout( aCore.myRhi.myDeviceCtx.myDevice, &layoutInfo, nullptr, &aCore.mySceneGpuCtx.myBindlessPipelineLayout ) != VK_SUCCESS ) {
        throw std::runtime_error( "failed to create bindless pipeline layout!" );
    }

    const VkDevice         device                 = aCore.myRhi.myDeviceCtx.myDevice;
    const VkPipelineLayout bindlessPipelineLayout = aCore.mySceneGpuCtx.myBindlessPipelineLayout;
    aCore.myRhi.myDeviceCtx.myDeletionQueue.pushFunction( [ device, bindlessPipelineLayout ]() { vkDestroyPipelineLayout( device, bindlessPipelineLayout, nullptr ); } );
}

void Vk_DescriptorSystem::CreateBindlessDescriptorResources( Vk_Renderer& aCore ) {
    const size_t textureCount  = aCore.mySceneGpuCtx.myResourceTables.GetTextureCount();
    const size_t materialCount = aCore.mySceneGpuCtx.myResourceTables.GetMaterialCount();

    const VkImageView paddingView = aCore.myRhi.myDeviceCtx.myBindlessDefaultTexture.ImageView();
    if ( paddingView == VK_NULL_HANDLE ) {
        throw std::runtime_error( "CreateBindlessDescriptorResources: engine 1x1 default texture missing (call EnsureBindlessDefaultTexture at device init)" );
    }

    // Sized array [kMaxBindlessTextures] + PARTIALLY_BOUND on binding 0.
    // Slots [textureCount, max): engine 1x1 default (validation rejects null sampler writes on SDK 1.3.x).
    std::vector< VkDescriptorImageInfo > imageInfos( VkDescriptorPolicy::kMaxBindlessTextures );
    for ( size_t slot = 0; slot < VkDescriptorPolicy::kMaxBindlessTextures; ++slot ) {
        if ( slot < textureCount ) {
            const Vk_TextureResource& texture = aCore.mySceneGpuCtx.myResourceTables.GetTexture( static_cast< uint32_t >( slot ) );
            imageInfos[ slot ].imageLayout    = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            imageInfos[ slot ].imageView      = texture.ImageView();
            imageInfos[ slot ].sampler        = aCore.mySceneGpuCtx.myTextureSampler;
        }
        else {
            imageInfos[ slot ].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            imageInfos[ slot ].imageView   = paddingView;
            imageInfos[ slot ].sampler     = aCore.mySceneGpuCtx.myTextureSampler;
        }
    }

    std::vector< Gpu_MaterialTableEntry > tableEntries( materialCount );
    for ( size_t materialId = 0; materialId < materialCount; ++materialId ) {
        const uint32_t             textureId = aCore.mySceneGpuCtx.myResourceTables.GetTextureIdForMaterial( static_cast< uint32_t >( materialId ) );
        const Vk_MaterialResource& material  = aCore.mySceneGpuCtx.myResourceTables.GetMaterial( static_cast< uint32_t >( materialId ) );
        if ( textureId >= textureCount ) {
            throw std::runtime_error( "bindless material " + std::to_string( materialId ) + " textureId " + std::to_string( textureId ) + " >= textureCount "
                                      + std::to_string( textureCount ) );
        }
        tableEntries[ materialId ].myTextureIndex    = textureId;
        tableEntries[ materialId ].myRoughness       = material.myRoughness;
        tableEntries[ materialId ].myMetallic        = material.myMetallic;
        tableEntries[ materialId ].myAlpha           = material.myAlpha;
        tableEntries[ materialId ].myAlphaMode       = material.myAlphaMode;  // bindless frag mask discard
        tableEntries[ materialId ].myBaseColorFactor = material.myBaseColorFactor;
        tableEntries[ materialId ].myChannels        = material.myChannels;
    }

    const VkDeviceSize tableSize = sizeof( Gpu_MaterialTableEntry ) * materialCount;
    aCore.Resources().CreateBuffer( tableSize, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VMA_MEMORY_USAGE_CPU_TO_GPU, aCore.mySceneGpuCtx.myMaterialTableBuffer, true );
    void* mapped = nullptr;
    vmaMapMemory( aCore.myRhi.myDeviceCtx.myAllocator, aCore.mySceneGpuCtx.myMaterialTableBuffer.myAllocation, &mapped );
    memcpy( mapped, tableEntries.data(), static_cast< size_t >( tableSize ) );
    vmaUnmapMemory( aCore.myRhi.myDeviceCtx.myAllocator, aCore.mySceneGpuCtx.myMaterialTableBuffer.myAllocation );

    VkDescriptorSetAllocateInfo allocInfo{};
    allocInfo.sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.descriptorPool     = aCore.mySceneGpuCtx.myMaterialDescriptorPool;
    allocInfo.descriptorSetCount = 1;
    allocInfo.pSetLayouts        = &aCore.mySceneGpuCtx.myBindlessMaterialSetLayout;
    if ( vkAllocateDescriptorSets( aCore.myRhi.myDeviceCtx.myDevice, &allocInfo, &aCore.mySceneGpuCtx.myBindlessDescriptorSet ) != VK_SUCCESS ) {
        throw std::runtime_error( "failed to allocate bindless descriptor set!" );
    }

    VkDescriptorBufferInfo tableBufferInfo{};
    tableBufferInfo.buffer = aCore.mySceneGpuCtx.myMaterialTableBuffer.myBuffer;
    tableBufferInfo.offset = 0;
    tableBufferInfo.range  = tableSize;

    std::array< VkWriteDescriptorSet, 2 > writes{};
    writes[ 0 ] = VkInit::DescriptorSetWriteCreateInfo( aCore.mySceneGpuCtx.myBindlessDescriptorSet, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, imageInfos.data(),
                                                        eVk_BindlessTextureArrayBinding, static_cast< uint32_t >( VkDescriptorPolicy::kMaxBindlessTextures ) );
    writes[ 1 ] = VkInit::DescriptorSetWriteCreateInfo( aCore.mySceneGpuCtx.myBindlessDescriptorSet, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &tableBufferInfo,
                                                        eVk_BindlessMaterialTableBinding, 1 );
    vkUpdateDescriptorSets( aCore.myRhi.myDeviceCtx.myDevice, static_cast< uint32_t >( writes.size() ), writes.data(), 0, nullptr );

    UtilLogger::Info( "BINDLESS", "bindless set ready: textures=" + std::to_string( textureCount ) + " materials=" + std::to_string( materialCount )
                                      + " tableGeneration=" + std::to_string( aCore.mySceneGpuCtx.myResourceTables.GetMaterialTableGeneration() ) );
}

void Vk_DescriptorSystem::CreateDescriptorPool( Vk_Renderer& aCore ) {
    const DescriptorPoolPlan plan = ComputeFrameDescriptorPoolPlan( aCore );

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.poolSizeCount = static_cast< uint32_t >( plan.myPoolSizes.size() );
    poolInfo.pPoolSizes    = plan.myPoolSizes.data();
    poolInfo.maxSets       = plan.myMaxSets;
    if ( vkCreateDescriptorPool( aCore.myRhi.myDeviceCtx.myDevice, &poolInfo, nullptr, &aCore.mySceneGpuCtx.myDescriptorPool ) != VK_SUCCESS ) {
        throw std::runtime_error( "failed to create descriptor pool!" );
    }

    UtilLogger::Info( "DESCRIPTOR", "frame pool: maxSets=" + std::to_string( plan.myMaxSets )
                                        + " materials=" + std::to_string( aCore.mySceneGpuCtx.myResourceTables.GetMaterialCount() )
                                        + " textures=" + std::to_string( aCore.mySceneGpuCtx.myResourceTables.GetTextureCount() ) );

    const VkDevice         device = aCore.myRhi.myDeviceCtx.myDevice;
    const VkDescriptorPool pool   = aCore.mySceneGpuCtx.myDescriptorPool;
    aCore.GetSceneDeletionQueue().pushFunction( [ device, pool ]() { vkDestroyDescriptorPool( device, pool, nullptr ); } );
}

void Vk_DescriptorSystem::CreateMaterialDescriptorPool( Vk_Renderer& aCore ) {
    const DescriptorPoolPlan plan = ComputeMaterialDescriptorPoolPlan( aCore );

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.poolSizeCount = static_cast< uint32_t >( plan.myPoolSizes.size() );
    poolInfo.pPoolSizes    = plan.myPoolSizes.data();
    poolInfo.maxSets       = plan.myMaxSets;
    if ( vkCreateDescriptorPool( aCore.myRhi.myDeviceCtx.myDevice, &poolInfo, nullptr, &aCore.mySceneGpuCtx.myMaterialDescriptorPool ) != VK_SUCCESS ) {
        throw std::runtime_error( "failed to create material descriptor pool!" );
    }

    UtilLogger::Info( "DESCRIPTOR", "material pool: maxSets=" + std::to_string( plan.myMaxSets )
                                        + " materials=" + std::to_string( aCore.mySceneGpuCtx.myResourceTables.GetMaterialCount() ) );
}

void Vk_DescriptorSystem::DestroyMaterialDescriptorPool( Vk_Renderer& aCore ) {
    if ( aCore.mySceneGpuCtx.myMaterialDescriptorPool != VK_NULL_HANDLE ) {
        vkDestroyDescriptorPool( aCore.myRhi.myDeviceCtx.myDevice, aCore.mySceneGpuCtx.myMaterialDescriptorPool, nullptr );
        aCore.mySceneGpuCtx.myMaterialDescriptorPool = VK_NULL_HANDLE;
    }
    aCore.mySceneGpuCtx.myMaterialDescriptorSets.clear();
    aCore.mySceneGpuCtx.myBindlessDescriptorSet = VK_NULL_HANDLE;

    for ( Vk_AllocatedBuffer& buffer : aCore.mySceneGpuCtx.myMaterialParamBuffers ) {
        if ( buffer.myBuffer != VK_NULL_HANDLE ) {
            vmaDestroyBuffer( aCore.myRhi.myDeviceCtx.myAllocator, buffer.myBuffer, buffer.myAllocation );
            buffer = {};
        }
    }
    aCore.mySceneGpuCtx.myMaterialParamBuffers.clear();

    if ( aCore.mySceneGpuCtx.myMaterialTableBuffer.myBuffer != VK_NULL_HANDLE ) {
        vmaDestroyBuffer( aCore.myRhi.myDeviceCtx.myAllocator, aCore.mySceneGpuCtx.myMaterialTableBuffer.myBuffer, aCore.mySceneGpuCtx.myMaterialTableBuffer.myAllocation );
        aCore.mySceneGpuCtx.myMaterialTableBuffer = {};
    }
}

void Vk_DescriptorSystem::RecreateMaterialDescriptors( Vk_Renderer& aCore, Vk_DeletionQueue&& someRetiredResources ) {
    // Detach the old Set 1 allocation as one lifetime unit. Destroy descriptor
    // sets/pool before their buffers and textures when the GPU reaches the
    // submission value captured by RetireGpuResources.
    const VkDevice                    device     = aCore.myRhi.myDeviceCtx.myDevice;
    const VmaAllocator                allocator  = aCore.myRhi.myDeviceCtx.myAllocator;
    const VkDescriptorPool            oldPool    = aCore.mySceneGpuCtx.myMaterialDescriptorPool;
    std::vector< Vk_AllocatedBuffer > oldBuffers = std::move( aCore.mySceneGpuCtx.myMaterialParamBuffers );
    const Vk_AllocatedBuffer          oldTable   = aCore.mySceneGpuCtx.myMaterialTableBuffer;

    aCore.mySceneGpuCtx.myMaterialDescriptorPool = VK_NULL_HANDLE;
    aCore.mySceneGpuCtx.myMaterialDescriptorSets.clear();
    aCore.mySceneGpuCtx.myBindlessDescriptorSet = VK_NULL_HANDLE;
    aCore.mySceneGpuCtx.myMaterialParamBuffers.clear();
    aCore.mySceneGpuCtx.myMaterialTableBuffer = {};

    someRetiredResources.pushFunction( [ device, allocator, oldPool, oldBuffers = std::move( oldBuffers ), oldTable ]() mutable {
        if ( oldPool != VK_NULL_HANDLE ) {
            vkDestroyDescriptorPool( device, oldPool, nullptr );
        }
        for ( Vk_AllocatedBuffer& buffer : oldBuffers ) {
            if ( buffer.myBuffer != VK_NULL_HANDLE ) {
                vmaDestroyBuffer( allocator, buffer.myBuffer, buffer.myAllocation );
            }
        }
        if ( oldTable.myBuffer != VK_NULL_HANDLE ) {
            vmaDestroyBuffer( allocator, oldTable.myBuffer, oldTable.myAllocation );
        }
    } );
    aCore.RetireGpuResources( std::move( someRetiredResources ) );

    CreateMaterialDescriptorPool( aCore );
    if ( aCore.myRhi.myDeviceCtx.myMaterialPath == Vk_RenderMaterialPath::Batch ) {
        CreateMaterialDescriptorSets( aCore );
    }
    else {
        CreateBindlessDescriptorResources( aCore );
    }
    UtilLogger::Info( "DESCRIPTOR", "material Set 1 recreated (hot reload); mesh GPU buffers unchanged" );
}

void Vk_DescriptorSystem::CreateTextureSampler( Vk_Renderer& aCore ) {
    VkSamplerCreateInfo samplerInfo{};
    samplerInfo.sType            = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    samplerInfo.magFilter        = VK_FILTER_LINEAR;
    samplerInfo.minFilter        = VK_FILTER_LINEAR;
    samplerInfo.addressModeU     = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.addressModeV     = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.addressModeW     = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.anisotropyEnable = VK_TRUE;
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties( aCore.myRhi.myDeviceCtx.myPhysicalDevice, &properties );
    samplerInfo.maxAnisotropy           = properties.limits.maxSamplerAnisotropy;
    samplerInfo.borderColor             = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
    samplerInfo.unnormalizedCoordinates = VK_FALSE;
    samplerInfo.compareEnable           = VK_FALSE;
    samplerInfo.compareOp               = VK_COMPARE_OP_ALWAYS;
    samplerInfo.mipmapMode              = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    samplerInfo.maxLod                  = static_cast< float >( aCore.mySceneGpuCtx.myTextureImageMipLevels );
    if ( vkCreateSampler( aCore.myRhi.myDeviceCtx.myDevice, &samplerInfo, nullptr, &aCore.mySceneGpuCtx.myTextureSampler ) != VK_SUCCESS ) {
        throw std::runtime_error( "failed to create texture sampler!" );
    }

    const VkDevice  device  = aCore.myRhi.myDeviceCtx.myDevice;
    const VkSampler sampler = aCore.mySceneGpuCtx.myTextureSampler;
    aCore.GetSceneDeletionQueue().pushFunction( [ device, sampler ]() { vkDestroySampler( device, sampler, nullptr ); } );
}

void Vk_DescriptorSystem::CreateDescriptorSets( Vk_Renderer& aCore ) {
    if ( !aCore.myPasses.myIblResourcesState.myInitialized || !aCore.myPasses.myShadowMapState.myInitialized ) {
        throw std::runtime_error( "CreateDescriptorSets requires IBL and shadow map resources (InitRenderDevice order)" );
    }

    VkDescriptorImageInfo shadowInfo{};
    shadowInfo.sampler     = RhiVulkan::SamplerGetVk( aCore.myGfxRhiDevice, aCore.myPasses.myShadowMapState.myGfx.myCompareSampler );
    shadowInfo.imageView   = RhiVulkan::TextureGetVkView( aCore.myGfxRhiDevice, aCore.myPasses.myShadowMapState.myGfx.myDepth );
    shadowInfo.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

    VkDescriptorImageInfo irradianceInfo{};
    irradianceInfo.sampler     = aCore.myPasses.myIblResourcesState.myCubemapSampler;
    irradianceInfo.imageView   = aCore.myPasses.myIblResourcesState.myIrradiance.ImageView();
    irradianceInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    VkDescriptorImageInfo prefilterInfo{};
    prefilterInfo.sampler     = aCore.myPasses.myIblResourcesState.myCubemapSampler;
    prefilterInfo.imageView   = aCore.myPasses.myIblResourcesState.myPrefilter.ImageView();
    prefilterInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    VkDescriptorImageInfo brdfLutInfo{};
    brdfLutInfo.sampler     = aCore.myPasses.myIblResourcesState.myBrdfLutSampler;
    brdfLutInfo.imageView   = aCore.myPasses.myIblResourcesState.myBrdfLut.ImageView();
    brdfLutInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    VkDescriptorImageInfo skyInfo{};
    skyInfo.sampler     = aCore.myPasses.myIblResourcesState.myCubemapSampler;
    skyInfo.imageView   = aCore.myPasses.myIblResourcesState.mySky.ImageView();
    skyInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    // 1×1 white fallback for aoMap binding (forward path; deferred path binds the actual AO texture at runtime).
    VkDescriptorImageInfo aoInfo{};
    {
        Vk_TextureResource& tex = aCore.mySceneGpuCtx.myAoFallbackWhite;
        aCore.Resources().CreateImage( VkExtent2D{ 1, 1 }, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                       VMA_MEMORY_USAGE_GPU_ONLY, 1, VK_SAMPLE_COUNT_1_BIT, tex.AllocImage() );
        tex.ImageView() = aCore.Resources().CreateImageView( tex.Image(), VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_ASPECT_COLOR_BIT );

        // Upload a single white pixel.
        const uint8_t      white[ 4 ] = { 255, 255, 255, 255 };
        Vk_AllocatedBuffer staging{};
        aCore.Resources().CreateBuffer( 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VMA_MEMORY_USAGE_CPU_ONLY, staging, true );
        void* mapped = nullptr;
        vmaMapMemory( aCore.myRhi.myDeviceCtx.myAllocator, staging.myAllocation, &mapped );
        memcpy( mapped, white, 4 );
        vmaUnmapMemory( aCore.myRhi.myDeviceCtx.myAllocator, staging.myAllocation );

        const Vk_ResourceContext& rc = aCore.Resources();
        rc.TransitionImageLayout( tex.Image(), VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1 );
        rc.CopyBufferToImage( staging.myBuffer, tex.Image(), 1, 1 );
        rc.TransitionImageLayout( tex.Image(), VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 1 );

        vmaDestroyBuffer( aCore.myRhi.myDeviceCtx.myAllocator, staging.myBuffer, staging.myAllocation );
        aoInfo.sampler     = aCore.mySceneGpuCtx.myTextureSampler;
        aoInfo.imageView   = tex.ImageView();
        aoInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        // Register for scene GPU teardown.
        const VkDevice      dev      = aCore.myRhi.myDeviceCtx.myDevice;
        const VmaAllocator  alloc    = aCore.myRhi.myDeviceCtx.myAllocator;
        const VkImage       img      = tex.Image();
        const VmaAllocation vmaAlloc = tex.Allocation();
        const VkImageView   view     = tex.ImageView();
        aCore.mySceneGpuCtx.mySceneDeletionQueue.pushFunction( [ dev, alloc, img, vmaAlloc, view ]() {
            if ( view != VK_NULL_HANDLE )
                vkDestroyImageView( dev, view, nullptr );
            if ( img != VK_NULL_HANDLE )
                vmaDestroyImage( alloc, img, vmaAlloc );
        } );
    }

    for ( size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++ ) {
        VkDescriptorBufferInfo envBufferInfo{};
        envBufferInfo.buffer = aCore.myEnvDataBuffer.myBuffer;
        envBufferInfo.offset = aCore.Rhi().PadUniformBufferSize( sizeof( Gpu_EnvironmentData ) ) * i;
        envBufferInfo.range  = sizeof( Gpu_EnvironmentData );

        VkDescriptorBufferInfo lightingBufferInfo{};
        lightingBufferInfo.buffer = aCore.myLightingGlobalsBuffer.myBuffer;
        lightingBufferInfo.offset = aCore.Rhi().PadUniformBufferSize( sizeof( Gpu_LightingGlobals ) ) * i;
        lightingBufferInfo.range  = sizeof( Gpu_LightingGlobals );

        for ( uint32_t viewIndex = 0; viewIndex < kGfxMaxRenderViews; ++viewIndex ) {
            VkDescriptorSetAllocateInfo allocInfo{};
            allocInfo.sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
            allocInfo.descriptorPool     = aCore.mySceneGpuCtx.myDescriptorPool;
            allocInfo.descriptorSetCount = 1;
            allocInfo.pSetLayouts        = &aCore.mySceneGpuCtx.myGlobalSetLayout;
            if ( vkAllocateDescriptorSets( aCore.myRhi.myDeviceCtx.myDevice, &allocInfo, &aCore.myFrameCtx.myFrameDatas[ i ].myGlobalDescriptors[ viewIndex ] )
                 != VK_SUCCESS ) {
                throw std::runtime_error( "failed to allocate descriptor sets!" );
            }

            VkDescriptorBufferInfo camBufferInfo{};
            camBufferInfo.buffer = aCore.myFrameCtx.myFrameDatas[ i ].myCameraBuffer.myBuffer;
            camBufferInfo.offset = aCore.Rhi().PadUniformBufferSize( sizeof( Gpu_CameraData ) ) * viewIndex;
            camBufferInfo.range  = sizeof( Gpu_CameraData );

            const VkDescriptorSet                                     globalSet        = aCore.myFrameCtx.myFrameDatas[ i ].myGlobalDescriptors[ viewIndex ];
            std::array< VkWriteDescriptorSet, eVk_FrameBindingCount > descriptorWrites = {
                VkInit::DescriptorSetWriteCreateInfo( globalSet, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &camBufferInfo, eVk_CameraBinding, 1 ),
                VkInit::DescriptorSetWriteCreateInfo( globalSet, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &envBufferInfo, eVk_EnvBinding, 1 ),
                VkInit::DescriptorSetWriteCreateInfo( globalSet, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &lightingBufferInfo, eVk_LightingGlobalsBinding, 1 ),
                VkInit::DescriptorSetWriteCreateInfo( globalSet, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &shadowInfo, eVk_ShadowMapBinding, 1 ),
                VkInit::DescriptorSetWriteCreateInfo( globalSet, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &irradianceInfo, eVk_IrradianceMapBinding, 1 ),
                VkInit::DescriptorSetWriteCreateInfo( globalSet, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &prefilterInfo, eVk_PrefilterMapBinding, 1 ),
                VkInit::DescriptorSetWriteCreateInfo( globalSet, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &brdfLutInfo, eVk_BrdfLutBinding, 1 ),
                VkInit::DescriptorSetWriteCreateInfo( globalSet, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &skyInfo, eVk_SkyMapBinding, 1 ),
                VkInit::DescriptorSetWriteCreateInfo( globalSet, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &aoInfo, eVk_AoMapBinding, 1 ),
            };
            vkUpdateDescriptorSets( aCore.myRhi.myDeviceCtx.myDevice, static_cast< uint32_t >( descriptorWrites.size() ), descriptorWrites.data(), 0, nullptr );
        }

        VkDescriptorSetAllocateInfo objectAllocInfo{};
        objectAllocInfo.sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        objectAllocInfo.descriptorPool     = aCore.mySceneGpuCtx.myDescriptorPool;
        objectAllocInfo.descriptorSetCount = 1;
        objectAllocInfo.pSetLayouts        = &aCore.mySceneGpuCtx.myObjectSetLayout;
        if ( vkAllocateDescriptorSets( aCore.myRhi.myDeviceCtx.myDevice, &objectAllocInfo, &aCore.myFrameCtx.myFrameDatas[ i ].myObjectDescriptor ) != VK_SUCCESS ) {
            throw std::runtime_error( "failed to allocate object descriptor sets!" );
        }

        VkDescriptorBufferInfo objectBufferInfo{};
        objectBufferInfo.buffer          = aCore.myFrameCtx.myFrameDatas[ i ].myObjectBuffer.myBuffer;
        objectBufferInfo.offset          = 0;
        objectBufferInfo.range           = sizeof( Gpu_ObjectData );
        VkWriteDescriptorSet objectWrite = VkInit::DescriptorSetWriteCreateInfo( aCore.myFrameCtx.myFrameDatas[ i ].myObjectDescriptor,
                                                                                 VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, &objectBufferInfo, eVk_ObjectModelBinding, 1 );
        vkUpdateDescriptorSets( aCore.myRhi.myDeviceCtx.myDevice, 1, &objectWrite, 0, nullptr );
    }
}

void Vk_DescriptorSystem::CreateMaterialDescriptorSets( Vk_Renderer& aCore ) {
    const size_t materialCount = aCore.mySceneGpuCtx.myResourceTables.GetMaterialCount();
    aCore.mySceneGpuCtx.myMaterialDescriptorSets.assign( materialCount, VK_NULL_HANDLE );
    aCore.mySceneGpuCtx.myMaterialParamBuffers.resize( materialCount );

    std::vector< VkDescriptorSetLayout > layouts( materialCount, aCore.mySceneGpuCtx.myMaterialSetLayout );
    VkDescriptorSetAllocateInfo          allocInfo{};
    allocInfo.sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.descriptorPool     = aCore.mySceneGpuCtx.myMaterialDescriptorPool;
    allocInfo.descriptorSetCount = static_cast< uint32_t >( materialCount );
    allocInfo.pSetLayouts        = layouts.data();
    if ( vkAllocateDescriptorSets( aCore.myRhi.myDeviceCtx.myDevice, &allocInfo, aCore.mySceneGpuCtx.myMaterialDescriptorSets.data() ) != VK_SUCCESS ) {
        throw std::runtime_error( "failed to allocate material descriptor sets!" );
    }

    for ( size_t materialId = 0; materialId < materialCount; ++materialId ) {
        const uint32_t             textureId   = aCore.mySceneGpuCtx.myResourceTables.GetTextureIdForMaterial( static_cast< uint32_t >( materialId ) );
        const Vk_TextureResource&  texture     = aCore.mySceneGpuCtx.myResourceTables.GetTexture( textureId );
        const Vk_MaterialResource& material    = aCore.mySceneGpuCtx.myResourceTables.GetMaterial( static_cast< uint32_t >( materialId ) );
        Vk_AllocatedBuffer&        paramBuffer = aCore.mySceneGpuCtx.myMaterialParamBuffers[ materialId ];
        aCore.Resources().CreateBuffer( sizeof( Gpu_MaterialParams ), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VMA_MEMORY_USAGE_CPU_TO_GPU, paramBuffer, true );

        const Gpu_MaterialParams params = Vk_MaterialResourceToGpuParams( material );
        void*                    mapped = nullptr;
        vmaMapMemory( aCore.myRhi.myDeviceCtx.myAllocator, paramBuffer.myAllocation, &mapped );
        memcpy( mapped, &params, sizeof( params ) );
        vmaUnmapMemory( aCore.myRhi.myDeviceCtx.myAllocator, paramBuffer.myAllocation );

        VkDescriptorImageInfo imageInfo{};
        imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        imageInfo.imageView   = texture.ImageView();
        imageInfo.sampler     = aCore.mySceneGpuCtx.myTextureSampler;
        VkDescriptorBufferInfo paramInfo{};
        paramInfo.buffer = paramBuffer.myBuffer;
        paramInfo.offset = 0;
        paramInfo.range  = sizeof( Gpu_MaterialParams );
        std::array< VkWriteDescriptorSet, 6 > writes{};
        writes[ 0 ] = VkInit::DescriptorSetWriteCreateInfo( aCore.mySceneGpuCtx.myMaterialDescriptorSets[ materialId ], VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &imageInfo,
                                                            eVk_MaterialTextureBinding, 1 );
        writes[ 1 ] = VkInit::DescriptorSetWriteCreateInfo( aCore.mySceneGpuCtx.myMaterialDescriptorSets[ materialId ], VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &paramInfo,
                                                            eVk_MaterialAlphaBinding, 1 );
        std::array< VkDescriptorImageInfo, 4 > channelImages{};
        for ( uint32_t channel = 0; channel < 4; ++channel ) {
            uint32_t id = material.myChannels.myTextureIndices[ channel ];
            if ( id == UINT32_MAX )
                id = textureId;  // shader skips absent channels
            channelImages[ channel ] = { aCore.mySceneGpuCtx.myTextureSampler, aCore.mySceneGpuCtx.myResourceTables.GetTexture( id ).ImageView(),
                                         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
            writes[ channel + 2 ]    = VkInit::DescriptorSetWriteCreateInfo( aCore.mySceneGpuCtx.myMaterialDescriptorSets[ materialId ],
                                                                             VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &channelImages[ channel ], channel + 2, 1 );
        }
        vkUpdateDescriptorSets( aCore.myRhi.myDeviceCtx.myDevice, static_cast< uint32_t >( writes.size() ), writes.data(), 0, nullptr );
    }

    UtilLogger::Info( "DESCRIPTOR", "Material sets allocated: " + std::to_string( materialCount ) );
}
