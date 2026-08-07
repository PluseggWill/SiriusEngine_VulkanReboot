// Module: Vk_ShadowMapPass — SPIR-V load + Init/Record orchestration over Gfx_ShadowMapPass.
#include "Vk_ShadowMapPass.h"

#include "../Gfx/Gfx_RenderPacket.h"
#include "../Gfx/Lighting/Gfx_LightingGlobals.h"
#include "../Gfx/Lighting/Gfx_LightingMath.h"
#include "../Gfx/Shadow/Gfx_ShadowMapPass.h"
#include "../RenderContract/Gpu_DrawTemplate.h"
#include "../RenderContract/Gpu_ObjectData.h"
#include "../RenderContract/Gpu_ShadowObjectData.h"
#include "../Util/Util_Loader.h"
#include "../Util/Util_Logger.h"
#include "Vk_DescriptorPolicy.h"
#include "Vk_FrameCmd.h"
#include "Vk_FrameUniformUploader.h"
#include "Vk_Renderer.h"
#include "Vk_RhiBackend.h"

#include "../Rhi/Rhi_Device.h"
#include "../Rhi/Rhi_Enums.h"

#include <array>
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

    const Rhi_Format depthFormat = MapDepthFormat( aCore.FindDepthFormat() );
    if ( depthFormat == Rhi_Format::Undefined ) {
        throw std::runtime_error( "Vk_ShadowMapPass: unsupported depth format" );
    }

    const std::string         vertPath            = UtilLoader::ResolvePath( aCore.EngineConfig(), kShadowVertSpv );
    const std::string         objectTableVertPath = UtilLoader::ResolvePath( aCore.EngineConfig(), kShadowObjectTableVertSpv );
    const std::string         fragPath            = UtilLoader::ResolvePath( aCore.EngineConfig(), kShadowFragSpv );
    const std::vector< char > vertSpv             = LoadSpirvBytes( vertPath );
    const std::vector< char > objectTableVertSpv  = LoadSpirvBytes( objectTableVertPath );
    const std::vector< char > fragSpv             = LoadSpirvBytes( fragPath );

    Gfx_ShadowMapPass::ResourcesInitDesc desc{};
    desc.myDepthFormat = depthFormat;
    // Object set layout borrow — only referenced while the shadow pipeline layout is built.
    desc.myObjectSetLayout = RhiVulkan::DescriptorSetLayoutAdopt( aCore.myGfxRhiDevice, aCore.mySceneGpuCtx.myObjectSetLayout );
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
    for ( Rhi_Buffer& buffer : shadowObjectBuffers ) {
        Rhi::DeviceDestroyBuffer( aCore.myGfxRhiDevice, buffer );
    }
    if ( !created ) {
        throw std::runtime_error( "Vk_ShadowMapPass: Gfx CreateResources failed" );
    }

    UtilLogger::Info( "PIPELINE", "ShadowMap directional atlas created (" + std::to_string( Gfx_ShadowMapPass::kAtlasSize ) + "x"
                                      + std::to_string( Gfx_ShadowMapPass::kAtlasSize ) + ", cascades=" + std::to_string( Gfx_ShadowMapPass::kCascadeCount ) + ")." );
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

VkImageMemoryBarrier MakeShadowDepthBarrier( VkImage aImage, VkImageLayout aOldLayout, VkImageLayout aNewLayout, VkAccessFlags aSrcAccess, VkAccessFlags aDstAccess ) {
    VkImageMemoryBarrier barrier{};
    barrier.sType            = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout        = aOldLayout;
    barrier.newLayout        = aNewLayout;
    barrier.srcAccessMask    = aSrcAccess;
    barrier.dstAccessMask    = aDstAccess;
    barrier.image            = aImage;
    barrier.subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 };
    return barrier;
}

void CmdTransitionShadowDepth( Vk_Renderer& aCore, VkCommandBuffer aCommandBuffer, VkImageLayout aNewLayout, VkPipelineStageFlags aDstStageMask, VkAccessFlags aDstAccess ) {
    const VkImageLayout oldLayout = ShadowDepthLayout( aCore );
    if ( oldLayout == aNewLayout && aDstAccess == 0 ) {
        return;
    }

    VkPipelineStageFlags srcStage  = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    VkAccessFlags        srcAccess = 0;
    if ( oldLayout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL ) {
        srcStage  = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        srcAccess = VK_ACCESS_SHADER_READ_BIT;
    }
    else if ( oldLayout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL ) {
        srcStage  = VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        srcAccess = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    }

    const VkImageMemoryBarrier barrier = MakeShadowDepthBarrier( ShadowDepthImage( aCore ), oldLayout, aNewLayout, srcAccess, aDstAccess );
    vkCmdPipelineBarrier( aCommandBuffer, srcStage, aDstStageMask, 0, 0, nullptr, 0, nullptr, 1, &barrier );
    NoteShadowDepthLayout( aCore, aNewLayout );
}

}  // namespace

