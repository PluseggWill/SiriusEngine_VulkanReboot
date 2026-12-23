#pragma once

#include "../Rhi/Rhi_Enums.h"

#include <vk_mem_alloc.h>
#include <vulkan/vulkan.h>

#include <cstddef>

// Pure RHI -> Vulkan value translation.
//
// This file deliberately contains no device state and owns no resources. Keeping
// the mechanical enum/flag mapping separate makes Vk_RhiBackend.cpp about the
// interesting parts: lifetime, validation, recording, and resource ownership.
namespace VkRhiConvert {

VkBufferUsageFlags ToVkBufferUsage( Rhi_BufferUsage aUsage );
VkImageUsageFlags  ToVkImageUsage( Rhi_ImageUsage aUsage );
VmaMemoryUsage     ToVmaMemory( Rhi_MemoryUsage aUsage );
size_t             TightTexelSizeBytes( Rhi_Format aFormat );

bool            IsDepthVkFormat( VkFormat aFormat );
VkFormat        ToVkFormat( Rhi_Format aFormat );
VkFormat        ToVkVertexFormat( Rhi_VertexFormat aFormat );
VkCompareOp     ToVkCompareOp( Rhi_CompareOp aOp );
VkImageLayout   ToVkLayout( Rhi_ImageLayout aLayout );
Rhi_ImageLayout FromVkLayout( VkImageLayout aLayout );

VkPipelineStageFlags ToVkStage( Rhi_PipelineStage aStage );
VkAccessFlags        ToVkAccess( Rhi_Access aAccess );
VkShaderStageFlags   ToVkShaderStages( Rhi_ShaderStage aStages );
VkPipelineBindPoint  ToVkBindPoint( Rhi_PipelineBindPoint aBindPoint );

VkFilter             ToVkFilter( Rhi_Filter aFilter );
VkSamplerMipmapMode  ToVkMipmapMode( Rhi_MipmapMode aMode );
VkSamplerAddressMode ToVkAddressMode( Rhi_AddressMode aMode );
VkDescriptorType     ToVkDescriptorType( Rhi_DescriptorType aType );

VkSampleCountFlagBits ToVkSampleCount( uint32_t aSampleCount );
VkAttachmentLoadOp    ToVkLoadOp( Rhi_AttachmentLoadOp aOp );
VkAttachmentStoreOp   ToVkStoreOp( Rhi_AttachmentStoreOp aOp );
bool                  ToVkPrimitiveTopology( Rhi_PrimitiveTopology aTopology, VkPrimitiveTopology& aOut );
VkCullModeFlags       ToVkCullMode( Rhi_CullMode aMode );

}  // namespace VkRhiConvert
