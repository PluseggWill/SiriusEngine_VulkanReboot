#pragma once
#include <cstdint>
#include <glm/glm.hpp>

// Four fixed SSBO pages keep each descriptor below Vulkan's 128 MiB minimum
// storage-buffer range without descriptor-indexing requirements.
inline constexpr uint32_t kDdgiTrianglePageSize   = 1u << 20;
inline constexpr uint32_t kDdgiTrianglePages      = 4;
inline constexpr uint32_t kDdgiIrradianceTile     = 8;
inline constexpr uint32_t kDdgiDistanceTile       = 16;
inline constexpr uint32_t kDdgiMaterialTile       = 66;
inline constexpr uint32_t kDdgiMaterialResolution = 64;
inline constexpr uint32_t kDdgiMaterialColumns    = 16;

struct alignas( 16 ) Gpu_DdgiTriangle {
    glm::vec4 myPosition{};  // w = packed half UV0
    glm::vec4 myEdge1{};     // w = packed half UV1
    glm::vec4 myEdge2{};     // w = packed half UV2
};
struct alignas( 16 ) Gpu_DdgiNode {
    glm::vec4 myMin{};  // w bits: leaf count in top 4 bits, first triangle in low 28
    glm::vec4 myMax{};  // w bits: escape index in preorder (stackless traversal)
};
struct alignas( 16 ) Gpu_DdgiMaterial {
    glm::vec4 mySurface{};  // cutoff, alpha mode, double sided, unused
};
static_assert( sizeof( Gpu_DdgiTriangle ) == 48 );
static_assert( sizeof( Gpu_DdgiNode ) == 32 );
static_assert( sizeof( Gpu_DdgiMaterial ) == 16 );
