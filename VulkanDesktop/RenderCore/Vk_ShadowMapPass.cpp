// Module: Vk_ShadowMapPass — SPIR-V load + Init/Record orchestration over Gfx_ShadowMapPass.
#include "Vk_ShadowMapPass.h"

#include "../Gfx/Gfx_RenderPacket.h"
#include "../Gfx/Gfx_SceneDrawRecord.h"
#include "../Gfx/Lighting/Gfx_LightingGlobals.h"
#include "../Gfx/Lighting/Gfx_LightingMath.h"
#include "../Gfx/Scene/Gfx_SceneSoA.h"
#include "../Gfx/Shadow/Gfx_ShadowMapPass.h"
#include "../RenderContract/Gpu_DrawTemplate.h"
#include "../RenderContract/Gpu_ObjectData.h"
#include "../RenderContract/Gpu_ShadowObjectData.h"
#include "../Rhi/Rhi_Device.h"
#include "../Rhi/Rhi_Enums.h"
#include "../Util/Util_Loader.h"
#include "../Util/Util_Logger.h"
#include "Vk_DescriptorPolicy.h"
#include "Vk_FrameCmd.h"
#include "Vk_FrameUniformUploader.h"
#include "Vk_Renderer.h"
#include "Vk_RhiBackend.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {

struct ShadowRecordModeResolution {
    Gpu_ShadowRecordMode           myRequested = Gpu_ShadowRecordMode::DirectDynamicUbo;
    Gpu_ShadowRecordMode           myEffective = Gpu_ShadowRecordMode::DirectDynamicUbo;
    Gpu_ShadowRecordFallbackReason myReason    = Gpu_ShadowRecordFallbackReason::None;
};

ShadowRecordModeResolution ResolveShadowRecordMode( const Gfx_LightingSettings& aSettings, bool aObjectTableAvailable, bool aIndirectCpuAvailable,
                                                    bool aIndirectCountSupported ) {
    ShadowRecordModeResolution resolution{};
    resolution.myRequested = aSettings.myShadowRecordMode;
    switch ( aSettings.myShadowRecordMode ) {
    case Gpu_ShadowRecordMode::DirectDynamicUbo:
        resolution.myEffective = Gpu_ShadowRecordMode::DirectDynamicUbo;
        resolution.myReason    = Gpu_ShadowRecordFallbackReason::None;
        break;
    case Gpu_ShadowRecordMode::DirectObjectTable:
        resolution.myEffective = aObjectTableAvailable ? Gpu_ShadowRecordMode::DirectObjectTable : Gpu_ShadowRecordMode::DirectDynamicUbo;
        resolution.myReason    = aObjectTableAvailable ? Gpu_ShadowRecordFallbackReason::None : Gpu_ShadowRecordFallbackReason::ObjectTableMissing;
        break;
    case Gpu_ShadowRecordMode::IndirectCpu:
        resolution.myEffective = aObjectTableAvailable && aIndirectCpuAvailable ? Gpu_ShadowRecordMode::IndirectCpu
                                 : aObjectTableAvailable                        ? Gpu_ShadowRecordMode::DirectObjectTable
                                                                                : Gpu_ShadowRecordMode::DirectDynamicUbo;
        resolution.myReason    = aObjectTableAvailable && aIndirectCpuAvailable ? Gpu_ShadowRecordFallbackReason::None : Gpu_ShadowRecordFallbackReason::IndirectCpuMissing;
        break;
    case Gpu_ShadowRecordMode::IndirectGpuShared:
    case Gpu_ShadowRecordMode::IndirectGpuCascade:
        resolution.myEffective = aObjectTableAvailable && aIndirectCpuAvailable ? Gpu_ShadowRecordMode::IndirectCpu
                                 : aObjectTableAvailable                        ? Gpu_ShadowRecordMode::DirectObjectTable
                                                                                : Gpu_ShadowRecordMode::DirectDynamicUbo;
        resolution.myReason    = aIndirectCountSupported ? Gpu_ShadowRecordFallbackReason::IndirectGpuMissing : Gpu_ShadowRecordFallbackReason::IndirectCountUnsupported;
        break;
    default:
        resolution.myEffective = Gpu_ShadowRecordMode::DirectDynamicUbo;
        resolution.myReason    = Gpu_ShadowRecordFallbackReason::ObjectTableMissing;
        break;
    }
    return resolution;
}

