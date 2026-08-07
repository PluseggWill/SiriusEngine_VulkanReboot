#pragma once

#include "../../Rhi/Rhi_CommandList.h"
#include "../../Rhi/Rhi_Device.h"
#include "../../Rhi/Rhi_Enums.h"
#include "../../Rhi/Rhi_Handles.h"

#include <glm/mat4x4.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

// Module: Gfx_ShadowMapPass — directional shadow depth RP + draws via Rhi (no vulkan.h).
// Depth pre-transition to DepthStencilAttachment stays in the RenderCore facade when needed.
namespace Gfx_ShadowMapPass {

constexpr uint32_t kMapSize      = 2048u;
constexpr uint32_t kCascadeCount = 4u;
constexpr uint32_t kAtlasGrid    = 2u;
constexpr uint32_t kAtlasSize    = kMapSize * kAtlasGrid;

struct DrawItem {
    Rhi_Buffer myVertexBuffer{};
    Rhi_Buffer myIndexBuffer{};
    uint32_t   myIndexCount    = 0;
    uint32_t   myDynamicOffset = 0;
    uint32_t   myObjectIndex   = 0;
};

enum class RecordMode : uint8_t {
    DirectDynamicUbo,
    DirectObjectTable,
    IndirectCpu,
};

struct IndirectGroup {
    Rhi_Buffer myVertexBuffer{};
    Rhi_Buffer myIndexBuffer{};
    uint64_t   myIndirectOffsetBytes = 0;
    uint32_t   myDrawCount           = 0;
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
    const glm::mat4*     myLightViewProj      = nullptr;
    const float*         myDepthBiasConstants = nullptr;
    const float*         myDepthBiasSlopes    = nullptr;
    uint32_t             myCascadeCount       = 1u;
    bool                 myDebugLabels        = false;
    const DrawItem*      myDraws              = nullptr;
    uint32_t             myDrawCount          = 0;
    Rhi_Buffer           myIndirectBuffer{};
    const IndirectGroup* myIndirectGroups     = nullptr;
    uint32_t             myIndirectGroupCount = 0;
    uint32_t*            myDrawCallsOut       = nullptr;  // optional: increment per indexed draw
};

struct PassState {
    Rhi_Texture                      myDepth{};
    Rhi_RenderPass                   myRenderPass{};
    Rhi_Framebuffer                  myFramebuffer{};
    Rhi_Pipeline                     myPipeline{};
    Rhi_Pipeline                     myObjectTablePipeline{};
    Rhi_PipelineLayout               myLayout{};
    Rhi_PipelineLayout               myObjectTableLayout{};
    Rhi_DescriptorSetLayout          myObjectTableSetLayout{};
    Rhi_DescriptorPool               myObjectTablePool{};
    std::vector< Rhi_DescriptorSet > myObjectTableSets;
    Rhi_Sampler                      myCompareSampler{};
    Rhi_Sampler                      myDepthReadSampler{};
    bool                             myResourcesReady = false;
};

struct ResourcesInitDesc {
    Rhi_Format              myDepthFormat = Rhi_Format::D32_Sfloat;
    Rhi_DescriptorSetLayout myObjectSetLayout{};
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

void Record( Rhi_CommandList& aCmd, const GpuResources& aGpu, const RecordInput& aInput );

}  // namespace Gfx_ShadowMapPass
