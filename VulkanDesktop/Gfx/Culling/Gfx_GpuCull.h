#pragma once

#include "../../Rhi/Rhi_CommandList.h"
#include "../../Rhi/Rhi_Device.h"
#include "../../Rhi/Rhi_Enums.h"
#include "../../Rhi/Rhi_Handles.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

#include "../../RenderContract/Gpu_CullPush.h"
#include "Gfx_DrawCullSort.h"

class Gfx_SceneSoA;

// G1: CPU reference for EntityCull.comp visibility (GfxTests / no Vulkan).
bool Gfx_IsEntitySlotVisibleForGpuCull( const Gfx_SceneSoA& aScene, const Gfx_CullViewParams& aView, uint32_t aSlot );

void Gfx_CollectCpuCullVisibleSlots( const Gfx_SceneSoA& aScene, const Gfx_CullViewParams& aView, std::vector< uint32_t >& aOutSlots );

void Gfx_CollectGpuCullVisibleSlots( const Gfx_SceneSoA& aScene, const Gfx_CullViewParams& aView, std::vector< uint32_t >& aOutSlots );

bool Gfx_AreCpuGpuCullVisibleSlotsEqual( const Gfx_SceneSoA& aScene, const Gfx_CullViewParams& aView );

namespace Gfx_GpuCull {

constexpr uint32_t kMaxFramesInFlight = 3u;
constexpr uint32_t kCullWorkgroupSize = 64u;

struct GpuResources {
    Rhi_Pipeline       myPipeline{};
    Rhi_PipelineLayout myLayout{};
    Rhi_DescriptorSet  mySet{};
    Rhi_Buffer         myEntityRecordBuffer{};
    Rhi_Buffer         myIndirectBuffer{};
    Rhi_Buffer         myVisibleCountBuffer{};
};

struct PassState {
    Rhi_Pipeline                                        myPipeline{};
    Rhi_PipelineLayout                                  myLayout{};
    Rhi_DescriptorSetLayout                             mySetLayout{};
    Rhi_DescriptorPool                                  myPool{};
    std::array< Rhi_DescriptorSet, kMaxFramesInFlight > mySets{};
    std::array< Rhi_Buffer, kMaxFramesInFlight >        myEntityRecordBuffers{};
    std::array< Rhi_Buffer, kMaxFramesInFlight >        myIndirectBuffers{};
    std::array< Rhi_Buffer, kMaxFramesInFlight >        myVisibleCountBuffers{};
    uint32_t                                            myFramesInFlight = 0;
    bool                                                mySetsAllocated  = false;
    bool                                                myPipelineReady  = false;
    bool                                                myInitialized    = false;
};

struct PipelineInitDesc {
    const void* mySpirvCode      = nullptr;
    size_t      mySpirvBytes     = 0;
    uint32_t    myFramesInFlight = kMaxFramesInFlight;
};

struct FrameResourcesInitDesc {
    const Rhi_Buffer* myEntityRecordBuffers = nullptr;
    const Rhi_Buffer* myIndirectBuffers     = nullptr;
    const Rhi_Buffer* myVisibleCountBuffers = nullptr;
    uint32_t          myFramesInFlight      = kMaxFramesInFlight;
};

struct RecordInput {
    const Gpu_CullPushConstants* myViews           = nullptr;
    uint32_t                     myActiveViewCount = 0;
    uint32_t                     mySceneSlotCount  = 0;
    bool                         myDebugLabels     = false;
};

[[nodiscard]] bool CreatePipeline( Rhi_Device& aDevice, const PipelineInitDesc& aDesc, PassState& aState );
[[nodiscard]] bool CreateFrameResources( Rhi_Device& aDevice, const FrameResourcesInitDesc& aDesc, PassState& aState );
void               DestroyFrameResources( Rhi_Device& aDevice, PassState& aState );
void               DestroyPipeline( Rhi_Device& aDevice, PassState& aState );
void               Destroy( Rhi_Device& aDevice, PassState& aState );

[[nodiscard]] GpuResources MakeGpuResources( const PassState& aState, uint32_t aFrameIndex );
void                       RecordDispatches( Rhi_CommandList& aCmd, const GpuResources& aGpu, const RecordInput& aInput );

}  // namespace Gfx_GpuCull
