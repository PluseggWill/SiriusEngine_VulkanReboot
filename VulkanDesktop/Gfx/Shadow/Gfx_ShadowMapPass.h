#pragma once

#include "../../Rhi/Rhi_CommandList.h"
#include "../../Rhi/Rhi_Device.h"
#include "../../Rhi/Rhi_Enums.h"
#include "../../Rhi/Rhi_Handles.h"
#include "../Culling/Gfx_Bounds.h"

#include <glm/mat4x4.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

// Module: Gfx_ShadowMapPass — directional CSM depth RP + draws via Rhi (no vulkan.h).
// Depth pre-transition to DepthStencilAttachment stays in the RenderCore facade when needed.
//
// COST MODEL (CSM v0 — provisional):
//   RecordDraw rebuilds a CPU draw list, then loops cascades × draws with per-draw binds.
//   Default dogfood tier: 2 × 1024². Dense scenes (Bistro ~3.6k opaque) × 4 × 2048² is not viable.
//   AABB light-clip cull is a mitigation, not a substitute for GPU cull / multi-draw / quality tiers.
// TODO(csm): quality tiers (1×1024 / 2×1024 / 4×2048), per-cascade filtered lists, GPU cull.
namespace Gfx_ShadowMapPass {

// Dogfood default 1024²; CreateResources falls back to kMapSizeFallback if create fails.
constexpr uint32_t kMapSizePreferred = 1024u;
constexpr uint32_t kMapSizeFallback  = 512u;
constexpr uint32_t kMaxCascades      = 4u;

struct DrawItem {
    Rhi_Buffer        myVertexBuffer{};
    Rhi_Buffer        myIndexBuffer{};
    uint32_t          myIndexCount    = 0;
    uint32_t          myDynamicOffset = 0;
    Rhi_DescriptorSet myMaterialSet{};
    Gfx_Bounds        myWorldBounds{};
    bool              myHasWorldBounds = false;
};

struct GpuResources {
    Rhi_Pipeline       myPipeline{};
    Rhi_PipelineLayout myLayout{};
    Rhi_DescriptorSet  myObjectSet{};
    Rhi_RenderPass     myRenderPass{};
    Rhi_Framebuffer    myFramebuffer{};
};

struct RecordInput {
    glm::mat4       myLightViewProj{ 1.0f };
    float           myDepthBiasConstant = 0.0f;
    float           myDepthBiasSlope    = 0.0f;
    uint32_t        myMapSize           = kMapSizePreferred;
    bool            myDebugLabels       = false;
    const DrawItem* myDraws             = nullptr;
    uint32_t        myDrawCount         = 0;
    uint32_t*       myDrawCallsOut      = nullptr;  // optional: increment per indexed draw
    uint32_t        myCascadeIndex      = 0;
    const char*     myCascadeDebugName  = nullptr;
};

struct PassState {
    Rhi_Texture                                 myDepth{};
    std::array< Rhi_Texture, kMaxCascades >     myCascadeLayerViews{};
    std::array< Rhi_Framebuffer, kMaxCascades > myFramebuffers{};
    Rhi_RenderPass                              myRenderPass{};
    Rhi_Pipeline                                myPipeline{};
    Rhi_PipelineLayout                          myLayout{};
    Rhi_Sampler                                 myCompareSampler{};
    Rhi_Sampler                                 myDepthReadSampler{};
    uint32_t                                    myMapSize        = kMapSizePreferred;
    uint32_t                                    myCascadeCount   = kMaxCascades;
    bool                                        myResourcesReady = false;
};

struct ResourcesInitDesc {
    Rhi_Format              myDepthFormat  = Rhi_Format::D32_Sfloat;
    uint32_t                myMapSize      = kMapSizePreferred;
    uint32_t                myCascadeCount = kMaxCascades;
    Rhi_DescriptorSetLayout myObjectSetLayout{};
    Rhi_DescriptorSetLayout myMaterialSetLayout{};
    const void*             myVertSpirv      = nullptr;
    size_t                  myVertSpirvBytes = 0;
    const void*             myFragSpirv      = nullptr;
    size_t                  myFragSpirvBytes = 0;
};

[[nodiscard]] bool CreateResources( Rhi_Device& aDevice, const ResourcesInitDesc& aDesc, PassState& aState );
void               DestroyResources( Rhi_Device& aDevice, PassState& aState );

void Record( Rhi_CommandList& aCmd, const GpuResources& aGpu, const RecordInput& aInput );

}  // namespace Gfx_ShadowMapPass
