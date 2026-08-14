#pragma once

#include "../Rhi/Rhi_Device.h"

#include <array>
#include <cstddef>

#include <glm/glm.hpp>

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/hash.hpp>

// API-agnostic vertex layout — Vulkan input descriptions live in RenderCore/Vk_VertexLayout.cpp.
class Gfx_Vertex {
public:
    glm::vec3 pos;
    glm::vec3 color;
    glm::vec2 texCoord;
    glm::vec3 normal;

    bool operator==( const Gfx_Vertex& other ) const {
        return pos == other.pos && color == other.color && texCoord == other.texCoord && normal == other.normal;
    }
};

[[nodiscard]] inline Rhi::GraphicsPipelineDesc::VertexInputDesc Gfx_MakeStandardVertexInputDesc() {
    using Binding                                           = Rhi::GraphicsPipelineDesc::VertexBindingDesc;
    using Attribute                                         = Rhi::GraphicsPipelineDesc::VertexAttributeDesc;
    static constexpr std::array< Binding, 1 >   kBindings   = { { { 0, sizeof( Gfx_Vertex ) } } };
    static constexpr std::array< Attribute, 4 > kAttributes = { {
        { 0, 0, Rhi_VertexFormat::R32G32B32_Sfloat, static_cast< uint32_t >( offsetof( Gfx_Vertex, pos ) ) },
        { 1, 0, Rhi_VertexFormat::R32G32B32_Sfloat, static_cast< uint32_t >( offsetof( Gfx_Vertex, color ) ) },
        { 2, 0, Rhi_VertexFormat::R32G32_Sfloat, static_cast< uint32_t >( offsetof( Gfx_Vertex, texCoord ) ) },
        { 3, 0, Rhi_VertexFormat::R32G32B32_Sfloat, static_cast< uint32_t >( offsetof( Gfx_Vertex, normal ) ) },
    } };

    Rhi::GraphicsPipelineDesc::VertexInputDesc desc{};
    desc.myBindings       = kBindings.data();
    desc.myBindingCount   = static_cast< uint32_t >( kBindings.size() );
    desc.myAttributes     = kAttributes.data();
    desc.myAttributeCount = static_cast< uint32_t >( kAttributes.size() );
    return desc;
}

namespace std {
template <> struct hash< Gfx_Vertex > {
    size_t operator()( Gfx_Vertex const& vertex ) const {
        return ( ( ( hash< glm::vec3 >()( vertex.pos ) ^ ( hash< glm::vec3 >()( vertex.color ) << 1 ) ) >> 1 ) ^ ( hash< glm::vec2 >()( vertex.texCoord ) << 1 ) )
               ^ ( hash< glm::vec3 >()( vertex.normal ) << 1 );
    }
};
}  // namespace std
