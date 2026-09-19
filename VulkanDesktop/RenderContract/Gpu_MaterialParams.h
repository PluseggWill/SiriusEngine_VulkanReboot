#pragma once

#include <cstddef>
#include <cstdint>

#include <glm/glm.hpp>

// Alpha mode for forward materials — matches MaterialData.alphaMode in lit shaders.
enum Gpu_MaterialAlphaMode : uint32_t {
    Gpu_MaterialAlphaMode_Opaque = 0,
    Gpu_MaterialAlphaMode_Mask   = 1,
    Gpu_MaterialAlphaMode_Blend  = 2,
};

// Shared std140/std430 channel contract. Missing textures use UINT32_MAX.
struct alignas( 16 ) Gpu_MaterialChannels {
    glm::vec4  myEmissiveFactor{ 0.0f, 0.0f, 0.0f, 0.0f };  // RGB factor; w bits: BC5 normal=1, double-sided=2
    glm::uvec4 myTextureIndices{ UINT32_MAX };              // normal, ORM, emissive, occlusion
    glm::vec4  mySurface{ 0.5f, 1.0f, 1.0f, 1.0f };         // cutoff, normal scale, normal Y sign, AO strength
};
static_assert( sizeof( Gpu_MaterialChannels ) == 48 );

// std140, Set 1 binding 1 — must match MaterialData in TriangleFrag_Lit.frag (Stage 1 forward contract).
struct Gpu_MaterialParams {
    alignas( 16 ) glm::vec4 myBaseColorFactor{ 1.0f };
    alignas( 4 ) float myRoughness    = 0.5f;
    alignas( 4 ) float myMetallic     = 0.0f;
    alignas( 4 ) float myAlpha        = 1.0f;
    alignas( 4 ) uint32_t myAlphaMode = Gpu_MaterialAlphaMode_Opaque;
    Gpu_MaterialChannels myChannels{};
};

// std430 material table entry — must match GpuMaterialEntry in TriangleFrag_Lit_Bindless.frag (vec4 @ 32).
struct Gpu_MaterialTableEntry {
    uint32_t             myTextureIndex = 0;
    float                myRoughness    = 0.5f;
    float                myMetallic     = 0.0f;
    float                myAlpha        = 1.0f;
    uint32_t             myAlphaMode    = Gpu_MaterialAlphaMode_Opaque;
    uint32_t             _padStd430[ 3 ]{};  // std430: vec4 baseColorFactor starts at byte 32
    glm::vec4            myBaseColorFactor{ 1.0f };
    Gpu_MaterialChannels myChannels{};
};

static_assert( sizeof( Gpu_MaterialTableEntry ) == 96, "Gpu_MaterialTableEntry std430 size" );
static_assert( offsetof( Gpu_MaterialTableEntry, myBaseColorFactor ) == 32, "Gpu_MaterialTableEntry std430 vec4 offset" );

static_assert( sizeof( Gpu_MaterialParams ) == 80 );
static_assert( offsetof( Gpu_MaterialParams, myChannels ) == 32 );
static_assert( offsetof( Gpu_MaterialTableEntry, myChannels ) == 48 );
