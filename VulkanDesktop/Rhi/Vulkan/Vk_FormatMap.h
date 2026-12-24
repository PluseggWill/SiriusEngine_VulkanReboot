#pragma once

#include "../Rhi_Types.h"

#include <vulkan/vulkan.h>

#include <cstddef>
#include <cstdint>
#include <string>

// Module: Rhi/Vulkan/Vk_FormatMap — Vulkan 1.4 format, Sync2 stage, and enum conversions.

namespace RhiVkFormatMap {

[[nodiscard]] VkFormat   ToVkFormat( Rhi_Format aFormat ) noexcept;
[[nodiscard]] Rhi_Format FromVkFormat( VkFormat aFormat ) noexcept;
[[nodiscard]] bool       IsDepthFormat( Rhi_Format aFormat ) noexcept;
[[nodiscard]] bool       IsDepthVkFormat( VkFormat aFormat ) noexcept;
[[nodiscard]] size_t     TightTexelSizeBytes( Rhi_Format aFormat ) noexcept;

[[nodiscard]] VkPipelineStageFlags2 ToVkStageFlags2( Rhi_PipelineStage aStage ) noexcept;

[[nodiscard]] VkPresentModeKHR ToVkPresentMode( Rhi_PresentMode aMode ) noexcept;
[[nodiscard]] Rhi_PresentMode  FromVkPresentMode( VkPresentModeKHR aMode ) noexcept;

[[nodiscard]] VkQueryType ToVkQueryType( Rhi_QueryType aType ) noexcept;

[[nodiscard]] std::string FormatApiVersion( uint32_t anApiVersion );

}  // namespace RhiVkFormatMap
