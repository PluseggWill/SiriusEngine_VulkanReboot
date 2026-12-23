#include "Vk_RhiConversions.h"

#include "../Util/Util_Logger.h"

namespace VkRhiConvert {

VkBufferUsageFlags ToVkBufferUsage( Rhi_BufferUsage aUsage ) {
    VkBufferUsageFlags flags = 0;
    const auto         bits  = static_cast< uint32_t >( aUsage );
    if ( bits & static_cast< uint32_t >( Rhi_BufferUsage::TransferSrc ) )
        flags |= VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_BufferUsage::TransferDst ) )
        flags |= VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_BufferUsage::Uniform ) )
        flags |= VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_BufferUsage::Storage ) )
        flags |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_BufferUsage::Vertex ) )
        flags |= VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_BufferUsage::Index ) )
        flags |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_BufferUsage::Indirect ) )
        flags |= VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
    return flags;
}

VkImageUsageFlags ToVkImageUsage( Rhi_ImageUsage aUsage ) {
    VkImageUsageFlags flags = 0;
    const auto        bits  = static_cast< uint32_t >( aUsage );
    if ( bits & static_cast< uint32_t >( Rhi_ImageUsage::TransferSrc ) )
        flags |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_ImageUsage::TransferDst ) )
        flags |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_ImageUsage::Sampled ) )
        flags |= VK_IMAGE_USAGE_SAMPLED_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_ImageUsage::Storage ) )
        flags |= VK_IMAGE_USAGE_STORAGE_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_ImageUsage::ColorAttachment ) )
        flags |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_ImageUsage::DepthStencilAttachment ) )
        flags |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    return flags;
}

VmaMemoryUsage ToVmaMemory( Rhi_MemoryUsage aUsage ) {
    switch ( aUsage ) {
    case Rhi_MemoryUsage::CpuToGpu:
        return VMA_MEMORY_USAGE_CPU_TO_GPU;
    case Rhi_MemoryUsage::GpuToCpu:
        return VMA_MEMORY_USAGE_GPU_TO_CPU;
    case Rhi_MemoryUsage::GpuOnly:
    default:
        return VMA_MEMORY_USAGE_GPU_ONLY;
    }
}

size_t TightTexelSizeBytes( Rhi_Format aFormat ) {
    switch ( aFormat ) {
    case Rhi_Format::R8_Unorm:
        return 1;
    case Rhi_Format::RG8_Unorm:
    case Rhi_Format::R16_Sfloat:
        return 2;
    case Rhi_Format::R32_Sfloat:
    case Rhi_Format::RG16_Sfloat:
    case Rhi_Format::RGBA8_Unorm:
        return 4;
    case Rhi_Format::RGBA16_Sfloat:
        return 8;
    case Rhi_Format::Undefined:
    case Rhi_Format::D32_Sfloat:
    case Rhi_Format::D32_Sfloat_S8_Uint:
    case Rhi_Format::D24_Unorm_S8_Uint:
    default:
        return 0;
    }
}

bool IsDepthVkFormat( VkFormat aFormat ) {
    return aFormat == VK_FORMAT_D32_SFLOAT || aFormat == VK_FORMAT_D32_SFLOAT_S8_UINT || aFormat == VK_FORMAT_D24_UNORM_S8_UINT;
}

VkFormat ToVkFormat( Rhi_Format aFormat ) {
    switch ( aFormat ) {
    case Rhi_Format::R8_Unorm:
        return VK_FORMAT_R8_UNORM;
    case Rhi_Format::RG8_Unorm:
        return VK_FORMAT_R8G8_UNORM;
    case Rhi_Format::R16_Sfloat:
        return VK_FORMAT_R16_SFLOAT;
    case Rhi_Format::R32_Sfloat:
        return VK_FORMAT_R32_SFLOAT;
    case Rhi_Format::RG16_Sfloat:
        return VK_FORMAT_R16G16_SFLOAT;
    case Rhi_Format::RGBA8_Unorm:
        return VK_FORMAT_R8G8B8A8_UNORM;
    case Rhi_Format::RGBA16_Sfloat:
        return VK_FORMAT_R16G16B16A16_SFLOAT;
    case Rhi_Format::D32_Sfloat:
        return VK_FORMAT_D32_SFLOAT;
    case Rhi_Format::D32_Sfloat_S8_Uint:
        return VK_FORMAT_D32_SFLOAT_S8_UINT;
    case Rhi_Format::D24_Unorm_S8_Uint:
        return VK_FORMAT_D24_UNORM_S8_UINT;
    case Rhi_Format::Undefined:
    default:
        return VK_FORMAT_UNDEFINED;
    }
}

