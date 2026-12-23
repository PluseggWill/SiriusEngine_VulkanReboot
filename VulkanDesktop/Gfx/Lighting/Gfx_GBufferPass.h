#pragma once

#include "../../Rhi/Rhi_Device.h"
#include "../../Rhi/Rhi_Enums.h"
#include "../../Rhi/Rhi_Handles.h"

#include <cstddef>
#include <cstdint>

// Module: Gfx_GBufferPass - GBuffer resources and pipelines via Rhi (no Vulkan types).

namespace Gfx_GBufferPass {

struct PassState {
    Rhi_Texture     myAlbedo{};
    Rhi_Texture     myNormalRoughness{};
    Rhi_Texture     myWorldPosition{};
    Rhi_Texture     myMotionVector{};
    Rhi_Texture     myEmissionOcclusion{};
    Rhi_Texture     myDepth{};
    Rhi_RenderPass  myRenderPass{};
    Rhi_Framebuffer myFramebuffer{};
    Rhi_Pipeline    myPipeline{};
    Rhi_Pipeline    myBindlessPipeline{};
    uint32_t        myWidth          = 0;
    uint32_t        myHeight         = 0;
    Rhi_Format      myDepthFormat    = Rhi_Format::Undefined;
    bool            myResourcesReady = false;
};

struct ResourcesInitDesc {
    uint32_t   myWidth       = 0;
    uint32_t   myHeight      = 0;
    Rhi_Format myDepthFormat = Rhi_Format::Undefined;
};

struct PipelineInitDesc {
    Rhi_PipelineLayout myBatchLayout{};
    Rhi_PipelineLayout myBindlessLayout{};
    const void*        myVertSpirv         = nullptr;
    size_t             myVertSpirvBytes    = 0;
    const void*        myFragSpirv         = nullptr;
    size_t             myFragSpirvBytes    = 0;
    const void*        myBindlessFragSpirv = nullptr;
    size_t             myBindlessFragBytes = 0;
    bool               myCreateBindless    = false;
};

[[nodiscard]] bool CreateOrRecreateResources( Rhi_Device& aDevice, const ResourcesInitDesc& aDesc, PassState& aState );
[[nodiscard]] bool RecreatePipelines( Rhi_Device& aDevice, const PipelineInitDesc& aDesc, PassState& aState );
void               DestroyPipelines( Rhi_Device& aDevice, PassState& aState );
void               Destroy( Rhi_Device& aDevice, PassState& aState );

}  // namespace Gfx_GBufferPass