namespace Vk_ShadowMapPass {

void Destroy( Vk_Renderer& aCore ) {
    if ( !aCore.myPasses.myShadowMapState.myInitialized ) {
        return;
    }
    if ( aCore.myRhi.myDeviceCtx.myDevice != VK_NULL_HANDLE ) {
        vkDeviceWaitIdle( aCore.myRhi.myDeviceCtx.myDevice );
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
        const VkImageMemoryBarrier barrier =
            MakeShadowDepthBarrier( ShadowDepthImage( aCore ), depthLayout, depthLayout, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT );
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

    Vk_FrameData& frame                = aCore.myFrameCtx.myFrameDatas[ aCore.myFrameCtx.myCurrentFrame ];
    const bool    objectTableAvailable = aCore.myPasses.myShadowMapState.myGfx.myObjectTablePipeline && frame.myShadowObjectMapped != nullptr
                                      && frame.myInstanceSlabMapped != nullptr
                                      && aCore.myFrameCtx.myCurrentFrame < aCore.myPasses.myShadowMapState.myGfx.myObjectTableSets.size();
    const bool indirectCpuAvailable           = objectTableAvailable && frame.myShadowIndirectMapped != nullptr && frame.myShadowIndirectBuffer.myBuffer != VK_NULL_HANDLE;
    const bool indirectCountSupported         = Rhi::DeviceSupportsDrawIndexedIndirectCount( aCore.myGfxRhiDevice );
    ShadowRecordModeResolution modeResolution = ResolveShadowRecordMode( aCore.myLightingSettings, objectTableAvailable, indirectCpuAvailable, indirectCountSupported );
    std::array< uint32_t, kGpuMaxShadowCascades > commandCounts{};

    const glm::vec3 sunDir = glm::normalize( glm::vec3( aCore.myEnvironmentData.mySunlightDirection ) );
    if ( !Gfx_LightingMath::Gfx_ShouldCompareDirectionalShadows( aCore.myLightingSettings.myShadowsEnabled, sunDir ) ) {
        aCore.myFrameStats.SetShadowRecordMetrics( modeResolution.myRequested, modeResolution.myEffective, Gpu_ShadowRecordFallbackReason::ShadowsDisabled, 0u, 0u, 0u,
                                                   commandCounts );
        Vk_FrameUniformUploader::UpdateLightingGlobalsFromScene( aCore, aCore.myFrameCtx.myCurrentFrame );
        return;
    }

    const Gfx_Bounds                                sceneBounds = aCore.GetShadowCasterBounds();
    const Gfx_LightingMath::Gfx_CascadedShadowSetup shadowSetup = Gfx_LightingMath::Gfx_ComputeKhronosCascadedDirectionalShadowSetup(
        sunDir, sceneBounds, aCore.myPrimaryCamera.myView, aCore.myPrimaryCamera.myProj, aCore.myPrimaryCamera.myEye, Gfx_ShadowMapPass::kMapSize,
        aCore.myLightingSettings.myShadowCascadeCount, aCore.myLightingSettings.myShadowMaxDistance, aCore.myLightingSettings.myShadowSplitLambda );

    Vk_ShadowMapState& state  = aCore.myPasses.myShadowMapState;
    state.myCascadeSetup      = shadowSetup;
    state.myLightViewProj     = shadowSetup.myCascades[ 0 ].myLightViewProj;
    state.myDepthBiasConstant = shadowSetup.myCascades[ 0 ].myDepthBiasConstant;
    state.myDepthBiasSlope    = shadowSetup.myCascades[ 0 ].myDepthBiasSlope;

    CmdTransitionShadowDepth( aCore, aCommandBuffer, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                              VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT );

    // Bind before adopting so the early-out path cannot leak per-frame table entries.
    Vk_FrameCmd::Scope frameCmd = Vk_FrameCmd::Bind( aCore, aCommandBuffer );
    if ( !frameCmd ) {
        return;
    }

    // Per-frame borrows of RenderCore-owned mesh buffers; destroyed right after Record.
    std::vector< Gfx_ShadowMapPass::DrawItem > draws;
    draws.reserve( aCasterPass.myDraws.size() );
    uint64_t                                        shadowIndexCount   = 0;
    auto* const                                     shadowObjectBase   = static_cast< Gpu_ShadowObjectData* >( frame.myShadowObjectMapped );
    auto* const                                     shadowIndirectBase = static_cast< Gpu_DrawIndirectCommand* >( frame.myShadowIndirectMapped );
    const char* const                               instanceSlabBase   = static_cast< const char* >( frame.myInstanceSlabMapped );
    uint32_t                                        shadowObjectCount  = 0;
    std::vector< Gfx_ShadowMapPass::IndirectGroup > indirectGroups;
    indirectGroups.reserve( aCasterPass.myBatchRuns.size() );
    bool indirectOverflow = false;
    for ( const Gfx_BatchRun& batch : aCasterPass.myBatchRuns ) {
        for ( uint32_t drawIndex = 0; drawIndex < batch.myDrawCount; ++drawIndex ) {
            const Gfx_DrawInstance&     draw = aCasterPass.myDraws[ batch.myFirstDrawIndex + drawIndex ];
            const Vk_MeshResource&      mesh = aCore.mySceneGpuCtx.myResourceTables.GetMesh( draw.myMeshId );
            Gfx_ShadowMapPass::DrawItem item{};
            item.myVertexBuffer  = RhiVulkan::BufferAdopt( aCore.myGfxRhiDevice, mesh.myVertexBuffer.myBuffer );
            item.myIndexBuffer   = RhiVulkan::BufferAdopt( aCore.myGfxRhiDevice, mesh.myIndexBuffer.myBuffer );
            item.myIndexCount    = mesh.myIndexCount;
            item.myDynamicOffset = draw.myInstanceDataOffset;
            item.myObjectIndex   = shadowObjectCount;
            if ( ( modeResolution.myEffective == Gpu_ShadowRecordMode::DirectObjectTable || modeResolution.myEffective == Gpu_ShadowRecordMode::IndirectCpu )
                 && shadowObjectBase != nullptr && instanceSlabBase != nullptr ) {
                const auto* objectData                        = reinterpret_cast< const Gpu_ObjectData* >( instanceSlabBase + draw.myInstanceDataOffset );
                shadowObjectBase[ shadowObjectCount ].myModel = objectData->model;
            }
            if ( modeResolution.myEffective == Gpu_ShadowRecordMode::IndirectCpu && shadowIndirectBase != nullptr ) {
                if ( shadowObjectCount >= VkDescriptorPolicy::kMaxInstanceSlabEntries ) {
                    indirectOverflow = true;
                }
                else {
                    Gpu_DrawIndirectCommand command{};
                    command.indexCount                      = mesh.myIndexCount;
                    command.instanceCount                   = 1u;
                    command.firstIndex                      = 0u;
                    command.vertexOffset                    = 0;
                    command.firstInstance                   = shadowObjectCount;
                    shadowIndirectBase[ shadowObjectCount ] = command;

                    if ( indirectGroups.empty() || indirectGroups.back().myVertexBuffer.myId != item.myVertexBuffer.myId
                         || indirectGroups.back().myIndexBuffer.myId != item.myIndexBuffer.myId ) {
                        Gfx_ShadowMapPass::IndirectGroup group{};
                        group.myVertexBuffer        = item.myVertexBuffer;
                        group.myIndexBuffer         = item.myIndexBuffer;
                        group.myIndirectOffsetBytes = static_cast< uint64_t >( shadowObjectCount ) * sizeof( Gpu_DrawIndirectCommand );
                        group.myDrawCount           = 1u;
                        indirectGroups.push_back( group );
                    }
                    else {
                        indirectGroups.back().myDrawCount++;
                    }
                }
            }
            ++shadowObjectCount;
            draws.push_back( item );
            shadowIndexCount += static_cast< uint64_t >( mesh.myIndexCount );
        }
    }
    if ( indirectOverflow ) {
        modeResolution.myEffective = objectTableAvailable ? Gpu_ShadowRecordMode::DirectObjectTable : Gpu_ShadowRecordMode::DirectDynamicUbo;
        modeResolution.myReason    = Gpu_ShadowRecordFallbackReason::IndirectCpuMissing;
        indirectGroups.clear();
    }

    aCore.myFrameStats.SetShadowMapMetrics( Gfx_ShadowMapPass::kAtlasSize, shadowSetup.myCascadeCount, static_cast< uint32_t >( draws.size() ),
                                            shadowIndexCount * static_cast< uint64_t >( shadowSetup.myCascadeCount ), shadowSetup.myCascades[ 0 ].myOrthoWidth,
                                            shadowSetup.myCascades[ 0 ].myOrthoHeight, shadowSetup.myCascades[ 0 ].myWorldTexelSize );
    for ( uint32_t i = 0; i < shadowSetup.myCascadeCount && i < commandCounts.size(); ++i ) {
        commandCounts[ i ] = static_cast< uint32_t >( draws.size() );
    }
    const bool     usesObjectTable = modeResolution.myEffective == Gpu_ShadowRecordMode::DirectObjectTable || modeResolution.myEffective == Gpu_ShadowRecordMode::IndirectCpu;
    const uint32_t reportedObjectCount      = usesObjectTable ? shadowObjectCount : 0u;
    const uint32_t reportedIndirectCommands = modeResolution.myEffective == Gpu_ShadowRecordMode::IndirectCpu ? shadowObjectCount : 0u;
    const uint32_t reportedMeshGroups       = modeResolution.myEffective == Gpu_ShadowRecordMode::IndirectCpu ? static_cast< uint32_t >( indirectGroups.size() ) : 0u;
    aCore.myFrameStats.SetShadowRecordMetrics( modeResolution.myRequested, modeResolution.myEffective, modeResolution.myReason, reportedObjectCount, reportedIndirectCommands,
                                               reportedMeshGroups, commandCounts );

    const auto&                     gfx = state.myGfx;
    Gfx_ShadowMapPass::GpuResources gpu{};
    const bool                      useObjectTable = usesObjectTable;
    gpu.myPipeline                                 = useObjectTable ? gfx.myObjectTablePipeline : gfx.myPipeline;
    gpu.myLayout                                   = useObjectTable ? gfx.myObjectTableLayout : gfx.myLayout;
    gpu.myObjectSet                                = useObjectTable
                                                         ? gfx.myObjectTableSets[ aCore.myFrameCtx.myCurrentFrame ]
                                                         : RhiVulkan::DescriptorSetAdopt( aCore.myGfxRhiDevice, aCore.myFrameCtx.myFrameDatas[ aCore.myFrameCtx.myCurrentFrame ].myObjectDescriptor );
    gpu.myRecordMode                               = modeResolution.myEffective == Gpu_ShadowRecordMode::IndirectCpu         ? Gfx_ShadowMapPass::RecordMode::IndirectCpu
                                                     : modeResolution.myEffective == Gpu_ShadowRecordMode::DirectObjectTable ? Gfx_ShadowMapPass::RecordMode::DirectObjectTable
                                                                                                                             : Gfx_ShadowMapPass::RecordMode::DirectDynamicUbo;
    gpu.myRenderPass                               = gfx.myRenderPass;
    gpu.myFramebuffer                              = gfx.myFramebuffer;

    Gfx_ShadowMapPass::RecordInput                            input{};
    std::array< glm::mat4, Gfx_ShadowMapPass::kCascadeCount > cascadeMatrices{};
    std::array< float, Gfx_ShadowMapPass::kCascadeCount >     cascadeBiasConstants{};
    std::array< float, Gfx_ShadowMapPass::kCascadeCount >     cascadeBiasSlopes{};
    for ( uint32_t i = 0; i < shadowSetup.myCascadeCount; ++i ) {
        cascadeMatrices[ i ]      = shadowSetup.myCascades[ i ].myLightViewProj;
        cascadeBiasConstants[ i ] = shadowSetup.myCascades[ i ].myDepthBiasConstant;
        cascadeBiasSlopes[ i ]    = shadowSetup.myCascades[ i ].myDepthBiasSlope;
    }
    input.myLightViewProj      = cascadeMatrices.data();
    input.myDepthBiasConstants = cascadeBiasConstants.data();
    input.myDepthBiasSlopes    = cascadeBiasSlopes.data();
    input.myCascadeCount       = shadowSetup.myCascadeCount;
    input.myDebugLabels        = aEmitDebugLabels;
    input.myDraws              = draws.data();
    input.myDrawCount          = static_cast< uint32_t >( draws.size() );
    Rhi_Buffer shadowIndirectBuffer{};
    if ( modeResolution.myEffective == Gpu_ShadowRecordMode::IndirectCpu ) {
        shadowIndirectBuffer       = RhiVulkan::BufferAdopt( aCore.myGfxRhiDevice, frame.myShadowIndirectBuffer.myBuffer );
        input.myIndirectBuffer     = shadowIndirectBuffer;
        input.myIndirectGroups     = indirectGroups.data();
        input.myIndirectGroupCount = static_cast< uint32_t >( indirectGroups.size() );
    }
    input.myDrawCallsOut = &aCore.myFrameStats.myDrawCalls;

    Gfx_ShadowMapPass::Record( frameCmd.Get(), gpu, input );

    if ( shadowIndirectBuffer ) {
        Rhi::DeviceDestroyBuffer( aCore.myGfxRhiDevice, shadowIndirectBuffer );
    }

    if ( !useObjectTable ) {
        Rhi::DeviceDestroyDescriptorSet( aCore.myGfxRhiDevice, gpu.myObjectSet );
    }
    for ( Gfx_ShadowMapPass::DrawItem& item : draws ) {
        Rhi::DeviceDestroyBuffer( aCore.myGfxRhiDevice, item.myVertexBuffer );
        Rhi::DeviceDestroyBuffer( aCore.myGfxRhiDevice, item.myIndexBuffer );
    }

    Vk_FrameUniformUploader::UpdateLightingGlobals( aCore, aCore.myFrameCtx.myCurrentFrame, state.myCascadeSetup );
}

}  // namespace Vk_ShadowMapPass