VkFormat ToVkVertexFormat( Rhi_VertexFormat aFormat ) {
    switch ( aFormat ) {
    case Rhi_VertexFormat::R32G32_Sfloat:
        return VK_FORMAT_R32G32_SFLOAT;
    case Rhi_VertexFormat::R32G32B32_Sfloat:
        return VK_FORMAT_R32G32B32_SFLOAT;
    case Rhi_VertexFormat::Undefined:
    default:
        return VK_FORMAT_UNDEFINED;
    }
}

VkCompareOp ToVkCompareOp( Rhi_CompareOp aOp ) {
    switch ( aOp ) {
    case Rhi_CompareOp::Never:
        return VK_COMPARE_OP_NEVER;
    case Rhi_CompareOp::Less:
        return VK_COMPARE_OP_LESS;
    case Rhi_CompareOp::Equal:
        return VK_COMPARE_OP_EQUAL;
    case Rhi_CompareOp::Greater:
        return VK_COMPARE_OP_GREATER;
    case Rhi_CompareOp::NotEqual:
        return VK_COMPARE_OP_NOT_EQUAL;
    case Rhi_CompareOp::GreaterOrEqual:
        return VK_COMPARE_OP_GREATER_OR_EQUAL;
    case Rhi_CompareOp::Always:
        return VK_COMPARE_OP_ALWAYS;
    case Rhi_CompareOp::LessOrEqual:
    default:
        return VK_COMPARE_OP_LESS_OR_EQUAL;
    }
}

VkImageLayout ToVkLayout( Rhi_ImageLayout aLayout ) {
    switch ( aLayout ) {
    case Rhi_ImageLayout::General:
        return VK_IMAGE_LAYOUT_GENERAL;
    case Rhi_ImageLayout::ColorAttachment:
        return VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    case Rhi_ImageLayout::DepthStencilAttachment:
        return VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    case Rhi_ImageLayout::DepthStencilReadOnly:
        return VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    case Rhi_ImageLayout::ShaderReadOnly:
        return VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    case Rhi_ImageLayout::TransferSrc:
        return VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    case Rhi_ImageLayout::TransferDst:
        return VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    case Rhi_ImageLayout::Present:
        return VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    case Rhi_ImageLayout::Auto:
    case Rhi_ImageLayout::Undefined:
    default:
        return VK_IMAGE_LAYOUT_UNDEFINED;
    }
}

Rhi_ImageLayout FromVkLayout( VkImageLayout aLayout ) {
    switch ( aLayout ) {
    case VK_IMAGE_LAYOUT_GENERAL:
        return Rhi_ImageLayout::General;
    case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
        return Rhi_ImageLayout::ColorAttachment;
    case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
        return Rhi_ImageLayout::DepthStencilAttachment;
    case VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:
        return Rhi_ImageLayout::DepthStencilReadOnly;
    case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
        return Rhi_ImageLayout::ShaderReadOnly;
    case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
        return Rhi_ImageLayout::TransferSrc;
    case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
        return Rhi_ImageLayout::TransferDst;
    case VK_IMAGE_LAYOUT_PRESENT_SRC_KHR:
        return Rhi_ImageLayout::Present;
    case VK_IMAGE_LAYOUT_UNDEFINED:
    default:
        return Rhi_ImageLayout::Undefined;
    }
}

VkPipelineStageFlags ToVkStage( Rhi_PipelineStage aStage ) {
    VkPipelineStageFlags flags = 0;
    const auto           bits  = static_cast< uint32_t >( aStage );
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::TopOfPipe ) )
        flags |= VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::DrawIndirect ) )
        flags |= VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::VertexShader ) )
        flags |= VK_PIPELINE_STAGE_VERTEX_SHADER_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::FragmentShader ) )
        flags |= VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::ComputeShader ) )
        flags |= VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::ColorAttachment ) )
        flags |= VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::Transfer ) )
        flags |= VK_PIPELINE_STAGE_TRANSFER_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::BottomOfPipe ) )
        flags |= VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::AllCommands ) )
        flags |= VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::Host ) )
        flags |= VK_PIPELINE_STAGE_HOST_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::EarlyFragmentTests ) )
        flags |= VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::LateFragmentTests ) )
        flags |= VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    return flags == 0 ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : flags;
}

VkAccessFlags ToVkAccess( Rhi_Access aAccess ) {
    VkAccessFlags flags = 0;
    const auto    bits  = static_cast< uint32_t >( aAccess );
    if ( bits & static_cast< uint32_t >( Rhi_Access::ShaderRead ) )
        flags |= VK_ACCESS_SHADER_READ_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_Access::ShaderWrite ) )
        flags |= VK_ACCESS_SHADER_WRITE_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_Access::ColorAttachmentRW ) )
        flags |= VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_Access::DepthStencilRW ) )
        flags |= VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_Access::TransferRead ) )
        flags |= VK_ACCESS_TRANSFER_READ_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_Access::TransferWrite ) )
        flags |= VK_ACCESS_TRANSFER_WRITE_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_Access::HostWrite ) )
        flags |= VK_ACCESS_HOST_WRITE_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_Access::IndirectCommandRead ) )
        flags |= VK_ACCESS_INDIRECT_COMMAND_READ_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_Access::VertexAttributeRead ) )
        flags |= VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
    return flags;
}