constexpr char kShadowVertSpv[]            = "VulkanDesktop/Shader_Generated/ShadowMapVert.spv";
constexpr char kShadowObjectTableVertSpv[] = "VulkanDesktop/Shader_Generated/ShadowMapObjectTableVert.spv";
constexpr char kShadowFragSpv[]            = "VulkanDesktop/Shader_Generated/ShadowMapFrag.spv";
constexpr char kShadowBindlessFragSpv[]    = "VulkanDesktop/Shader_Generated/ShadowMapFrag_Bindless.spv";

Rhi_Format MapDepthFormat( VkFormat aFormat ) {
    switch ( aFormat ) {
    case VK_FORMAT_D32_SFLOAT:
        return Rhi_Format::D32_Sfloat;
    case VK_FORMAT_D32_SFLOAT_S8_UINT:
        return Rhi_Format::D32_Sfloat_S8_Uint;
    case VK_FORMAT_D24_UNORM_S8_UINT:
        return Rhi_Format::D24_Unorm_S8_Uint;
    default:
        return Rhi_Format::Undefined;
    }
}

std::vector< char > LoadSpirvBytes( const std::string& aPath ) {
    std::ifstream file( aPath, std::ios::ate | std::ios::binary );
    if ( !file.is_open() ) {
        throw std::runtime_error( "Vk_ShadowMapPass: failed to open shader " + aPath );
    }
    const size_t        fileSize = static_cast< size_t >( file.tellg() );
    std::vector< char > buffer( fileSize );
    file.seekg( 0 );
    file.read( buffer.data(), static_cast< std::streamsize >( fileSize ) );
    return buffer;
}

void CreateShadowResources( Vk_Renderer& aCore ) {
    if ( !aCore.myGfxRhiDevice ) {
        throw std::runtime_error( "Vk_ShadowMapPass: myGfxRhiDevice required for Gfx Init" );
    }

    const Rhi_Format depthFormat = MapDepthFormat( aCore.Rhi().FindDepthFormat() );
    if ( depthFormat == Rhi_Format::Undefined ) {
        throw std::runtime_error( "Vk_ShadowMapPass: unsupported depth format" );
    }

    const bool                bindless            = aCore.myRhi.myDeviceCtx.myMaterialPath == Vk_RenderMaterialPath::Bindless;
    const std::string         vertPath            = UtilLoader::ResolvePath( aCore.EngineConfig(), kShadowVertSpv );
    const std::string         objectTableVertPath = UtilLoader::ResolvePath( aCore.EngineConfig(), kShadowObjectTableVertSpv );
    const std::string         fragPath            = UtilLoader::ResolvePath( aCore.EngineConfig(), bindless ? kShadowBindlessFragSpv : kShadowFragSpv );
    const std::vector< char > vertSpv             = LoadSpirvBytes( vertPath );
    const std::vector< char > objectTableVertSpv  = LoadSpirvBytes( objectTableVertPath );
    const std::vector< char > fragSpv             = LoadSpirvBytes( fragPath );

    // Keep an array view even for one active cascade, and allow live 1–4 cascade tuning.
    const uint32_t cascadeCount = Gfx_ShadowMapPass::kMaxCascades;

    Gfx_ShadowMapPass::ResourcesInitDesc desc{};
    desc.myDepthFormat  = depthFormat;
    desc.myMapSize      = Gfx_ShadowMapPass::kMapSizePreferred;
    desc.myCascadeCount = cascadeCount;
    // Borrow scene layouts for both shadow pipelines.
    desc.myObjectSetLayout = RhiVulkan::DescriptorSetLayoutAdopt( aCore.myGfxRhiDevice, aCore.mySceneGpuCtx.myObjectSetLayout );
    desc.myMaterialSetLayout =
        RhiVulkan::DescriptorSetLayoutAdopt( aCore.myGfxRhiDevice, bindless ? aCore.mySceneGpuCtx.myBindlessMaterialSetLayout : aCore.mySceneGpuCtx.myMaterialSetLayout );
    std::array< Rhi_Buffer, MAX_FRAMES_IN_FLIGHT > shadowObjectBuffers{};
    for ( uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i ) {
        shadowObjectBuffers[ i ] = RhiVulkan::BufferAdopt( aCore.myGfxRhiDevice, aCore.myFrameCtx.myFrameDatas[ i ].myShadowObjectBuffer.myBuffer );
    }
    desc.myShadowObjectBuffers       = shadowObjectBuffers.data();
    desc.myFramesInFlight            = MAX_FRAMES_IN_FLIGHT;
    desc.myVertSpirv                 = vertSpv.data();
    desc.myVertSpirvBytes            = vertSpv.size();
    desc.myObjectTableVertSpirv      = objectTableVertSpv.data();
    desc.myObjectTableVertSpirvBytes = objectTableVertSpv.size();
    desc.myFragSpirv                 = fragSpv.data();
    desc.myFragSpirvBytes            = fragSpv.size();

    const bool created = Gfx_ShadowMapPass::CreateResources( aCore.myGfxRhiDevice, desc, aCore.myPasses.myShadowMapState.myGfx );
    Rhi::DeviceDestroyDescriptorSetLayout( aCore.myGfxRhiDevice, desc.myObjectSetLayout );
    Rhi::DeviceDestroyDescriptorSetLayout( aCore.myGfxRhiDevice, desc.myMaterialSetLayout );
    for ( Rhi_Buffer& buffer : shadowObjectBuffers ) {
        Rhi::DeviceDestroyBuffer( aCore.myGfxRhiDevice, buffer );
    }
    if ( !created ) {
        throw std::runtime_error( "Vk_ShadowMapPass: Gfx CreateResources failed" );
    }

    aCore.myPasses.myShadowMapState.myMapSizeActual = aCore.myPasses.myShadowMapState.myGfx.myMapSize;
    UtilLogger::Info( "PIPELINE", "ShadowMap CSM pass created (" + std::to_string( aCore.myPasses.myShadowMapState.myMapSizeActual ) + "x"
                                      + std::to_string( aCore.myPasses.myShadowMapState.myMapSizeActual ) + " x" + std::to_string( cascadeCount ) + " cascades)." );
}

