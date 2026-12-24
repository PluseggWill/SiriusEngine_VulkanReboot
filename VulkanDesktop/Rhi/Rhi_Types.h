#pragma once

#include "Rhi_Enums.h"

#include <cstdint>
#include <type_traits>

// Module: Rhi_Types — core RHI v2 enums, bitmask helpers, and value structs (zero vulkan.h).

#define RHI_DEFINE_BITMASK_OPS( EnumType )                                                                       \
    inline constexpr EnumType operator|( EnumType aLhs, EnumType aRhs ) noexcept {                               \
        using Underlying = std::underlying_type_t< EnumType >;                                                   \
        return static_cast< EnumType >( static_cast< Underlying >( aLhs ) | static_cast< Underlying >( aRhs ) ); \
    }                                                                                                            \
    inline constexpr EnumType operator&( EnumType aLhs, EnumType aRhs ) noexcept {                               \
        using Underlying = std::underlying_type_t< EnumType >;                                                   \
        return static_cast< EnumType >( static_cast< Underlying >( aLhs ) & static_cast< Underlying >( aRhs ) ); \
    }                                                                                                            \
    inline constexpr EnumType operator~( EnumType aVal ) noexcept {                                              \
        using Underlying = std::underlying_type_t< EnumType >;                                                   \
        return static_cast< EnumType >( ~static_cast< Underlying >( aVal ) );                                    \
    }                                                                                                            \
    inline constexpr EnumType& operator|=( EnumType& aLhs, EnumType aRhs ) noexcept {                            \
        aLhs = aLhs | aRhs;                                                                                      \
        return aLhs;                                                                                             \
    }                                                                                                            \
    inline constexpr EnumType& operator&=( EnumType& aLhs, EnumType aRhs ) noexcept {                            \
        aLhs = aLhs & aRhs;                                                                                      \
        return aLhs;                                                                                             \
    }

template < typename EnumType > [[nodiscard]] constexpr bool Rhi_HasFlag( EnumType aValue, EnumType aFlag ) noexcept {
    using Underlying = std::underlying_type_t< EnumType >;
    return ( static_cast< Underlying >( aValue ) & static_cast< Underlying >( aFlag ) ) != 0;
}

enum class Rhi_QueueType : uint8_t {
    Graphics = 0,
    Compute,
    Copy,
    Count,
};

// Semantic resource states (used by Phase C deferred Synchronization2 barrier batching).
enum class Rhi_ResourceState : uint32_t {
    Undefined         = 0,
    Common            = 1u << 0,
    VertexBuffer      = 1u << 1,
    IndexBuffer       = 1u << 2,
    UniformBuffer     = 1u << 3,
    IndirectArgument  = 1u << 4,
    ShaderRead        = 1u << 5,
    ShaderReadWrite   = 1u << 6,
    ColorAttachment   = 1u << 7,
    DepthStencilWrite = 1u << 8,
    DepthStencilRead  = 1u << 9,
    CopySrc           = 1u << 10,
    CopyDst           = 1u << 11,
    Present           = 1u << 12,
};
RHI_DEFINE_BITMASK_OPS( Rhi_ResourceState )

inline constexpr uint32_t kRhiAllMips   = ~0u;
inline constexpr uint32_t kRhiAllLayers = ~0u;

struct Rhi_SubresourceRange {
    uint32_t myBaseMip    = 0;
    uint32_t myMipCount   = kRhiAllMips;
    uint32_t myBaseLayer  = 0;
    uint32_t myLayerCount = kRhiAllLayers;
};

struct Rhi_Extent2D {
    uint32_t myWidth  = 0;
    uint32_t myHeight = 0;

    [[nodiscard]] bool operator==( const Rhi_Extent2D& aOther ) const noexcept {
        return myWidth == aOther.myWidth && myHeight == aOther.myHeight;
    }

    [[nodiscard]] bool operator!=( const Rhi_Extent2D& aOther ) const noexcept {
        return !( *this == aOther );
    }
};

struct Rhi_Extent3D {
    uint32_t myWidth  = 0;
    uint32_t myHeight = 0;
    uint32_t myDepth  = 1;
};

enum class Rhi_PresentMode : uint8_t {
    Fifo = 0,
    Mailbox,
    Immediate,
};

enum class Rhi_SwapChainStatus : uint8_t {
    Ok = 0,
    Suboptimal,
    OutOfDate,
    SurfaceLost,
    DeviceLost,
    Error,
};

enum class Rhi_QueryType : uint8_t {
    Timestamp = 0,
    PipelineStatistics,
};

enum class Rhi_AdapterType : uint8_t {
    Other = 0,
    IntegratedGpu,
    DiscreteGpu,
    VirtualGpu,
    Cpu,
};
