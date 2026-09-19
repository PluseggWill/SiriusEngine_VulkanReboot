// Module: Vk_ShadowMapPass — SPIR-V load + Init/Record orchestration over Gfx_ShadowMapPass.
#include "Vk_ShadowMapPass.h"

#include "../Gfx/Gfx_RenderPacket.h"
#include "../Gfx/Lighting/Gfx_LightingGlobals.h"
#include "../Gfx/Shadow/Gfx_ShadowMapPass.h"
#include "../Util/Util_Loader.h"
#include "../Util/Util_Logger.h"
#include "Vk_DescriptorPolicy.h"
#include "Vk_FrameCmd.h"
#include "Vk_FrameUniformUploader.h"
#include "Vk_Renderer.h"
#include "Vk_RhiBackend.h"

#include "../Gfx/Scene/Gfx_SceneSoA.h"
#include "../Rhi/Rhi_Enums.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {

constexpr char kShadowVertSpv[]         = "VulkanDesktop/Shader_Generated/ShadowMapVert.spv";
constexpr char kShadowFragSpv[]         = "VulkanDesktop/Shader_Generated/ShadowMapFrag.spv";
constexpr char kShadowBindlessFragSpv[] = "VulkanDesktop/Shader_Generated/ShadowMapFrag_Bindless.spv";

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

    const std::string         vertPath = UtilLoader::ResolvePath( aCore.EngineConfig(), kShadowVertSpv );
    const bool                bindless = aCore.myRhi.myDeviceCtx.myMaterialPath == Vk_RenderMaterialPath::Bindless;
    const std::string         fragPath = UtilLoader::ResolvePath( aCore.EngineConfig(), bindless ? kShadowBindlessFragSpv : kShadowFragSpv );
    const std::vector< char > vertSpv  = LoadSpirvBytes( vertPath );
    const std::vector< char > fragSpv  = LoadSpirvBytes( fragPath );

    // Keep an array view even for one active cascade, and allow live 1–4 cascade tuning.
    const uint32_t cascadeCount = Gfx_ShadowMapPass::kMaxCascades;

    Gfx_ShadowMapPass::ResourcesInitDesc desc{};
    desc.myDepthFormat  = depthFormat;
    desc.myMapSize      = Gfx_ShadowMapPass::kMapSizePreferred;
    desc.myCascadeCount = cascadeCount;
    // Object set layout borrow — only referenced while the shadow pipeline layout is built.
    desc.myObjectSetLayout = RhiVulkan::DescriptorSetLayoutAdopt( aCore.myGfxRhiDevice, aCore.mySceneGpuCtx.myObjectSetLayout );
    desc.myMaterialSetLayout =
        RhiVulkan::DescriptorSetLayoutAdopt( aCore.myGfxRhiDevice, bindless ? aCore.mySceneGpuCtx.myBindlessMaterialSetLayout : aCore.mySceneGpuCtx.myMaterialSetLayout );
    desc.myVertSpirv      = vertSpv.data();
    desc.myVertSpirvBytes = vertSpv.size();
    desc.myFragSpirv      = fragSpv.data();
    desc.myFragSpirvBytes = fragSpv.size();

    const bool created = Gfx_ShadowMapPass::CreateResources( aCore.myGfxRhiDevice, desc, aCore.myPasses.myShadowMapState.myGfx );
    Rhi::DeviceDestroyDescriptorSetLayout( aCore.myGfxRhiDevice, desc.myObjectSetLayout );
    Rhi::DeviceDestroyDescriptorSetLayout( aCore.myGfxRhiDevice, desc.myMaterialSetLayout );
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