VkImage ShadowDepthImage( Vk_Renderer& aCore ) {
    return RhiVulkan::TextureGetVkImage( aCore.myGfxRhiDevice, aCore.myPasses.myShadowMapState.myGfx.myDepth );
}

VkImageLayout ShadowDepthLayout( Vk_Renderer& aCore ) {
    return RhiVulkan::TextureGetVkLayout( aCore.myGfxRhiDevice, aCore.myPasses.myShadowMapState.myGfx.myDepth );
}

void NoteShadowDepthLayout( Vk_Renderer& aCore, VkImageLayout aLayout ) {
    RhiVulkan::TextureNoteVkLayout( aCore.myGfxRhiDevice, aCore.myPasses.myShadowMapState.myGfx.myDepth, aLayout );
}

uint32_t ShadowArrayLayerCount( Vk_Renderer& aCore ) {
    return std::max( 1u, aCore.myPasses.myShadowMapState.myGfx.myCascadeCount );
}

VkImageMemoryBarrier MakeShadowDepthBarrier( VkImage aImage, VkImageLayout aOldLayout, VkImageLayout aNewLayout, VkAccessFlags aSrcAccess, VkAccessFlags aDstAccess,
                                             uint32_t aLayerCount ) {
    VkImageMemoryBarrier barrier{};
    barrier.sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout           = aOldLayout;
    barrier.newLayout           = aNewLayout;
    barrier.srcAccessMask       = aSrcAccess;
    barrier.dstAccessMask       = aDstAccess;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image               = aImage;
    barrier.subresourceRange    = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, aLayerCount };
    return barrier;
}

