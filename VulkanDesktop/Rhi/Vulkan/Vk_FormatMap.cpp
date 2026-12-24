#include "Vk_FormatMap.h"

namespace RhiVkFormatMap {

VkFormat ToVkFormat( Rhi_Format aFormat ) noexcept {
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
    case Rhi_Format::RGBA8_Srgb:
        return VK_FORMAT_R8G8B8A8_SRGB;
    case Rhi_Format::BGRA8_Unorm:
        return VK_FORMAT_B8G8R8A8_UNORM;
    case Rhi_Format::BGRA8_Srgb:
        return VK_FORMAT_B8G8R8A8_SRGB;
    case Rhi_Format::RGBA16_Sfloat:
        return VK_FORMAT_R16G16B16A16_SFLOAT;
    case Rhi_Format::D32_Sfloat:
        return VK_FORMAT_D32_SFLOAT;
    case Rhi_Format::D32_Sfloat_S8_Uint:
        return VK_FORMAT_D32_SFLOAT_S8_UINT;
    case Rhi_Format::D24_Unorm_S8_Uint:
        return VK_FORMAT_D24_UNORM_S8_UINT;
    default:
        return VK_FORMAT_UNDEFINED;
    }
}

Rhi_Format FromVkFormat( VkFormat aFormat ) noexcept {
    switch ( aFormat ) {
    case VK_FORMAT_R8_UNORM:
        return Rhi_Format::R8_Unorm;
    case VK_FORMAT_R8G8_UNORM:
        return Rhi_Format::RG8_Unorm;
    case VK_FORMAT_R16_SFLOAT:
        return Rhi_Format::R16_Sfloat;
    case VK_FORMAT_R32_SFLOAT:
        return Rhi_Format::R32_Sfloat;
    case VK_FORMAT_R16G16_SFLOAT:
        return Rhi_Format::RG16_Sfloat;
    case VK_FORMAT_R8G8B8A8_UNORM:
        return Rhi_Format::RGBA8_Unorm;
    case VK_FORMAT_R8G8B8A8_SRGB:
        return Rhi_Format::RGBA8_Srgb;
    case VK_FORMAT_B8G8R8A8_UNORM:
        return Rhi_Format::BGRA8_Unorm;
    case VK_FORMAT_B8G8R8A8_SRGB:
        return Rhi_Format::BGRA8_Srgb;
    case VK_FORMAT_R16G16B16A16_SFLOAT:
        return Rhi_Format::RGBA16_Sfloat;
    case VK_FORMAT_D32_SFLOAT:
        return Rhi_Format::D32_Sfloat;
    case VK_FORMAT_D32_SFLOAT_S8_UINT:
        return Rhi_Format::D32_Sfloat_S8_Uint;
    case VK_FORMAT_D24_UNORM_S8_UINT:
        return Rhi_Format::D24_Unorm_S8_Uint;
    default:
        return Rhi_Format::Undefined;
    }
}

bool IsDepthFormat( Rhi_Format aFormat ) noexcept {
    return aFormat == Rhi_Format::D32_Sfloat || aFormat == Rhi_Format::D32_Sfloat_S8_Uint || aFormat == Rhi_Format::D24_Unorm_S8_Uint;
}

bool IsDepthVkFormat( VkFormat aFormat ) noexcept {
    return aFormat == VK_FORMAT_D32_SFLOAT || aFormat == VK_FORMAT_D32_SFLOAT_S8_UINT || aFormat == VK_FORMAT_D24_UNORM_S8_UINT;
}

size_t TightTexelSizeBytes( Rhi_Format aFormat ) noexcept {
    switch ( aFormat ) {
    case Rhi_Format::R8_Unorm:
        return 1;
    case Rhi_Format::RG8_Unorm:
    case Rhi_Format::R16_Sfloat:
        return 2;
    case Rhi_Format::R32_Sfloat:
    case Rhi_Format::RG16_Sfloat:
    case Rhi_Format::RGBA8_Unorm:
    case Rhi_Format::RGBA8_Srgb:
    case Rhi_Format::BGRA8_Unorm:
    case Rhi_Format::BGRA8_Srgb:
        return 4;
    case Rhi_Format::RGBA16_Sfloat:
        return 8;
    default:
        return 0;
    }
}

VkPipelineStageFlags2 ToVkStageFlags2( Rhi_PipelineStage aStage ) noexcept {
    VkPipelineStageFlags2 flags = 0;
    const auto            bits  = static_cast< uint32_t >( aStage );
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::TopOfPipe ) )
        flags |= VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::DrawIndirect ) )
        flags |= VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::VertexShader ) )
        flags |= VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::FragmentShader ) )
        flags |= VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::ComputeShader ) )
        flags |= VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::ColorAttachment ) )
        flags |= VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::Transfer ) )
        flags |= VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::BottomOfPipe ) )
        flags |= VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::AllCommands ) )
        flags |= VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::Host ) )
        flags |= VK_PIPELINE_STAGE_2_HOST_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::EarlyFragmentTests ) )
        flags |= VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT;
    if ( bits & static_cast< uint32_t >( Rhi_PipelineStage::LateFragmentTests ) )
        flags |= VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    return flags == 0 ? VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT : flags;
}

VkPresentModeKHR ToVkPresentMode( Rhi_PresentMode aMode ) noexcept {
    switch ( aMode ) {
    case Rhi_PresentMode::Mailbox:
        return VK_PRESENT_MODE_MAILBOX_KHR;
    case Rhi_PresentMode::Immediate:
        return VK_PRESENT_MODE_IMMEDIATE_KHR;
    default:
        return VK_PRESENT_MODE_FIFO_KHR;
    }
}

Rhi_PresentMode FromVkPresentMode( VkPresentModeKHR aMode ) noexcept {
    switch ( aMode ) {
    case VK_PRESENT_MODE_MAILBOX_KHR:
        return Rhi_PresentMode::Mailbox;
    case VK_PRESENT_MODE_IMMEDIATE_KHR:
        return Rhi_PresentMode::Immediate;
    default:
        return Rhi_PresentMode::Fifo;
    }
}

VkQueryType ToVkQueryType( Rhi_QueryType aType ) noexcept {
    return aType == Rhi_QueryType::PipelineStatistics ? VK_QUERY_TYPE_PIPELINE_STATISTICS : VK_QUERY_TYPE_TIMESTAMP;
}

std::string FormatApiVersion( uint32_t anApiVersion ) {
    return std::to_string( VK_API_VERSION_MAJOR( anApiVersion ) ) + "." + std::to_string( VK_API_VERSION_MINOR( anApiVersion ) ) + "."
           + std::to_string( VK_API_VERSION_PATCH( anApiVersion ) );
}

}  // namespace RhiVkFormatMap
