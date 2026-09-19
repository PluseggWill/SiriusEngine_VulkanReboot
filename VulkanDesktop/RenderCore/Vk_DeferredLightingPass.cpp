// Module: Vk_DeferredLightingPass — FG v0 clustered deferred resolve to swapchain.
// Set 0: G-buffer samplers + ClusterBuild SSBOs (lights, per-frame cluster lists). Layouts/pool/sets/sampler
// and the DDGI atlas now live in Gfx_DeferredLightingPass / Gfx_DdgiPass; this TU keeps SPIR-V load, Vk
// mirrors, cross-pass TextureAdopt/BufferAdopt, and Record orchestration (push constants, DDGI CPU state).
#include "Vk_DeferredLightingPass.h"

#include "../Gfx/Culling/Gfx_Bounds.h"
#include "../Gfx/Culling/Gfx_Lod.h"
#include "../Gfx/Lighting/Gfx_ClusterLighting.h"
#include "../Gfx/Lighting/Gfx_DdgiPass.h"
#include "../Gfx/Lighting/Gfx_DeferredLightingPass.h"
#include "../Gfx/Lighting/Gfx_LightingGlobals.h"
#include "../Gfx/PostEffect/Gfx_AoMethod.h"
#include "../Gfx/PostEffect/Gfx_AoSettings.h"
#include "../Util/Util_Loader.h"
#include "../Util/Util_Logger.h"
#include "Vk_AoPass.h"
#include "Vk_DepthPyramidPass.h"
#include "Vk_FrameCmd.h"
#include "Vk_FrameLimits.h"
#include "Vk_PostProcessPass.h"
#include "Vk_Renderer.h"
#include "Vk_RhiBackend.h"
#include "Vk_ShadowAoSoftPass.h"
#include "Vk_SsrPass.h"

#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

static_assert( MAX_FRAMES_IN_FLIGHT <= static_cast< int >( Gfx_DeferredLightingPass::kMaxFramesInFlight ),
               "Gfx_DeferredLightingPass frame slots must cover MAX_FRAMES_IN_FLIGHT" );
static_assert( MAX_FRAMES_IN_FLIGHT <= static_cast< int >( Gfx_DdgiPass::kMaxFramesInFlight ), "Gfx_DdgiPass frame slots must cover MAX_FRAMES_IN_FLIGHT" );

