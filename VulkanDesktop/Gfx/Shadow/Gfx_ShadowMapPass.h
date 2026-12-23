#pragma once

#include "../../Rhi/Rhi_CommandList.h"
#include "../../Rhi/Rhi_Device.h"
#include "../../Rhi/Rhi_Enums.h"
#include "../../Rhi/Rhi_Handles.h"

#include <glm/mat4x4.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// Module: Gfx_ShadowMapPass — directional CSM depth RP + draws via Rhi (no vulkan.h).
// Depth pre-transition to DepthStencilAttachment stays in the RenderCore facade when needed.
//
// Layer masks select visible casters from one shared draw and indirect command list.
namespace Gfx_ShadowMapPass {

enum class RecordMode : uint8_t {
    DirectDynamicUbo,
    DirectObjectTable,
    IndirectCpu,
};

// Dogfood default 1024²; CreateResources falls back to kMapSizeFallback if create fails.
constexpr uint32_t kMapSizePreferred = 1024u;
constexpr uint32_t kMapSizeFallback  = 512u;
constexpr uint32_t kMaxCascades      = 4u;

struct DrawItem {
    Rhi_Buffer        myVertexBuffer{};
    Rhi_Buffer        myIndexBuffer{};
    uint32_t          myIndexCount    = 0;
    uint32_t          myDynamicOffset = 0;
    uint32_t          myMaterialIndex = 0;
    Rhi_DescriptorSet myMaterialSet{};
    uint32_t          myCascadeMask = UINT32_MAX;
};

struct GpuResources {
    Rhi_Pipeline       myPipeline{};
    Rhi_PipelineLayout myLayout{};
    Rhi_DescriptorSet  myObjectSet{};
    RecordMode         myRecordMode = RecordMode::DirectDynamicUbo;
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
    Rhi_Buffer      myIndirectBuffer{};
    uint32_t        myMaxIndirectCount = 1;
    uint32_t        myCascadeBit       = 1;
    const char*     myCascadeDebugName = nullptr;
};

struct RecordStats {
    uint32_t myDrawCalls    = 0;
    uint32_t myCommandCount = 0;
    uint64_t myIndexCount   = 0;
};

struct PassState {
    Rhi_Texture                                 myDepth{};
    std::array< Rhi_Texture, kMaxCascades >     myCascadeLayerViews{};
    std::array< Rhi_Framebuffer, kMaxCascades > myFramebuffers{};
    Rhi_RenderPass                              myRenderPass{};
    Rhi_Pipeline                                myPipeline{};
    Rhi_Pipeline                                myObjectTablePipeline{};
    Rhi_PipelineLayout                          myLayout{};
    Rhi_PipelineLayout                          myObjectTableLayout{};
    Rhi_DescriptorSetLayout                     myObjectTableSetLayout{};
    Rhi_DescriptorPool                          myObjectTablePool{};
    std::vector< Rhi_DescriptorSet >            myObjectTableSets;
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
    const Rhi_Buffer*       myShadowObjectBuffers       = nullptr;
    uint32_t                myFramesInFlight            = 0;
    const void*             myVertSpirv                 = nullptr;
    size_t                  myVertSpirvBytes            = 0;
    const void*             myObjectTableVertSpirv      = nullptr;
    size_t                  myObjectTableVertSpirvBytes = 0;
    const void*             myFragSpirv                 = nullptr;
    size_t                  myFragSpirvBytes            = 0;
};

[[nodiscard]] bool CreateResources( Rhi_Device& aDevice, const ResourcesInitDesc& aDesc, PassState& aState );
void               DestroyResources( Rhi_Device& aDevice, PassState& aState );

RecordStats Record( Rhi_CommandList& aCmd, const GpuResources& aGpu, const RecordInput& aInput );

}  // namespace Gfx_ShadowMapPass