void CmdTransitionShadowDepth( Vk_Renderer& aCore, VkCommandBuffer aCommandBuffer, VkImageLayout aNewLayout, VkPipelineStageFlags aDstStageMask, VkAccessFlags aDstAccess ) {
    const VkImageLayout oldLayout = ShadowDepthLayout( aCore );
    if ( oldLayout == aNewLayout && aDstAccess == 0 ) {
        return;
    }

    const uint32_t layerCount = ShadowArrayLayerCount( aCore );

    VkPipelineStageFlags srcStage  = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    VkAccessFlags        srcAccess = 0;
    if ( oldLayout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL ) {
        srcStage  = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
        srcAccess = VK_ACCESS_SHADER_READ_BIT;
    }
    else if ( oldLayout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL ) {
        srcStage  = VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        srcAccess = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    }

    const VkImageMemoryBarrier barrier = MakeShadowDepthBarrier( ShadowDepthImage( aCore ), oldLayout, aNewLayout, srcAccess, aDstAccess, layerCount );
    vkCmdPipelineBarrier( aCommandBuffer, srcStage, aDstStageMask, 0, 0, nullptr, 0, nullptr, 1, &barrier );
    NoteShadowDepthLayout( aCore, aNewLayout );
}

}  // namespace

namespace Vk_ShadowMapPass {

void Destroy( Vk_Renderer& aCore ) {
    if ( !aCore.myPasses.myShadowMapState.myInitialized ) {
        return;
    }
    if ( aCore.myGfxRhiDevice ) {
        Gfx_ShadowMapPass::DestroyResources( aCore.myGfxRhiDevice, aCore.myPasses.myShadowMapState.myGfx );
    }
    aCore.myPasses.myShadowMapState.myInitialized = false;
}

void CmdBarrierForDeferredRead( Vk_Renderer& aCore, VkCommandBuffer aCommandBuffer ) {
    if ( !aCore.myPasses.myShadowMapState.myInitialized || !aCore.myGfxRhiDevice ) {
        return;
    }

    const VkImageLayout        depthLayout  = ShadowDepthLayout( aCore );
    const VkPipelineStageFlags shaderStages = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;

    if ( depthLayout == VK_IMAGE_LAYOUT_UNDEFINED ) {
        CmdTransitionShadowDepth( aCore, aCommandBuffer, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, shaderStages, VK_ACCESS_SHADER_READ_BIT );
        return;
    }

    const glm::vec3 sunDir = glm::normalize( glm::vec3( aCore.myEnvironmentData.mySunlightDirection ) );
    if ( !Gfx_LightingMath::Gfx_ShouldCompareDirectionalShadows( aCore.myLightingSettings.myShadowsEnabled, sunDir ) ) {
        return;
    }

    if ( depthLayout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL ) {
        const VkImageMemoryBarrier barrier = MakeShadowDepthBarrier( ShadowDepthImage( aCore ), depthLayout, depthLayout, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                                                                     VK_ACCESS_SHADER_READ_BIT, ShadowArrayLayerCount( aCore ) );
        vkCmdPipelineBarrier( aCommandBuffer, VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT, shaderStages, 0, 0, nullptr, 0, nullptr,
                              1, &barrier );
        return;
    }

    CmdTransitionShadowDepth( aCore, aCommandBuffer, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, shaderStages, VK_ACCESS_SHADER_READ_BIT );
}

void Init( Vk_Renderer& aCore ) {
    if ( aCore.myPasses.myShadowMapState.myInitialized ) {
        return;
    }
    if ( aCore.mySceneGpuCtx.myObjectSetLayout == VK_NULL_HANDLE ) {
        throw std::runtime_error( "Vk_ShadowMapPass::Init requires object descriptor layout" );
    }
    CreateShadowResources( aCore );
    aCore.myPasses.myShadowMapState.myInitialized = true;
}

void RecordDraw( Vk_Renderer& aCore, VkCommandBuffer aCommandBuffer, const Gfx_PassDrawPacket& aCasterPass, bool aEmitDebugLabels ) {
    if ( !aCore.myPasses.myShadowMapState.myInitialized || !aCore.myGfxRhiDevice ) {
        return;
    }

    const auto         recordStart          = std::chrono::steady_clock::now();
    Vk_ShadowMapState& state                = aCore.myPasses.myShadowMapState;
    const auto&        gfx                  = state.myGfx;
    const auto&        device               = aCore.myRhi.myDeviceCtx;
    const auto&        scene                = aCore.mySceneGpuCtx;
    const uint32_t     frameIndex           = aCore.myFrameCtx.myCurrentFrame;
    Vk_FrameData&      frame                = aCore.myFrameCtx.myFrameDatas[ frameIndex ];
    const bool         objectTableAvailable = gfx.myObjectTablePipeline && frame.myShadowObjectMapped != nullptr && frame.myInstanceSlabMapped != nullptr
                                      && frameIndex < gfx.myObjectTableSets.size() && aCasterPass.myDraws.size() <= VkDescriptorPolicy::kMaxInstanceSlabEntries;
    const bool indirectCpuAvailable = device.myDrawIndirectFirstInstance && frame.myShadowIndirectMapped != nullptr && frame.myShadowIndirectBuffer.myBuffer != VK_NULL_HANDLE;
    const auto modeResolution =
        ResolveShadowRecordMode( aCore.myLightingSettings, objectTableAvailable, indirectCpuAvailable, Rhi::DeviceSupportsDrawIndexedIndirectCount( aCore.myGfxRhiDevice ) );
    static_assert( Gfx_ShadowMapPass::kMaxCascades == kGpuMaxShadowCascades );
    std::array< uint32_t, kGpuMaxShadowCascades > commandCounts{};

    const glm::vec3 sunDir = glm::normalize( glm::vec3( aCore.myEnvironmentData.mySunlightDirection ) );
    if ( !Gfx_LightingMath::Gfx_ShouldCompareDirectionalShadows( aCore.myLightingSettings.myShadowsEnabled, sunDir ) ) {
        aCore.myFrameStats.SetShadowRecordMetrics( modeResolution.myRequested, modeResolution.myEffective, Gpu_ShadowRecordFallbackReason::ShadowsDisabled, 0u, 0u, 0u,
                                                   commandCounts );
        Vk_FrameUniformUploader::UpdateLightingGlobalsFromScene( aCore, frameIndex );
        return;
    }

    // Bind before adopting so the early-out path cannot leak per-frame table entries.
    Vk_FrameCmd::Scope frameCmd = Vk_FrameCmd::Bind( aCore, aCommandBuffer );
    if ( !frameCmd ) {
        return;
    }

    state.myCsmSetup              = Gfx_LightingMath::Gfx_ComputeCsmSetup( sunDir, aCore.GetShadowCasterBounds(), aCore.myPrimaryCamera.myEye, aCore.myPrimaryCamera.myView,
                                                                           Vk_FrameUniformUploader::BuildCsmParams( aCore ), state.myMapSizeActual );
    const auto&    csmSetup       = state.myCsmSetup;
    const uint32_t cascadeCount   = std::clamp( static_cast< uint32_t >( csmSetup.myCascadeSplits.w ), 1u, gfx.myCascadeCount );
    const bool     useObjectTable = modeResolution.myEffective != Gpu_ShadowRecordMode::DirectDynamicUbo;
    const bool     useIndirect    = modeResolution.myEffective == Gpu_ShadowRecordMode::IndirectCpu;
    const bool     bindless       = device.myMaterialPath == Vk_RenderMaterialPath::Bindless;
    auto* const    shadowObjects  = static_cast< Gpu_ShadowObjectData* >( frame.myShadowObjectMapped );
    auto* const    shadowCommands = static_cast< Gpu_DrawIndirectCommand* >( frame.myShadowIndirectMapped );
    const auto*    instanceSlab   = static_cast< const char* >( frame.myInstanceSlabMapped );

    // Adopt once per mesh so adjacent draws share RHI handles and can be batched.
    std::vector< Gfx_SceneDrawRecord::MeshBinding > meshes( scene.myResourceTables.GetMeshCount() );
    std::vector< Rhi_DescriptorSet >                materialSets( bindless ? 1u : scene.myMaterialDescriptorSets.size() );
    std::vector< Gfx_ShadowMapPass::DrawItem >      draws;
    draws.reserve( aCasterPass.myDraws.size() );
    uint32_t meshGroups = 0;
    for ( const Gfx_DrawInstance& draw : aCasterPass.myDraws ) {
        Gfx_ShadowMapPass::DrawItem item{};
        if ( aCore.myBoundSceneSoA != nullptr && draw.myEntityIndex < aCore.myBoundSceneSoA->GetSlotCount() ) {
            const Gfx_Bounds& bounds = aCore.myBoundSceneSoA->GetBounds( draw.myEntityIndex );
            item.myCascadeMask       = 0;
            for ( uint32_t cascade = 0; cascade < cascadeCount; ++cascade ) {
                if ( Gfx_LightingMath::Gfx_BoundsOverlapsLightClip( csmSetup.myLightViewProj[ cascade ], bounds ) ) {
                    item.myCascadeMask |= 1u << cascade;
                }
            }
            if ( item.myCascadeMask == 0u ) {
                continue;
            }
        }

        auto& mesh = meshes.at( draw.myMeshId );
        if ( !mesh.myVertexBuffer ) {
            const Vk_MeshResource& resource = scene.myResourceTables.GetMesh( draw.myMeshId );
            mesh.myVertexBuffer             = RhiVulkan::BufferAdopt( aCore.myGfxRhiDevice, resource.myVertexBuffer.myBuffer );
            mesh.myIndexBuffer              = RhiVulkan::BufferAdopt( aCore.myGfxRhiDevice, resource.myIndexBuffer.myBuffer );
            mesh.myIndexCount               = resource.myIndexCount;
        }
        auto& materialSet = materialSets.at( bindless ? 0u : draw.myMaterialId );
        if ( !materialSet ) {
            materialSet =
                RhiVulkan::DescriptorSetAdopt( aCore.myGfxRhiDevice, bindless ? scene.myBindlessDescriptorSet : scene.myMaterialDescriptorSets[ draw.myMaterialId ] );
        }
        item.myVertexBuffer  = mesh.myVertexBuffer;
        item.myIndexBuffer   = mesh.myIndexBuffer;
        item.myIndexCount    = mesh.myIndexCount;
        item.myDynamicOffset = draw.myInstanceDataOffset;
        item.myMaterialIndex = draw.myMaterialId;
        item.myMaterialSet   = materialSet;

        const uint32_t slot = static_cast< uint32_t >( draws.size() );
        if ( useObjectTable ) {
            const auto* objectData        = reinterpret_cast< const Gpu_ObjectData* >( instanceSlab + draw.myInstanceDataOffset );
            shadowObjects[ slot ].myModel = objectData->model;
        }
        if ( useIndirect ) {
            if ( draws.empty() || draws.back().myVertexBuffer.myId != item.myVertexBuffer.myId || draws.back().myMaterialIndex != item.myMaterialIndex ) {
                ++meshGroups;
            }
            shadowCommands[ slot ] = Gpu_DrawIndirectCommand{ mesh.myIndexCount, 1u, 0u, 0, slot };
        }
        draws.push_back( item );
    }

    if ( useObjectTable && !draws.empty() ) {
        vmaFlushAllocation( device.myAllocator, frame.myShadowObjectBuffer.myAllocation, 0, draws.size() * sizeof( Gpu_ShadowObjectData ) );
        if ( useIndirect ) {
            vmaFlushAllocation( device.myAllocator, frame.myShadowIndirectBuffer.myAllocation, 0, draws.size() * sizeof( Gpu_DrawIndirectCommand ) );
        }
    }

    Gfx_ShadowMapPass::GpuResources gpu{};
    gpu.myPipeline   = useObjectTable ? gfx.myObjectTablePipeline : gfx.myPipeline;
    gpu.myLayout     = useObjectTable ? gfx.myObjectTableLayout : gfx.myLayout;
    gpu.myObjectSet  = useObjectTable ? gfx.myObjectTableSets[ frameIndex ] : RhiVulkan::DescriptorSetAdopt( aCore.myGfxRhiDevice, frame.myObjectDescriptor );
    gpu.myRecordMode = useIndirect      ? Gfx_ShadowMapPass::RecordMode::IndirectCpu
                       : useObjectTable ? Gfx_ShadowMapPass::RecordMode::DirectObjectTable
                                        : Gfx_ShadowMapPass::RecordMode::DirectDynamicUbo;
    gpu.myRenderPass = gfx.myRenderPass;

    Gfx_ShadowMapPass::RecordInput input{};
    input.myDepthBiasConstant = csmSetup.myDepthBiasConstant;
    input.myDepthBiasSlope    = csmSetup.myDepthBiasSlope;
    input.myMapSize           = state.myMapSizeActual;
    input.myDebugLabels       = aEmitDebugLabels;
    input.myDraws             = draws.data();
    input.myDrawCount         = static_cast< uint32_t >( draws.size() );
    if ( useIndirect ) {
        input.myIndirectBuffer   = RhiVulkan::BufferAdopt( aCore.myGfxRhiDevice, frame.myShadowIndirectBuffer.myBuffer );
        input.myMaxIndirectCount = device.myMultiDrawIndirect ? device.myPhysicalDeviceProperties.limits.maxDrawIndirectCount : 1u;
    }

    CmdTransitionShadowDepth( aCore, aCommandBuffer, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                              VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                              VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT );

    uint64_t shadowIndexCount = 0;
    uint32_t shadowDrawCalls  = 0;
    for ( uint32_t cascade = 0; cascade < cascadeCount; ++cascade ) {
        gpu.myFramebuffer     = gfx.myFramebuffers[ cascade ];
        input.myLightViewProj = csmSetup.myLightViewProj[ cascade ];
        input.myCascadeBit    = 1u << cascade;

        char cascadeLabel[ 32 ]{};
        if ( aEmitDebugLabels ) {
            snprintf( cascadeLabel, sizeof( cascadeLabel ), "Pass=ShadowMap C%u", cascade );
            input.myCascadeDebugName = cascadeLabel;
        }

        const auto stats         = Gfx_ShadowMapPass::Record( frameCmd.Get(), gpu, input );
        commandCounts[ cascade ] = stats.myCommandCount;
        shadowIndexCount += stats.myIndexCount;
        shadowDrawCalls += stats.myDrawCalls;
    }
    // Only active layers were rendered. Transition unused layers too, so the sampled array
    // has one valid layout across its entire descriptor subresource range.
    if ( cascadeCount < gfx.myCascadeCount ) {
        VkImageMemoryBarrier unused =
            MakeShadowDepthBarrier( ShadowDepthImage( aCore ), VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
                                    VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, gfx.myCascadeCount - cascadeCount );
        unused.subresourceRange.baseArrayLayer = cascadeCount;
        vkCmdPipelineBarrier( aCommandBuffer, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                              VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &unused );
    }
    NoteShadowDepthLayout( aCore, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL );

    if ( input.myIndirectBuffer ) {
        Rhi::DeviceDestroyBuffer( aCore.myGfxRhiDevice, input.myIndirectBuffer );
    }
    if ( !useObjectTable ) {
        Rhi::DeviceDestroyDescriptorSet( aCore.myGfxRhiDevice, gpu.myObjectSet );
    }
    for ( auto& materialSet : materialSets ) {
        Rhi::DeviceDestroyDescriptorSet( aCore.myGfxRhiDevice, materialSet );
    }
    for ( auto& mesh : meshes ) {
        Rhi::DeviceDestroyBuffer( aCore.myGfxRhiDevice, mesh.myVertexBuffer );
        Rhi::DeviceDestroyBuffer( aCore.myGfxRhiDevice, mesh.myIndexBuffer );
    }

    Vk_FrameUniformUploader::UpdateLightingGlobals( aCore, frameIndex, csmSetup );
    const uint32_t candidates = static_cast< uint32_t >( aCasterPass.myDraws.size() );
    const auto&    first      = csmSetup.myCascades[ 0 ];
    aCore.myFrameStats.SetShadowCasterCullMetrics( candidates, candidates - input.myDrawCount );
    aCore.myFrameStats.SetShadowMapMetrics( state.myMapSizeActual, cascadeCount, input.myDrawCount, shadowIndexCount, first.myOrthoWidth, first.myOrthoHeight,
                                            first.myWorldTexelSize );
    aCore.myFrameStats.SetShadowRecordMetrics( modeResolution.myRequested, modeResolution.myEffective, modeResolution.myReason, useObjectTable ? input.myDrawCount : 0u,
                                               useIndirect ? input.myDrawCount : 0u, meshGroups, commandCounts );
    aCore.myFrameStats.myDrawCalls += shadowDrawCalls;
    aCore.myFrameStats.myShadowDrawCalls += shadowDrawCalls;
    aCore.myFrameStats.myShadowRecordMs += std::chrono::duration< float, std::milli >( std::chrono::steady_clock::now() - recordStart ).count();
}

}  // namespace Vk_ShadowMapPass