namespace {

constexpr char kDeferredVertSpv[]    = "VulkanDesktop/Shader_Generated/DeferredLightingVert.spv";
constexpr char kDeferredFragSpv[]    = "VulkanDesktop/Shader_Generated/DeferredLightingFrag.spv";
constexpr char kDdgiProbeUpdateSpv[] = "VulkanDesktop/Shader_Generated/DdgiProbeUpdate.spv";

std::vector< char > LoadSpirvBytes( const std::string& aPath ) {
    std::ifstream file( aPath, std::ios::ate | std::ios::binary );
    if ( !file.is_open() ) {
        throw std::runtime_error( "Vk_DeferredLightingPass: failed to open shader " + aPath );
    }
    const size_t        fileSize = static_cast< size_t >( file.tellg() );
    std::vector< char > buffer( fileSize );
    file.seekg( 0 );
    file.read( buffer.data(), static_cast< std::streamsize >( fileSize ) );
    return buffer;
}

void ClearDdgiCpu( Vk_DeferredLightingState& aState ) {
    aState.myDdgiAtlasReadable = false;
    aState.myDdgiPrevEnabled   = false;
    aState.myDdgiFittedScenePath.clear();
    aState.myDdgiSceneSignature = 0;
    aState.myDdgiRecordedFrame  = UINT64_MAX;
}

bool SceneBoundsValid( const Gfx_Bounds& aBounds ) {
    return aBounds.myMin.x <= aBounds.myMax.x && aBounds.myMin.y <= aBounds.myMax.y && aBounds.myMin.z <= aBounds.myMax.z;
}

void FitDdgiVolumeToSceneBounds( Vk_Renderer& aCore ) {
    const Gfx_Bounds bounds = aCore.GetShadowCasterBounds();
    if ( !SceneBoundsValid( bounds ) ) {
        return;
    }

    const auto&     state = aCore.myPasses.myDeferredLightingState;
    const glm::vec3 intervals =
        glm::vec3( glm::max( glm::uvec3( state.myDdgiProbeCountX, state.myDdgiProbeCountY, state.myDdgiProbeCountZ ), glm::uvec3( 2 ) ) - glm::uvec3( 1 ) );
    constexpr float kMaximumProbeSpacing = 1.5f;
    const glm::vec3 padding( 0.25f );
    const glm::vec3 minimum     = bounds.myMin - padding;
    const glm::vec3 maximum     = bounds.myMax + padding;
    const glm::vec3 halfExtents = glm::min( ( maximum - minimum ) * 0.5f, intervals * ( kMaximumProbeSpacing * 0.5f ) );

    // A single coarse volume across an outdoor map misses indoor rooms. Fit a
    // dense, stationary region around the camera instead. Clamp to scene bounds
    // so most vertical probes are above the floor, rather than underground.
    const glm::vec3 center                       = glm::clamp( aCore.myPrimaryCamera.myEye, minimum + halfExtents, maximum - halfExtents );
    aCore.myLightingSettings.myDdgiVolumeCenter  = center;
    aCore.myLightingSettings.myDdgiVolumeExtents = halfExtents;

    const glm::vec3 spacing = halfExtents * 2.0f / intervals;
    UtilLogger::Info( "DDGI", "Auto-fit dense volume near camera: center=" + std::to_string( center.x ) + "," + std::to_string( center.y ) + "," + std::to_string( center.z )
                                  + " spacing=" + std::to_string( spacing.x ) + "," + std::to_string( spacing.y ) + "," + std::to_string( spacing.z ) );
}

void MaybeAutoFitDdgiVolume( Vk_Renderer& aCore, Vk_DeferredLightingState& aState ) {
    // One stationary dense volume, fitted on scene load / enable / explicit refit.
    // With auto-fit disabled, saved/manual volume settings survive scene changes and re-toggles.
    if ( !aCore.myLightingSettings.myDdgiEnabled || !aCore.HasLoadedScene() ) {
        return;
    }

    const bool requested = aCore.myLightingSettings.myDdgiRefitRequested;
    if ( !aCore.myLightingSettings.myDdgiAutoFitVolume && !requested ) {
        aState.myDdgiFittedScenePath.clear();
        return;
    }
    const std::string& scenePath    = aCore.GetLoadedSceneLogicalPath();
    const bool         ddgiOn       = aCore.myLightingSettings.myDdgiEnabled;
    const bool         sceneChanged = scenePath != aState.myDdgiFittedScenePath;
    const bool         toggledOn    = ddgiOn && !aState.myDdgiPrevEnabled;
    if ( !sceneChanged && !toggledOn && !requested ) {
        return;
    }

    FitDdgiVolumeToSceneBounds( aCore );
    aCore.myLightingSettings.myDdgiRefitRequested = false;
    aState.myDdgiFittedScenePath                  = scenePath;
    aState.myDdgiHistoryForceReset                = true;
    aState.myDdgiUpdateCursor                     = 0u;
    UtilLogger::Info( "DDGI", "Probe volume fitted; toggle auto-fit off to preserve manual bounds." );
}

bool CreateGfxPipelines( Vk_Renderer& aCore ) {
    if ( !aCore.myGfxRhiDevice || !aCore.myPasses.myPostProcessState.myRhiHybridRenderPass ) {
        return false;
    }
    Vk_DeferredLightingState& state = aCore.myPasses.myDeferredLightingState;
    Rhi_Device&               rhi   = aCore.myGfxRhiDevice;

    const std::string         vertPath     = UtilLoader::ResolvePath( aCore.EngineConfig(), kDeferredVertSpv );
    const std::string         fragPath     = UtilLoader::ResolvePath( aCore.EngineConfig(), kDeferredFragSpv );
    const std::vector< char > deferredVert = LoadSpirvBytes( vertPath );
    const std::vector< char > deferredFrag = LoadSpirvBytes( fragPath );

    Gfx_DeferredLightingPass::DestroyPipeline( rhi, state.myDeferredGfx );
    Gfx_DeferredLightingPass::PipelineInitDesc deferredDesc{};
    deferredDesc.myVertSpirv      = deferredVert.data();
    deferredDesc.myVertSpirvBytes = deferredVert.size();
    deferredDesc.myFragSpirv      = deferredFrag.data();
    deferredDesc.myFragSpirvBytes = deferredFrag.size();
    deferredDesc.myRenderPass     = aCore.myPasses.myPostProcessState.myRhiHybridRenderPass;
    deferredDesc.mySampleCount    = 1;  // hybrid resolve color attachment is single-sample
    deferredDesc.myFramesInFlight = MAX_FRAMES_IN_FLIGHT;
    if ( !Gfx_DeferredLightingPass::CreatePipeline( rhi, deferredDesc, state.myDeferredGfx ) ) {
        return false;
    }

    // Compute pipelines, geometry and probe atlases do not depend on framebuffer extent.
    // Preserve them across WSI recreation; only the deferred graphics pipeline changes.
    if ( state.myDdgiGfx.myPipelineReady )
        return true;
    const std::string         ddgiPath = UtilLoader::ResolvePath( aCore.EngineConfig(), kDdgiProbeUpdateSpv );
    const std::vector< char > ddgiSpv  = LoadSpirvBytes( ddgiPath );

    Gfx_DdgiPass::DestroyPipeline( rhi, state.myDdgiGfx );
    Gfx_DdgiPass::PipelineInitDesc ddgiDesc{};
    ddgiDesc.mySpirvCode      = ddgiSpv.data();
    ddgiDesc.mySpirvBytes     = ddgiSpv.size();
    const auto bakeSpv        = LoadSpirvBytes( UtilLoader::ResolvePath( aCore.EngineConfig(), "VulkanDesktop/Shader_Generated/DdgiMaterialBake.spv" ) );
    ddgiDesc.myBakeSpirvCode  = bakeSpv.data();
    ddgiDesc.myBakeSpirvBytes = bakeSpv.size();
    ddgiDesc.myFramesInFlight = MAX_FRAMES_IN_FLIGHT;
    if ( !Gfx_DdgiPass::CreatePipeline( rhi, ddgiDesc, state.myDdgiGfx ) ) {
        Gfx_DeferredLightingPass::DestroyPipeline( rhi, state.myDeferredGfx );
        return false;
    }

    UtilLogger::Info( "PIPELINE", "DeferredLighting graphics + DDGI compute pipelines created (Gfx)." );
    return true;
}

// Atlas layout: width = probeCountX * probeCountY, height = probeCountZ.
bool CreateOrRefreshDdgiImages( Vk_Renderer& aCore ) {
    Vk_DeferredLightingState& state = aCore.myPasses.myDeferredLightingState;
    Rhi_Device&               rhi   = aCore.myGfxRhiDevice;

    // Always rebuild: probe counts may have changed and the CPU-side history must reset with the atlas.
    Gfx_DdgiPass::DestroyImages( rhi, state.myDdgiGfx );

    aCore.myLightingSettings.myDdgiProbeCountX = std::clamp( aCore.myLightingSettings.myDdgiProbeCountX, 1u, 16u );
    aCore.myLightingSettings.myDdgiProbeCountY = std::clamp( aCore.myLightingSettings.myDdgiProbeCountY, 1u, 16u );
    aCore.myLightingSettings.myDdgiProbeCountZ = std::clamp( aCore.myLightingSettings.myDdgiProbeCountZ, 1u, 32u );
    state.myDdgiProbeCountX                    = aCore.myLightingSettings.myDdgiProbeCountX;
    state.myDdgiProbeCountY                    = aCore.myLightingSettings.myDdgiProbeCountY;
    state.myDdgiProbeCountZ                    = aCore.myLightingSettings.myDdgiProbeCountZ;
    state.myDdgiTotalProbeCount                = state.myDdgiProbeCountX * state.myDdgiProbeCountY * state.myDdgiProbeCountZ;

    Gfx_DdgiPass::ImageInitDesc imageDesc{};
    imageDesc.myProbeCountX = state.myDdgiProbeCountX;
    imageDesc.myProbeCountY = state.myDdgiProbeCountY;
    imageDesc.myProbeCountZ = state.myDdgiProbeCountZ;
    if ( !Gfx_DdgiPass::CreateOrRecreateImages( rhi, imageDesc, state.myDdgiGfx ) ) {
        return false;
    }

    state.myDdgiAtlasReadable     = false;
    state.myDdgiHistoryForceReset = true;
    state.myDdgiPrevVolumeCenter  = aCore.myLightingSettings.myDdgiVolumeCenter;
    state.myDdgiPrevVolumeExtents = aCore.myLightingSettings.myDdgiVolumeExtents;
    return true;
}

// Deferred binding 13 (aoMap) selection: contact-soft ping > raw AO > 1x1 fallback contact.
// All three sources are already Gfx-owned Rhi_Texture — no Vk adopt required.
Rhi_Texture SelectDeferredContactTexture( const Vk_Renderer& aCore ) {
    const Gfx_AoSettings&       aoSettings = aCore.myAoSettings;
    const Vk_ShadowAoSoftState& softState  = aCore.myPasses.myShadowAoSoftState;

    if ( aoSettings.myContactSoftEnabled && softState.myInitialized ) {
        return softState.myGfx.mySoftPing;
    }
    if ( aoSettings.myEnabled && aCore.myPasses.myAoState.myInitialized ) {
        return aCore.myPasses.myAoState.myGfx.myAoRaw;
    }
    if ( softState.myInitialized ) {
        return softState.myGfx.myFallbackContact;
    }
    return {};
}

// Per in-flight frame: cluster-list SSBO differs; G-buffer/IBL/shadow views refresh on resize.
void UpdateDescriptorSet( Vk_Renderer& aCore, uint32_t aFrameIndex ) {
    Vk_DeferredLightingState& state = aCore.myPasses.myDeferredLightingState;
    Rhi_Device&               rhi   = aCore.myGfxRhiDevice;
    if ( !rhi || aFrameIndex >= MAX_FRAMES_IN_FLIGHT || !state.myDeferredGfx.mySetsAllocated ) {
        return;
    }

    // Temporary adopts for cross-pass Vk_TextureResource-backed resources (G-buffer, shadow map, IBL).
    Rhi_Texture albedoTex =
        RhiVulkan::TextureAdopt( rhi, aCore.myPasses.myGBufferState.myAlbedo.Image(), aCore.myPasses.myGBufferState.myAlbedo.ImageView(), VK_FORMAT_R8G8B8A8_UNORM, 1 );
    Rhi_Texture normalTex = RhiVulkan::TextureAdopt( rhi, aCore.myPasses.myGBufferState.myNormalRoughness.Image(), aCore.myPasses.myGBufferState.myNormalRoughness.ImageView(),
                                                     VK_FORMAT_R16G16B16A16_SFLOAT, 1 );
    Rhi_Texture worldPosTex = RhiVulkan::TextureAdopt( rhi, aCore.myPasses.myGBufferState.myWorldPosition.Image(), aCore.myPasses.myGBufferState.myWorldPosition.ImageView(),
                                                       VK_FORMAT_R16G16B16A16_SFLOAT, 1 );
    Rhi_Texture depthTex =
        RhiVulkan::TextureAdopt( rhi, aCore.myPasses.myGBufferState.myDepth.Image(), aCore.myPasses.myGBufferState.myDepth.ImageView(), aCore.Rhi().FindDepthFormat(), 1 );
    Rhi_Texture motionVectorTex = RhiVulkan::TextureAdopt( rhi, aCore.myPasses.myGBufferState.myMotionVector.Image(), aCore.myPasses.myGBufferState.myMotionVector.ImageView(),
                                                           VK_FORMAT_R16G16_SFLOAT, 1 );

    Rhi_Texture irradianceTex = RhiVulkan::TextureAdopt( rhi, aCore.myPasses.myIblResourcesState.myIrradiance.Image(),
                                                         aCore.myPasses.myIblResourcesState.myIrradiance.ImageView(), VK_FORMAT_R8G8B8A8_UNORM, 1 );
    Rhi_Texture prefilterTex  = RhiVulkan::TextureAdopt( rhi, aCore.myPasses.myIblResourcesState.myPrefilter.Image(),
                                                         aCore.myPasses.myIblResourcesState.myPrefilter.ImageView(), VK_FORMAT_R8G8B8A8_UNORM, 1 );
    Rhi_Texture skyTex =
        RhiVulkan::TextureAdopt( rhi, aCore.myPasses.myIblResourcesState.mySky.Image(), aCore.myPasses.myIblResourcesState.mySky.ImageView(), VK_FORMAT_R8G8B8A8_SRGB, 1 );
    Rhi_Texture brdfLutTex = RhiVulkan::TextureAdopt( rhi, aCore.myPasses.myIblResourcesState.myBrdfLut.Image(), aCore.myPasses.myIblResourcesState.myBrdfLut.ImageView(),
                                                      VK_FORMAT_R8G8B8A8_UNORM, 1 );

    Rhi_Sampler iblCubemapSampler = RhiVulkan::SamplerAdopt( rhi, aCore.myPasses.myIblResourcesState.myCubemapSampler );
    Rhi_Sampler brdfLutSampler    = RhiVulkan::SamplerAdopt( rhi, aCore.myPasses.myIblResourcesState.myBrdfLutSampler );

    Rhi_Buffer lightingGlobalsBuf = RhiVulkan::BufferAdopt( rhi, aCore.myLightingGlobalsBuffer.myBuffer );

    Gfx_DeferredLightingPass::DescriptorUpdateDesc desc{};
    desc.myFrameIndex                 = aFrameIndex;
    desc.myAlbedo                     = albedoTex;
    desc.myNormalRoughness            = normalTex;
    desc.myWorldPos                   = worldPosTex;
    desc.myDepth                      = depthTex;
    desc.myLightsBuffer               = aCore.myPasses.myClusterBuildState.myGfx.myLightsBuffer;
    desc.myLightsRangeBytes           = sizeof( Gpu_ClusterLight ) * Gfx_ClusterLighting::kMaxLights;
    desc.myClusterListBuffer          = aCore.myPasses.myClusterBuildState.myGfx.myClusterListBuffers[ aFrameIndex ];
    desc.myLightingGlobals            = lightingGlobalsBuf;
    desc.myLightingGlobalsOffsetBytes = aCore.Rhi().PadUniformBufferSize( sizeof( Gpu_LightingGlobals ) ) * aFrameIndex;
    desc.myLightingGlobalsRangeBytes  = sizeof( Gpu_LightingGlobals );
    desc.myShadowDepth                = aCore.myPasses.myShadowMapState.myGfx.myDepth;
    desc.myShadowCompareSampler       = aCore.myPasses.myShadowMapState.myGfx.myCompareSampler;
    desc.myShadowDepthRead            = aCore.myPasses.myShadowMapState.myGfx.myDepth;
    desc.myShadowDepthReadSampler     = aCore.myPasses.myShadowMapState.myGfx.myDepthReadSampler;
    desc.myIrradianceIbl              = irradianceTex;
    desc.myPrefilterIbl               = prefilterTex;
    desc.myBrdfLut                    = brdfLutTex;
    desc.myIblCubemapSampler          = iblCubemapSampler;
    desc.myBrdfLutSampler             = brdfLutSampler;
    desc.mySky                        = skyTex;
    desc.myAo                         = SelectDeferredContactTexture( aCore );
    desc.myHiZ                        = aCore.myPasses.myDepthPyramidState.myGfx.myPyramid;
    desc.myHiZSampler                 = aCore.myPasses.myDepthPyramidState.myGfx.myPyramidSampler;
    desc.myDdgiIrradiance             = state.myDdgiGfx.myIrradianceAtlas;
    desc.myDdgiVisibility             = state.myDdgiGfx.myVisibilityAtlas;
    desc.mySsr                        = aCore.myPasses.mySsrState.myGfx.mySsrOutput;
    desc.myBentNormal                 = aCore.myPasses.myAoState.myGfx.myBentNormalHalf;
    desc.myMotionVector               = motionVectorTex;
    desc.myEmissionOcclusion          = aCore.myPasses.myGBufferState.myGfx.myEmissionOcclusion;
    desc.myFallback                   = albedoTex;
    Gfx_DeferredLightingPass::UpdateDescriptors( rhi, desc, state.myDeferredGfx );

    // Release the temporary adopt records (textures below follow the same pattern).
    Rhi::DeviceDestroySampler( rhi, iblCubemapSampler );
    Rhi::DeviceDestroySampler( rhi, brdfLutSampler );
    Rhi::DeviceDestroyBuffer( rhi, lightingGlobalsBuf );
    Rhi::DeviceDestroyTexture( rhi, albedoTex );
    Rhi::DeviceDestroyTexture( rhi, normalTex );
    Rhi::DeviceDestroyTexture( rhi, worldPosTex );
    Rhi::DeviceDestroyTexture( rhi, depthTex );
    Rhi::DeviceDestroyTexture( rhi, motionVectorTex );
    Rhi::DeviceDestroyTexture( rhi, irradianceTex );
    Rhi::DeviceDestroyTexture( rhi, prefilterTex );
    Rhi::DeviceDestroyTexture( rhi, skyTex );
    Rhi::DeviceDestroyTexture( rhi, brdfLutTex );
}

void UpdateDdgiDescriptors( Vk_Renderer& aCore ) {
    auto&       state   = aCore.myPasses.myDeferredLightingState;
    auto&       device  = aCore.myGfxRhiDevice;
    auto&       sky     = aCore.myPasses.myIblResourcesState.mySky;
    Rhi_Texture skyView = RhiVulkan::TextureAdopt( device, sky.Image(), sky.ImageView(), VK_FORMAT_R8G8B8A8_SRGB, 1 );

    Gfx_DdgiPass::DescriptorUpdateDesc desc{};
    desc.myFramesInFlight = MAX_FRAMES_IN_FLIGHT;
    desc.mySky            = skyView;
    Gfx_DdgiPass::UpdateDescriptors( device, desc, state.myDdgiGfx );
    Rhi::DeviceDestroyTexture( device, skyView );
}

void CreatePipelineResources( Vk_Renderer& aCore ) {
    if ( !Vk_PostProcessPass::HasHybridResolve( aCore ) ) {
        throw std::runtime_error( "Vk_DeferredLightingPass: PostProcess hybrid resolve render pass is required" );
    }

    if ( !CreateGfxPipelines( aCore ) ) {
        throw std::runtime_error( "Vk_DeferredLightingPass: Gfx pipeline create failed" );
    }
    if ( !CreateOrRefreshDdgiImages( aCore ) ) {
        throw std::runtime_error( "Vk_DeferredLightingPass: Gfx DDGI CreateOrRecreateImages failed" );
    }

    for ( uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i ) {
        UpdateDescriptorSet( aCore, i );
    }
    UpdateDdgiDescriptors( aCore );
}

Gpu_DeferredLightingPushConstants BuildPushConstants( const Vk_Renderer& aCore ) {
    Gpu_DeferredLightingPushConstants push{};
    const uint32_t                    width  = aCore.mySwapchainCtx.mySwapChainExtent.width;
    const uint32_t                    height = aCore.mySwapchainCtx.mySwapChainExtent.height;
    push.tilesX                              = Gfx_ClusterLighting::TilesForExtent( width );
    push.tilesY                              = Gfx_ClusterLighting::TilesForExtent( height );
    push.tileSize                            = Gfx_ClusterLighting::kTileSize;
    std::memcpy( push.ambientColor, glm::value_ptr( aCore.myEnvironmentData.myAmbientColor ), sizeof( float ) * 4 );
    std::memcpy( push.viewWorldPos, glm::value_ptr( aCore.myEnvironmentData.myViewWorldPos ), sizeof( float ) * 4 );
    push.debugView          = aCore.myEnvironmentData.myFogDistance.w;
    push.aoEnabled          = aCore.myAoSettings.myEnabled ? 1.0f : 0.0f;
    push.aoIntensity        = aCore.myAoSettings.myIntensity;
    push.aoPower            = aCore.myAoSettings.myPower;
    push.contactSoftEnabled = ( aCore.myAoSettings.myContactSoftEnabled && aCore.myPasses.myShadowAoSoftState.myInitialized ) ? 1.0f : 0.0f;
    push.ddgiEnabled        = aCore.myLightingSettings.myDdgiEnabled ? 1.0f : 0.0f;
    push.ddgiIntensity      = aCore.myLightingSettings.myDdgiIntensity;
    push.ddgiDebugOverlay   = aCore.myLightingSettings.myDdgiDebugOverlay;
    push.ddgiProbeCountX    = aCore.myPasses.myDeferredLightingState.myDdgiProbeCountX;
    push.ddgiProbeCountY    = aCore.myPasses.myDeferredLightingState.myDdgiProbeCountY;
    push.ddgiProbeCountZ    = aCore.myPasses.myDeferredLightingState.myDdgiProbeCountZ;

    // ddgiProbeCounts.w feature flags; ddgiVolume* / contactSoftParams.z repurposed when local probe active (DDGI off).
    uint32_t featureFlags = 0u;
    if ( aCore.myLightingSettings.mySpecularOcclusionUseCones && aCore.myAoSettings.myMethod == Gfx_AoMethod::Gtao ) {
        featureFlags |= 1u;
    }
    const bool localProbeActive = aCore.myLightingSettings.myLocalReflectionProbeEnabled && !aCore.myLightingSettings.myDdgiEnabled;
    if ( localProbeActive ) {
        featureFlags |= 2u;
    }
    push.ddgiProbeCountPad = featureFlags;

    glm::vec3 volumeMin{};
    glm::vec3 volumeMax{};
    if ( localProbeActive ) {
        volumeMin          = aCore.myLightingSettings.myLocalProbeCenter - aCore.myLightingSettings.myLocalProbeExtents;
        volumeMax          = aCore.myLightingSettings.myLocalProbeCenter + aCore.myLightingSettings.myLocalProbeExtents;
        push.ddgiIntensity = aCore.myLightingSettings.myLocalProbeIntensity;
    }
    else if ( aCore.myLightingSettings.myDdgiEnabled ) {
        volumeMin = aCore.myLightingSettings.myDdgiVolumeCenter - aCore.myLightingSettings.myDdgiVolumeExtents;
        volumeMax = aCore.myLightingSettings.myDdgiVolumeCenter + aCore.myLightingSettings.myDdgiVolumeExtents;
    }
    push.ddgiVolumeMin[ 0 ] = volumeMin.x;
    push.ddgiVolumeMin[ 1 ] = volumeMin.y;
    push.ddgiVolumeMin[ 2 ] = volumeMin.z;
    push.ddgiVolumeMin[ 3 ] = 0.0f;
    push.ddgiVolumeMax[ 0 ] = volumeMax.x;
    push.ddgiVolumeMax[ 1 ] = volumeMax.y;
    push.ddgiVolumeMax[ 2 ] = volumeMax.z;
    push.ddgiVolumeMax[ 3 ] = std::max( 1.0f, glm::length( volumeMax - volumeMin ) );
    push.depthSlice =
        std::min( aCore.myAoSettings.myHiZDebugMip, Vk_DepthPyramidPass::GetMipLevelCount( aCore ) > 0 ? Vk_DepthPyramidPass::GetMipLevelCount( aCore ) - 1 : 0u );

    const glm::mat4 invViewProj = glm::inverse( aCore.myPrimaryCamera.myProj * aCore.myPrimaryCamera.myView );
    std::memcpy( push.invViewProj, glm::value_ptr( invViewProj ), sizeof( push.invViewProj ) );
    return push;
}

void UpdateAoDescriptorBinding( Vk_Renderer& aCore, uint32_t aFrameIndex ) {
    Vk_DeferredLightingState& state = aCore.myPasses.myDeferredLightingState;
    Rhi_Device&               rhi   = aCore.myGfxRhiDevice;
    if ( !rhi || aFrameIndex >= MAX_FRAMES_IN_FLIGHT || !state.myDeferredGfx.mySetsAllocated ) {
        return;
    }

    Rhi_Texture albedoTex =
        RhiVulkan::TextureAdopt( rhi, aCore.myPasses.myGBufferState.myAlbedo.Image(), aCore.myPasses.myGBufferState.myAlbedo.ImageView(), VK_FORMAT_R8G8B8A8_UNORM, 1 );

    Gfx_DeferredLightingPass::AoBindingUpdateDesc desc{};
    desc.myFrameIndex = aFrameIndex;
    desc.myAo         = SelectDeferredContactTexture( aCore );
    desc.myFallback   = albedoTex;
    Gfx_DeferredLightingPass::UpdateAoBinding( rhi, desc, state.myDeferredGfx );

    Rhi::DeviceDestroyTexture( rhi, albedoTex );
}

void HashDdgiBytes( uint64_t& aSignature, const void* aData, size_t aBytes ) {
    const auto* bytes = static_cast< const uint8_t* >( aData );
    for ( size_t index = 0; index < aBytes; ++index ) {
        aSignature ^= bytes[ index ];
        aSignature *= 1099511628211ull;
    }
}

uint64_t DdgiSceneSignature( const Vk_ResourceTables& aTables, const Gfx_SceneSoA& aScene, const Gfx_LodTable& aLods ) {
    uint64_t   signature          = 14695981039346656037ull;
    const auto materialGeneration = aTables.GetMaterialTableGeneration();
    HashDdgiBytes( signature, &materialGeneration, sizeof( materialGeneration ) );

    for ( uint32_t slot : aScene.GetActiveSlots() ) {
        const uint32_t material = aScene.GetMaterialId( slot );
        const uint32_t mesh     = aLods.GetResolvedMeshId( aScene.GetLogicalMeshId( slot ), 0 );
        const auto     flags    = aScene.GetRenderFlags( slot );
        HashDdgiBytes( signature, &slot, sizeof( slot ) );
        HashDdgiBytes( signature, &material, sizeof( material ) );
        HashDdgiBytes( signature, &mesh, sizeof( mesh ) );
        HashDdgiBytes( signature, &flags, sizeof( flags ) );
        HashDdgiBytes( signature, glm::value_ptr( aScene.GetWorldTransform( slot ) ), sizeof( glm::mat4 ) );
    }
    return signature;
}

Gfx_DdgiScene BuildDdgiWorldGeometry( const Vk_ResourceTables& aTables, const Gfx_SceneSoA& aScene, const Gfx_LodTable& aLods ) {
    Gfx_DdgiScene geometry;
    for ( uint32_t slot : aScene.GetActiveSlots() ) {
        const uint32_t materialId = aScene.GetMaterialId( slot );
        const auto&    material   = aTables.GetMaterial( materialId );
        if ( material.myIsTransparent || material.myAlphaMode == Gpu_MaterialAlphaMode_Blend || aScene.GetRenderFlags( slot ) == Gfx_RenderTransparent ) {
            continue;
        }

        // Trace the entire scene at its highest geometry LOD, including casters
        // and emitters outside the camera's raster visibility list.
        const uint32_t meshId = aLods.GetResolvedMeshId( aScene.GetLogicalMeshId( slot ), 0 );
        geometry.AddMesh( aTables.GetMesh( meshId ).myCpu, aScene.GetWorldTransform( slot ), materialId );
    }
    geometry.Build();
    return geometry;
}

class BorrowedDdgiMaterials {
public:
    explicit BorrowedDdgiMaterials( Vk_Renderer& aCore ) : myDevice( aCore.myGfxRhiDevice ) {
        const auto& tables = aCore.mySceneGpuCtx.myResourceTables;
        myMaterials.reserve( tables.GetMaterialCount() );
        for ( uint32_t materialId = 0; materialId < tables.GetMaterialCount(); ++materialId ) {
            const auto&                 material = tables.GetMaterial( materialId );
            Gfx_DdgiPass::MaterialInput input{};
            input.myParams    = Vk_MaterialResourceToGpuParams( material );
            input.myBaseColor = BorrowTexture( tables, tables.GetTextureIdForMaterial( materialId ) );
            input.myOrm       = BorrowTexture( tables, material.myChannels.myTextureIndices.y );
            input.myEmission  = BorrowTexture( tables, material.myChannels.myTextureIndices.z );
            myMaterials.push_back( input );
        }
    }

