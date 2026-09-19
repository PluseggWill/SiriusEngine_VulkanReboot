#pragma once

#include "../../RenderContract/Gpu_MaterialParams.h"
#include "../../Rhi/Rhi_CommandList.h"
#include "../../Rhi/Rhi_Device.h"
#include "../../Rhi/Rhi_Enums.h"
#include "../../Rhi/Rhi_Handles.h"
#include "Gfx_DdgiScene.h"

#include <glm/vec4.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// Module: Gfx_DdgiPass — probe irradiance/visibility atlas Init + Record via Rhi (no vulkan.h).
namespace Gfx_DdgiPass {

constexpr uint32_t kMaxFramesInFlight = 3u;

struct GpuResources {
    Rhi_Pipeline       myPipeline{};
    Rhi_PipelineLayout myLayout{};
    Rhi_DescriptorSet  mySet{};
    Rhi_Texture        myIrradianceAtlas{};
    Rhi_Texture        myVisibilityAtlas{};
    Rhi_Texture        myIrradianceHistory{};
    Rhi_Texture        myVisibilityHistory{};
};

struct ProbePush {
    // This 128-byte block mirrors the shader: keep counts/flags in integer lanes.
    glm::uvec4 probeGrid{};
    glm::uvec4 updateInfo{};
    glm::vec4  blend{};
    glm::vec4  volumeMin{};
    glm::vec4  volumeMax{};
    glm::vec4  integrateParams{};  // rays, maximum metric distance, ray bias, sky intensity
    glm::vec4  sunDirection{};
    glm::vec4  sunColor{};
};
static_assert( sizeof( ProbePush ) == 128, "ProbePush must match DdgiProbeUpdate.comp" );

struct MaterialInput {
    Gpu_MaterialParams myParams{};
    Rhi_Texture        myBaseColor{};
    Rhi_Texture        myOrm{};
    Rhi_Texture        myEmission{};
};

struct MaterialPush {
    glm::vec4  baseColor{};
    glm::vec4  emissive{};
    glm::vec4  surface{};
    glm::uvec4 tile{};
};
static_assert( sizeof( MaterialPush ) == 64 );

struct MaterialBake {
    Rhi_DescriptorSet mySet{};
    MaterialPush      myPush{};
};

struct RecordInput {
    ProbePush myPush{};
    uint32_t  myAtlasWidth  = 0;
    uint32_t  myAtlasHeight = 0;
    bool      myDebugLabels = false;
};

struct PassState {
    Rhi_Pipeline                                        myPipeline{};
    Rhi_PipelineLayout                                  myLayout{};
    Rhi_DescriptorSetLayout                             mySetLayout{};
    Rhi_DescriptorPool                                  myPool{};
    Rhi_Sampler                                         myLinearSampler{};
    std::array< Rhi_DescriptorSet, kMaxFramesInFlight > mySets{};
    // Persistent probe field and its immutable feedback snapshots.
    Rhi_Texture myIrradianceAtlas{};
    Rhi_Texture myVisibilityAtlas{};
    Rhi_Texture myIrradianceHistory{};
    Rhi_Texture myVisibilityHistory{};

    // World BVH and material bake assets survive swapchain resize.
    Rhi_Texture                                  myDiffuseAtlas{};
    Rhi_Texture                                  myEmissionAtlas{};
    Rhi_Buffer                                   myNodes{};
    Rhi_Buffer                                   myMaterialIds{};
    Rhi_Buffer                                   myMaterials{};
    std::array< Rhi_Buffer, kDdgiTrianglePages > myTriangles{};
    Rhi_Pipeline                                 myBakePipeline{};
    Rhi_PipelineLayout                           myBakeLayout{};
    Rhi_DescriptorSetLayout                      myBakeSetLayout{};
    Rhi_DescriptorPool                           myBakePool{};
    std::vector< MaterialBake >                  myMaterialBakes;
    bool                                         mySceneReady     = false;
    bool                                         myMaterialsBaked = false;
    uint32_t                                     myAtlasWidth     = 0;
    uint32_t                                     myAtlasHeight    = 0;
    bool                                         myPipelineReady  = false;
    bool                                         myImagesReady    = false;
    bool                                         mySetsAllocated  = false;
};

struct PipelineInitDesc {
    const void* mySpirvCode      = nullptr;
    size_t      mySpirvBytes     = 0;
    const void* myBakeSpirvCode  = nullptr;
    size_t      myBakeSpirvBytes = 0;
    uint32_t    myFramesInFlight = kMaxFramesInFlight;
};

// Probe cells: width = X * Y, height = Z; irradiance uses 8x8 and distance 16x16 tiles.
struct ImageInitDesc {
    uint32_t myProbeCountX = 0;
    uint32_t myProbeCountY = 0;
    uint32_t myProbeCountZ = 0;
};

struct DescriptorUpdateDesc {
    Rhi_Texture mySky{};  // borrowed environment view; update before command recording
    uint32_t    myFramesInFlight = kMaxFramesInFlight;
};

[[nodiscard]] bool CreatePipeline( Rhi_Device& aDevice, const PipelineInitDesc& aDesc, PassState& aState );

[[nodiscard]] bool CreateOrRecreateImages( Rhi_Device& aDevice, const ImageInitDesc& aDesc, PassState& aState );

void UpdateDescriptors( Rhi_Device& aDevice, const DescriptorUpdateDesc& aDesc, PassState& aState );
bool UpdateScene( Rhi_Device& aDevice, const Gfx_DdgiScene& aScene, const std::vector< MaterialInput >& aMaterials, PassState& aState );
void RecordMaterialBake( Rhi_CommandList& aCmd, PassState& aState );

void DestroyImages( Rhi_Device& aDevice, PassState& aState );
void DestroyPipeline( Rhi_Device& aDevice, PassState& aState );
void Destroy( Rhi_Device& aDevice, PassState& aState );

void RecordProbeUpdate( Rhi_CommandList& aCmd, const GpuResources& aGpu, const RecordInput& aInput );

}  // namespace Gfx_DdgiPass