VkShaderStageFlags ToVkShaderStages( Rhi_ShaderStage aStages ) {
    VkShaderStageFlags flags = 0;
    const auto         bits  = static_cast< uint32_t >( aStages );
    if ( bits & static_cast< uint32_t >( Rhi_ShaderStage::Vertex ) )
        flags |= VK_SHADER_STAGE_VERTEX_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_ShaderStage::Fragment ) )
        flags |= VK_SHADER_STAGE_FRAGMENT_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_ShaderStage::Compute ) )
        flags |= VK_SHADER_STAGE_COMPUTE_BIT;
    return flags;
}

VkPipelineBindPoint ToVkBindPoint( Rhi_PipelineBindPoint aBindPoint ) {
    return aBindPoint == Rhi_PipelineBindPoint::Compute ? VK_PIPELINE_BIND_POINT_COMPUTE : VK_PIPELINE_BIND_POINT_GRAPHICS;
}

VkFilter ToVkFilter( Rhi_Filter aFilter ) {
    return aFilter == Rhi_Filter::Linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
}

VkSamplerMipmapMode ToVkMipmapMode( Rhi_MipmapMode aMode ) {
    return aMode == Rhi_MipmapMode::Linear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
}

VkSamplerAddressMode ToVkAddressMode( Rhi_AddressMode aMode ) {
    switch ( aMode ) {
    case Rhi_AddressMode::Repeat:
        return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    case Rhi_AddressMode::MirroredRepeat:
        return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    case Rhi_AddressMode::ClampToBorder:
        return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    case Rhi_AddressMode::ClampToEdge:
    default:
        return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    }
}

VkDescriptorType ToVkDescriptorType( Rhi_DescriptorType aType ) {
    switch ( aType ) {
    case Rhi_DescriptorType::Sampler:
        return VK_DESCRIPTOR_TYPE_SAMPLER;
    case Rhi_DescriptorType::SampledImage:
        return VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    case Rhi_DescriptorType::StorageImage:
        return VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    case Rhi_DescriptorType::UniformBuffer:
        return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    case Rhi_DescriptorType::StorageBuffer:
        return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    case Rhi_DescriptorType::CombinedImageSampler:
    default:
        return VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    }
}

VkSampleCountFlagBits ToVkSampleCount( uint32_t aSampleCount ) {
    switch ( aSampleCount ) {
    case 2:
        return VK_SAMPLE_COUNT_2_BIT;
    case 4:
        return VK_SAMPLE_COUNT_4_BIT;
    case 8:
        return VK_SAMPLE_COUNT_8_BIT;
    case 1:
    default:
        return VK_SAMPLE_COUNT_1_BIT;
    }
}

VkAttachmentLoadOp ToVkLoadOp( Rhi_AttachmentLoadOp aOp ) {
    switch ( aOp ) {
    case Rhi_AttachmentLoadOp::Load:
        return VK_ATTACHMENT_LOAD_OP_LOAD;
    case Rhi_AttachmentLoadOp::DontCare:
        return VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    case Rhi_AttachmentLoadOp::Clear:
    default:
        return VK_ATTACHMENT_LOAD_OP_CLEAR;
    }
}

VkAttachmentStoreOp ToVkStoreOp( Rhi_AttachmentStoreOp aOp ) {
    return aOp == Rhi_AttachmentStoreOp::DontCare ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
}

bool ToVkPrimitiveTopology( Rhi_PrimitiveTopology aTopology, VkPrimitiveTopology& aOut ) {
    switch ( aTopology ) {
    case Rhi_PrimitiveTopology::TriangleList:
        aOut = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        return true;
    default:
        UtilLogger::Error( "RHI", "Unsupported graphics pipeline topology; create ignored." );
        return false;
    }
}

VkCullModeFlags ToVkCullMode( Rhi_CullMode aMode ) {
    switch ( aMode ) {
    case Rhi_CullMode::Front:
        return VK_CULL_MODE_FRONT_BIT;
    case Rhi_CullMode::Back:
        return VK_CULL_MODE_BACK_BIT;
    case Rhi_CullMode::None:
    default:
        return VK_CULL_MODE_NONE;
    }
}

}  // namespace VkRhiConvert
