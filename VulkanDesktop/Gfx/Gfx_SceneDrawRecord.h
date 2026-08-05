#pragma once

#include "../Rhi/Rhi_CommandList.h"
#include "../Rhi/Rhi_Device.h"
#include "../Rhi/Rhi_Enums.h"
#include "../Rhi/Rhi_Handles.h"
#include "Gfx_RenderPacket.h"

#include <cstdint>

// Module: Gfx_SceneDrawRecord - scene draw recording via Rhi (no Vulkan types).

namespace Gfx_SceneDrawRecord {

struct Viewport {
    float myX        = 0.0f;
    float myY        = 0.0f;
    float myWidth    = 0.0f;
    float myHeight   = 0.0f;
    float myMinDepth = 0.0f;
    float myMaxDepth = 1.0f;
};

struct Scissor {
    int32_t  myX      = 0;
    int32_t  myY      = 0;
    uint32_t myWidth  = 0;
    uint32_t myHeight = 0;
};

struct MeshBinding {
    Rhi_Buffer myVertexBuffer{};
    Rhi_Buffer myIndexBuffer{};
    uint32_t   myIndexCount = 0;
};

struct MaterialBinding {
    Rhi_Pipeline      myPipeline{};
    Rhi_DescriptorSet myDescriptorSet{};
};

struct PipelineSet {
    Rhi_Pipeline myOpaque{};
    Rhi_Pipeline myTransparent{};
};

struct FrameBindings {
    Rhi_PipelineLayout myLayout{};
    Rhi_DescriptorSet  myFrameSet{};
    Rhi_DescriptorSet  myMaterialSet{};
    Rhi_DescriptorSet  myObjectSet{};
};

struct DrawResources {
    const MeshBinding*     myMeshes        = nullptr;
    uint32_t               myMeshCount     = 0;
    const MaterialBinding* myMaterials     = nullptr;
    uint32_t               myMaterialCount = 0;
    Rhi_Buffer             myIndirectBuffer{};
    bool                   myBindless            = false;
    bool                   myUseGpuCullIndirect  = false;
    bool                   myUseLegacyDirectDraw = false;
    bool                   myEmitDebugLabels     = false;
    uint32_t               myDrawBufferBaseIndex = 0;
    uint32_t               mySetFrame            = 0;
    uint32_t               mySetMaterial         = 1;
    uint32_t               mySetObject           = 2;
};

struct RecordStats {
    uint32_t myPipelineBinds    = 0;
    uint32_t myMaterialSetBinds = 0;
    uint32_t myDrawCalls        = 0;
};

struct PassRecordDesc {
    const Gfx_PassDrawPacket* myPass     = nullptr;
    const char*               myPassName = nullptr;
    FrameBindings             myBindings{};
    DrawResources             myResources{};
    PipelineSet               myPipelineOverride{};
};

struct ViewRecordDesc {
    const Gfx_FrameRenderPacket* myPacket = nullptr;
    Viewport                     myViewport{};
    Scissor                      myScissor{};
    FrameBindings                myBindings{};
    DrawResources                myResources{};
    PipelineSet                  myPipelines{};
    bool                         mySkipOpaquePass      = false;
    bool                         mySkipTransparentPass = false;
    bool                         myClearAttachments    = false;
};

void RecordPass( Rhi_CommandList& aCmd, const PassRecordDesc& aDesc, RecordStats& aStats );
void RecordView( Rhi_CommandList& aCmd, const ViewRecordDesc& aDesc, RecordStats& aStats );

}  // namespace Gfx_SceneDrawRecord
