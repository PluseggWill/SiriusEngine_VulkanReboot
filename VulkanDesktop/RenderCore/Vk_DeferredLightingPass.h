#pragma once

#include "../Gfx/Lighting/Gfx_DdgiPass.h"
#include "../Gfx/Lighting/Gfx_DeferredLightingPass.h"

#include <glm/vec3.hpp>

#include <string>

#include "Vk_Types.h"

struct VkCommandBuffer_T;
using VkCommandBuffer = VkCommandBuffer_T*;
class Vk_Renderer;
class Gfx_SceneSoA;
class Gfx_LodTable;

struct Vk_DeferredLightingState {
    Gfx_DeferredLightingPass::PassState myDeferredGfx{};
    Gfx_DdgiPass::PassState             myDdgiGfx{};

    // DDGI CPU policy / history (probe counts, volume tracking) — not GPU mirrors.
    uint32_t    myDdgiProbeCountX     = 12u;
    uint32_t    myDdgiProbeCountY     = 8u;
    uint32_t    myDdgiProbeCountZ     = 12u;
    uint32_t    myDdgiTotalProbeCount = 0u;
    uint32_t    myDdgiUpdateCursor    = 0u;
    bool        myDdgiAtlasReadable   = false;
    glm::vec3   myDdgiPrevVolumeCenter{ 0.0f };
    glm::vec3   myDdgiPrevVolumeExtents{ 0.0f };
    bool        myDdgiHistoryForceReset = true;
    bool        myDdgiPrevEnabled       = false;
    std::string myDdgiFittedScenePath{};
    uint64_t    myDdgiSceneSignature = 0;
    uint64_t    myDdgiRecordedFrame  = UINT64_MAX;
    uint64_t    myDdgiLightSignature = 0;

    bool myInitialized = false;
};

// FG v0: fullscreen deferred resolve (G-buffer textures + cluster SSBO from Vk_ClusterBuildPass).
namespace Vk_DeferredLightingPass {
void PrepareDdgiScene( Vk_Renderer& aCore, const Gfx_SceneSoA& aScene, const Gfx_LodTable& aLods );

void Init( Vk_Renderer& aCore );
void Destroy( Vk_Renderer& aCore );
void RecreateForExtent( Vk_Renderer& aCore );
// Rebind Set 0 after Cluster list SSBOs (or other cross-pass inputs) are recreated.
void RefreshDescriptors( Vk_Renderer& aCore );

void RecordDraw( Vk_Renderer& aCore, VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex );
void RecordDdgiProbeUpdate( Vk_Renderer& aCore, VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex );

}  // namespace Vk_DeferredLightingPass