Gfx_LightingMath::Gfx_CsmParams BuildCsmParams( const Vk_Renderer& aCore ) {
    Gfx_LightingMath::Gfx_CsmParams params{};
    params.myCascadeCount = std::clamp( aCore.myLightingSettings.myCascadeCount, 1u, Gfx_ShadowMapPass::kMaxCascades );
    // ImGui can raise count without recreating the depth array — never sample past allocated layers.
    if ( aCore.myPasses.myShadowMapState.myInitialized && aCore.myPasses.myShadowMapState.myGfx.myCascadeCount > 0u ) {
        params.myCascadeCount = std::min( params.myCascadeCount, aCore.myPasses.myShadowMapState.myGfx.myCascadeCount );
    }
    params.mySplitLambda = aCore.myLightingSettings.myCascadeSplitLambda;
    // Prefer explicit fly-camera lens; proj extract is fallback only (and must use OpenGL near/far formulas).
    params.myNearPlane  = std::max( 0.01f, aCore.myPrimaryCamera.myNear );
    params.myFarPlane   = std::max( params.myNearPlane + 0.01f, aCore.myPrimaryCamera.myFar );
    params.myFovDegrees = std::max( 1.0f, aCore.myPrimaryCamera.myFov );
    params.myAspect     = std::max( 1e-4f, aCore.myPrimaryCamera.myAspect );
    return params;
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
    // PROVISIONAL record path: O(cascades × draws) CPU binds. See Gfx_ShadowMapPass.h cost model.
    if ( !aCore.myPasses.myShadowMapState.myInitialized || !aCore.myGfxRhiDevice ) {
        return;
    }

    const auto     recordStart = std::chrono::steady_clock::now();
    const uint32_t drawsBefore = aCore.myFrameStats.myDrawCalls;

    const glm::vec3 sunDir = glm::normalize( glm::vec3( aCore.myEnvironmentData.mySunlightDirection ) );
    if ( !Gfx_LightingMath::Gfx_ShouldCompareDirectionalShadows( aCore.myLightingSettings.myShadowsEnabled, sunDir ) ) {
        Vk_FrameUniformUploader::UpdateLightingGlobalsFromScene( aCore, aCore.myFrameCtx.myCurrentFrame );
        return;
    }

    const Gfx_Bounds sceneBounds = aCore.GetShadowCasterBounds();
    const auto       csmParams   = BuildCsmParams( aCore );
    const auto       csmSetup    = Gfx_LightingMath::Gfx_ComputeCsmSetup( sunDir, sceneBounds, aCore.myPrimaryCamera.myEye, aCore.myPrimaryCamera.myView, csmParams,
                                                                          aCore.myPasses.myShadowMapState.myMapSizeActual );

    Vk_ShadowMapState& state = aCore.myPasses.myShadowMapState;
    state.myCsmSetup         = csmSetup;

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
    const bool                       bindless = aCore.myRhi.myDeviceCtx.myMaterialPath == Vk_RenderMaterialPath::Bindless;
    std::vector< Rhi_DescriptorSet > materialSets( bindless ? 1u : aCore.mySceneGpuCtx.myMaterialDescriptorSets.size() );
    for ( const Gfx_BatchRun& batch : aCasterPass.myBatchRuns ) {
        for ( uint32_t drawIndex = 0; drawIndex < batch.myDrawCount; ++drawIndex ) {
            const Gfx_DrawInstance&     draw = aCasterPass.myDraws[ batch.myFirstDrawIndex + drawIndex ];
            const Vk_MeshResource&      mesh = aCore.mySceneGpuCtx.myResourceTables.GetMesh( draw.myMeshId );
            Gfx_ShadowMapPass::DrawItem item{};
            item.myVertexBuffer          = RhiVulkan::BufferAdopt( aCore.myGfxRhiDevice, mesh.myVertexBuffer.myBuffer );
            item.myIndexBuffer           = RhiVulkan::BufferAdopt( aCore.myGfxRhiDevice, mesh.myIndexBuffer.myBuffer );
            item.myIndexCount            = mesh.myIndexCount;
            item.myDynamicOffset         = draw.myInstanceDataOffset;
            const uint32_t materialIndex = bindless ? 0u : draw.myMaterialId;
            if ( !materialSets[ materialIndex ] ) {
                materialSets[ materialIndex ] = RhiVulkan::DescriptorSetAdopt(
                    aCore.myGfxRhiDevice, bindless ? aCore.mySceneGpuCtx.myBindlessDescriptorSet : aCore.mySceneGpuCtx.myMaterialDescriptorSets[ materialIndex ] );
            }
            item.myMaterialSet = materialSets[ materialIndex ];
            if ( aCore.myBoundSceneSoA != nullptr && draw.myEntityIndex < aCore.myBoundSceneSoA->GetSlotCount() ) {
                item.myWorldBounds    = aCore.myBoundSceneSoA->GetBounds( draw.myEntityIndex );
                item.myHasWorldBounds = true;
            }
            draws.push_back( item );
        }
    }

    const auto&                     gfx          = state.myGfx;
    const uint32_t                  cascadeCount = std::clamp( static_cast< uint32_t >( csmSetup.myCascadeSplits.w ), 1u, gfx.myCascadeCount );
    Gfx_ShadowMapPass::GpuResources gpu{};
    gpu.myPipeline   = gfx.myPipeline;
    gpu.myLayout     = gfx.myLayout;
    gpu.myObjectSet  = RhiVulkan::DescriptorSetAdopt( aCore.myGfxRhiDevice, aCore.myFrameCtx.myFrameDatas[ aCore.myFrameCtx.myCurrentFrame ].myObjectDescriptor );
    gpu.myRenderPass = gfx.myRenderPass;

    for ( uint32_t cascade = 0; cascade < cascadeCount; ++cascade ) {
        // One depth-only RP per cascade layer. Same draw list; Record() may skip via light-clip AABB.
        gpu.myFramebuffer = gfx.myFramebuffers[ cascade ];

        Gfx_ShadowMapPass::RecordInput input{};
        input.myLightViewProj     = csmSetup.myLightViewProj[ cascade ];
        input.myDepthBiasConstant = csmSetup.myDepthBiasConstant;
        input.myDepthBiasSlope    = csmSetup.myDepthBiasSlope;
        input.myMapSize           = state.myMapSizeActual;
        input.myDebugLabels       = aEmitDebugLabels;
        input.myDraws             = draws.data();
        input.myDrawCount         = static_cast< uint32_t >( draws.size() );
        input.myDrawCallsOut      = &aCore.myFrameStats.myDrawCalls;
        input.myCascadeIndex      = cascade;

        char cascadeLabel[ 32 ]{};
        if ( aEmitDebugLabels ) {
            snprintf( cascadeLabel, sizeof( cascadeLabel ), "Pass=ShadowMap C%d", cascade );
            input.myCascadeDebugName = cascadeLabel;
        }

        Gfx_ShadowMapPass::Record( frameCmd.Get(), gpu, input );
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

    Rhi::DeviceDestroyDescriptorSet( aCore.myGfxRhiDevice, gpu.myObjectSet );
    for ( auto& materialSet : materialSets ) {
        Rhi::DeviceDestroyDescriptorSet( aCore.myGfxRhiDevice, materialSet );
    }
    for ( Gfx_ShadowMapPass::DrawItem& item : draws ) {
        Rhi::DeviceDestroyBuffer( aCore.myGfxRhiDevice, item.myVertexBuffer );
        Rhi::DeviceDestroyBuffer( aCore.myGfxRhiDevice, item.myIndexBuffer );
    }

    Vk_FrameUniformUploader::UpdateLightingGlobals( aCore, aCore.myFrameCtx.myCurrentFrame, csmSetup );
    aCore.myFrameStats.myShadowDrawCalls += aCore.myFrameStats.myDrawCalls - drawsBefore;
    aCore.myFrameStats.myShadowRecordMs += std::chrono::duration< float, std::milli >( std::chrono::steady_clock::now() - recordStart ).count();
}

}  // namespace Vk_ShadowMapPass