    ~BorrowedDdgiMaterials() {
        // Only release RHI wrappers. Scene texture images/views stay owned by
        // the material tables and remain valid for the bake descriptors.
        for ( Rhi_Texture view : myViews ) {
            Rhi::DeviceDestroyTexture( myDevice, view );
        }
    }

    const std::vector< Gfx_DdgiPass::MaterialInput >& GetMaterials() const {
        return myMaterials;
    }

private:
    Rhi_Texture BorrowTexture( const Vk_ResourceTables& aTables, uint32_t aTextureId ) {
        if ( aTextureId == UINT32_MAX ) {
            return {};
        }
        const auto& texture = aTables.GetTexture( aTextureId );
        const auto  view    = RhiVulkan::TextureAdopt( myDevice, texture.myAllocImage.myImage, texture.myImageView, VK_FORMAT_R8G8B8A8_UNORM, 1 );
        myViews.push_back( view );
        return view;
    }

    Rhi_Device&                                myDevice;
    std::vector< Gfx_DdgiPass::MaterialInput > myMaterials;
    std::vector< Rhi_Texture >                 myViews;
};

}  // namespace

namespace Vk_DeferredLightingPass {

void PrepareDdgiScene( Vk_Renderer& aCore, const Gfx_SceneSoA& aScene, const Gfx_LodTable& aLods ) {
    auto& state = aCore.myPasses.myDeferredLightingState;
    if ( !state.myInitialized ) {
        return;
    }
    if ( !aCore.myLightingSettings.myDdgiEnabled ) {
        state.myDdgiPrevEnabled = false;
        return;
    }

    const auto&    tables          = aCore.mySceneGpuCtx.myResourceTables;
    const uint64_t signature       = DdgiSceneSignature( tables, aScene, aLods );
    const bool     geometryChanged = signature != state.myDdgiSceneSignature || !state.myDdgiGfx.mySceneReady;
    const bool countsChanged = state.myDdgiProbeCountX != aCore.myLightingSettings.myDdgiProbeCountX || state.myDdgiProbeCountY != aCore.myLightingSettings.myDdgiProbeCountY
                               || state.myDdgiProbeCountZ != aCore.myLightingSettings.myDdgiProbeCountZ;
    if ( !countsChanged && !geometryChanged ) {
        return;
    }

    // This preparation runs before command recording. Wait for ALL readers of
    // shared buffers/atlases before replacing resources or updating descriptors.
    vkDeviceWaitIdle( aCore.myRhi.myDeviceCtx.myDevice );
    if ( countsChanged ) {
        if ( !CreateOrRefreshDdgiImages( aCore ) ) {
            throw std::runtime_error( "DDGI invalid probe grid / atlas allocation" );
        }
        RefreshDescriptors( aCore );
        state.myDdgiFittedScenePath.clear();
    }

    if ( geometryChanged ) {
        const Gfx_DdgiScene         geometry = BuildDdgiWorldGeometry( tables, aScene, aLods );
        const BorrowedDdgiMaterials materials( aCore );
        if ( !Gfx_DdgiPass::UpdateScene( aCore.myGfxRhiDevice, geometry, materials.GetMaterials(), state.myDdgiGfx ) ) {
            throw std::runtime_error( "DDGI world geometry/material allocation failed" );
        }
        state.myDdgiSceneSignature = signature;
        UtilLogger::Info( "DDGI", "World BVH ready: triangles=" + std::to_string( geometry.myTriangles.size() ) + " nodes=" + std::to_string( geometry.myNodes.size() )
                                      + " materials=" + std::to_string( materials.GetMaterials().size() ) );
    }

    UpdateDdgiDescriptors( aCore );
    state.myDdgiHistoryForceReset = true;
    state.myDdgiUpdateCursor      = 0;
}

void Destroy( Vk_Renderer& aCore ) {
    if ( !aCore.myPasses.myDeferredLightingState.myInitialized ) {
        return;
    }
    if ( aCore.myRhi.myDeviceCtx.myDevice != VK_NULL_HANDLE ) {
        vkDeviceWaitIdle( aCore.myRhi.myDeviceCtx.myDevice );
    }
    if ( aCore.myGfxRhiDevice ) {
        Gfx_DeferredLightingPass::Destroy( aCore.myGfxRhiDevice, aCore.myPasses.myDeferredLightingState.myDeferredGfx );
        Gfx_DdgiPass::Destroy( aCore.myGfxRhiDevice, aCore.myPasses.myDeferredLightingState.myDdgiGfx );
    }
    ClearDdgiCpu( aCore.myPasses.myDeferredLightingState );
    aCore.myPasses.myDeferredLightingState.myInitialized = false;
}

void RefreshDescriptors( Vk_Renderer& aCore ) {
    if ( !aCore.myPasses.myDeferredLightingState.myInitialized ) {
        return;
    }
    for ( uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i ) {
        UpdateDescriptorSet( aCore, i );
    }
}

void RecreateForExtent( Vk_Renderer& aCore ) {
    if ( !aCore.myPasses.myDeferredLightingState.myInitialized ) {
        return;
    }
    if ( aCore.myRhi.myDeviceCtx.myDevice != VK_NULL_HANDLE ) {
        vkDeviceWaitIdle( aCore.myRhi.myDeviceCtx.myDevice );
    }

    if ( !CreateGfxPipelines( aCore ) ) {
        throw std::runtime_error( "Vk_DeferredLightingPass: Gfx pipeline recreate failed" );
    }

    RefreshDescriptors( aCore );
    UpdateDdgiDescriptors( aCore );
}

void Init( Vk_Renderer& aCore ) {
    if ( aCore.myPasses.myDeferredLightingState.myInitialized ) {
        for ( uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i ) {
            UpdateDescriptorSet( aCore, i );
        }
        return;
    }
    if ( !aCore.myPasses.myGBufferState.myInitialized || !aCore.myPasses.myClusterBuildState.myInitialized || !aCore.myPasses.myAoState.myInitialized
         || !aCore.myPasses.myDepthPyramidState.myInitialized || !aCore.myPasses.mySsrState.myInitialized || !aCore.myPasses.myPostProcessState.myInitialized ) {
        throw std::runtime_error( "Vk_DeferredLightingPass::Init requires GBuffer, ClusterBuild, DepthPyramid, SSR, SSAO, and PostProcess" );
    }
    if ( !aCore.myGfxRhiDevice ) {
        throw std::runtime_error( "Vk_DeferredLightingPass::Init requires myGfxRhiDevice" );
    }
    UtilLogger::Info( "FG", "Vk_DeferredLightingPass::Init (Gfx create)." );
    CreatePipelineResources( aCore );
    aCore.myPasses.myDeferredLightingState.myInitialized = true;
}

void RecordDdgiProbeUpdate( Vk_Renderer& aCore, VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex ) {
    Vk_DeferredLightingState& state = aCore.myPasses.myDeferredLightingState;
    if ( !state.myInitialized || !aCore.myLightingSettings.myDdgiEnabled || aFrameIndex >= MAX_FRAMES_IN_FLIGHT || !state.myDdgiGfx.myPipeline
         || !state.myDdgiGfx.mySets[ aFrameIndex ] || !aCore.myGfxRhiDevice ) {
        if ( !aCore.myLightingSettings.myDdgiEnabled ) {
            state.myDdgiPrevEnabled = false;
        }
        return;
    }
    if ( state.myDdgiTotalProbeCount == 0u || !state.myDdgiGfx.mySceneReady || state.myDdgiRecordedFrame == aCore.myFrameCtx.myFrameNumber ) {
        return;
    }

    MaybeAutoFitDdgiVolume( aCore, state );

    uint64_t lightSignature = 14695981039346656037ull;
    HashDdgiBytes( lightSignature, &aCore.myEnvironmentData.mySunlightDirection, sizeof( glm::vec4 ) );
    HashDdgiBytes( lightSignature, &aCore.myEnvironmentData.mySunlightColor, sizeof( glm::vec4 ) );
    HashDdgiBytes( lightSignature, &aCore.myLightingSettings.myIblEnabled, sizeof( bool ) );
    HashDdgiBytes( lightSignature, &aCore.myLightingSettings.myIblIntensity, sizeof( float ) );
    if ( lightSignature != state.myDdgiLightSignature ) {
        // Lighting changes invalidate irradiance, not the world BVH/materials.
        state.myDdgiHistoryForceReset = true;
        state.myDdgiLightSignature    = lightSignature;
    }

    Gfx_DdgiPass::ProbePush push{};
    push.probeGrid = glm::uvec4( state.myDdgiProbeCountX, state.myDdgiProbeCountY, state.myDdgiProbeCountZ, state.myDdgiTotalProbeCount );

    const bool volumeChanged = glm::length( aCore.myLightingSettings.myDdgiVolumeCenter - state.myDdgiPrevVolumeCenter ) > 0.01f
                               || glm::length( aCore.myLightingSettings.myDdgiVolumeExtents - state.myDdgiPrevVolumeExtents ) > 0.01f;
    if ( volumeChanged || !state.myDdgiPrevEnabled ) {
        state.myDdgiHistoryForceReset = true;
    }
    const bool     resetHistory = state.myDdgiHistoryForceReset || !state.myDdgiAtlasReadable;
    const bool     useStagger   = aCore.myLightingSettings.myDdgiStaggeredUpdate;
    const uint32_t budget       = useStagger ? std::clamp( aCore.myLightingSettings.myDdgiUpdateBudget, 1u, state.myDdgiTotalProbeCount ) : state.myDdgiTotalProbeCount;
    if ( resetHistory )
        state.myDdgiUpdateCursor = 0;
    push.updateInfo = glm::uvec4( aCore.myFrameCtx.myFrameNumber, budget, useStagger ? state.myDdgiUpdateCursor : 0u, ( useStagger ? 1u : 0u ) | ( resetHistory ? 2u : 0u ) );
    if ( resetHistory ) {
        UtilLogger::Info( "DDGI", "Reset: updated probes=" + std::to_string( budget ) + " total=" + std::to_string( state.myDdgiTotalProbeCount )
                                      + " rays=" + std::to_string( budget * 64u ) );
    }
    // Intensity is applied once when gathering probes in deferred lighting.
    const float historyValid  = ( state.myDdgiAtlasReadable && !state.myDdgiHistoryForceReset ) ? 1.0f : 0.0f;
    push.blend                = glm::vec4( std::clamp( aCore.myLightingSettings.myDdgiHistoryBlend, 0.0f, 0.99f ), historyValid, 0.85f, 0.0f );
    const glm::vec3 volumeMin = aCore.myLightingSettings.myDdgiVolumeCenter - aCore.myLightingSettings.myDdgiVolumeExtents;
    const glm::vec3 volumeMax = aCore.myLightingSettings.myDdgiVolumeCenter + aCore.myLightingSettings.myDdgiVolumeExtents;
    push.volumeMin            = glm::vec4( volumeMin, 0.0f );
    push.volumeMax            = glm::vec4( volumeMax, 0.0f );
    const float volumeDiag    = glm::length( volumeMax - volumeMin );
    push.integrateParams = glm::vec4( 64.0f, std::max( 1.0f, volumeDiag ), .002f, aCore.myLightingSettings.myIblEnabled ? aCore.myLightingSettings.myIblIntensity : 0.0f );
    push.sunDirection    = aCore.myEnvironmentData.mySunlightDirection;
    push.sunColor        = glm::vec4( glm::vec3( aCore.myEnvironmentData.mySunlightColor ) * aCore.myEnvironmentData.mySunlightColor.w, 0.0f );

    Vk_FrameCmd::Scope frameCmd = Vk_FrameCmd::Bind( aCore, aCommandBuffer );
    if ( !frameCmd ) {
        return;
    }

    Gfx_DdgiPass::GpuResources gpu{};
    gpu.myPipeline          = state.myDdgiGfx.myPipeline;
    gpu.myLayout            = state.myDdgiGfx.myLayout;
    gpu.mySet               = state.myDdgiGfx.mySets[ aFrameIndex ];
    gpu.myIrradianceAtlas   = state.myDdgiGfx.myIrradianceAtlas;
    gpu.myVisibilityAtlas   = state.myDdgiGfx.myVisibilityAtlas;
    gpu.myIrradianceHistory = state.myDdgiGfx.myIrradianceHistory;
    gpu.myVisibilityHistory = state.myDdgiGfx.myVisibilityHistory;

    Gfx_DdgiPass::RecordInput input{};
    input.myPush        = push;
    input.myAtlasWidth  = state.myDdgiProbeCountX * state.myDdgiProbeCountY;
    input.myAtlasHeight = state.myDdgiProbeCountZ;
    input.myDebugLabels = aCore.AreCommandDebugLabelsEnabled();

    Gfx_DdgiPass::RecordMaterialBake( frameCmd.Get(), state.myDdgiGfx );
    Gfx_DdgiPass::RecordProbeUpdate( frameCmd.Get(), gpu, input );
    state.myDdgiRecordedFrame = aCore.myFrameCtx.myFrameNumber;

    state.myDdgiAtlasReadable     = true;
    state.myDdgiHistoryForceReset = false;
    state.myDdgiPrevVolumeCenter  = aCore.myLightingSettings.myDdgiVolumeCenter;
    state.myDdgiPrevVolumeExtents = aCore.myLightingSettings.myDdgiVolumeExtents;
    state.myDdgiPrevEnabled       = true;

    if ( aCore.myLightingSettings.myDdgiStaggeredUpdate ) {
        state.myDdgiUpdateCursor = ( state.myDdgiUpdateCursor + budget ) % state.myDdgiTotalProbeCount;
    }
}

void RecordDraw( Vk_Renderer& aCore, VkCommandBuffer aCommandBuffer, uint32_t aFrameIndex ) {
    Vk_DeferredLightingState& state = aCore.myPasses.myDeferredLightingState;
    if ( !state.myInitialized || aFrameIndex >= MAX_FRAMES_IN_FLIGHT || !aCore.myGfxRhiDevice ) {
        return;
    }

    static bool sDrawLoggedOnce = false;

    UpdateAoDescriptorBinding( aCore, aFrameIndex );

    Vk_FrameCmd::Scope frameCmd = Vk_FrameCmd::Bind( aCore, aCommandBuffer );
    if ( !frameCmd ) {
        return;
    }

    Gfx_DeferredLightingPass::GpuResources gpu{};
    gpu.myPipeline = state.myDeferredGfx.myPipeline;
    gpu.myLayout   = state.myDeferredGfx.myLayout;
    gpu.mySet      = state.myDeferredGfx.mySets[ aFrameIndex ];

    Gfx_DeferredLightingPass::RecordInput input{};
    input.myPush        = BuildPushConstants( aCore );
    input.myDebugLabels = aCore.AreCommandDebugLabelsEnabled();

    Gfx_DeferredLightingPass::RecordDraw( frameCmd.Get(), gpu, input );

    if ( !sDrawLoggedOnce ) {
        UtilLogger::Info( "FG",
                          "DeferredLighting resolve: tiles=" + std::to_string( input.myPush.tilesX ) + "x" + std::to_string( input.myPush.tilesY ) + " (depth slice 0 stub)" );
        sDrawLoggedOnce = true;
    }
}

}  // namespace Vk_DeferredLightingPass
