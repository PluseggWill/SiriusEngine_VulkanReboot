// Module: Vk_GBufferPass - HybridDeferred GBuffer shell over Gfx_GBufferPass.
#include "Vk_GBufferPass.h"

#include "../Gfx/Gfx_FrameDebugToggles.h"
#include "../Gfx/Gfx_RenderPipeline.h"
#include "../Gfx/Lighting/Gfx_LightingMath.h"
#include "../Util/Util_Loader.h"
#include "../Util/Util_Logger.h"
#include "Vk_AoPass.h"
#include "Vk_ClusterBuildPass.h"
#include "Vk_DeferredLightingPass.h"
#include "Vk_DepthPyramidPass.h"
#include "Vk_FrameUniformUploader.h"
#include "Vk_GfxPipelineCache.h"
#include "Vk_HybridFrameExecutor.h"
#include "Vk_PostProcessPass.h"
#include "Vk_Renderer.h"
#include "Vk_RhiBackend.h"
#include "Vk_ScenePasses.h"
#include "Vk_ShadowAoSoftPass.h"
#include "Vk_ShadowMapPass.h"

#include <fstream>
#include <glm/glm.hpp>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr const char* kGBufferVertSpv         = "VulkanDesktop/Shader_Generated/GBufferVert.spv";
constexpr const char* kGBufferFragSpv         = "VulkanDesktop/Shader_Generated/GBufferFrag.spv";
constexpr const char* kGBufferFragBindlessSpv = "VulkanDesktop/Shader_Generated/GBufferFrag_Bindless.spv";

std::vector< char > LoadSpirvBytes( const std::string& aPath ) {
    std::ifstream file( aPath, std::ios::ate | std::ios::binary );
    if ( !file.is_open() ) {
        throw std::runtime_error( "Vk_GBufferPass: failed to open shader " + aPath );
    }
    const size_t        fileSize = static_cast< size_t >( file.tellg() );
    std::vector< char > buffer( fileSize );
    file.seekg( 0 );
    file.read( buffer.data(), static_cast< std::streamsize >( fileSize ) );
    return buffer;
}

Rhi_Format ToRhiDepthFormat( VkFormat aFormat ) {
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

void ClearNativeMirrors( Vk_GBufferState& aState ) {
    aState.myAlbedo                  = {};
    aState.myNormalRoughness         = {};
    aState.myWorldPosition           = {};
    aState.myMotionVector            = {};
    aState.myEmissionOcclusion       = {};
    aState.myDepth                   = {};
    aState.myRenderPass              = VK_NULL_HANDLE;
    aState.myFramebuffer             = VK_NULL_HANDLE;
    aState.myGBufferPipeline         = VK_NULL_HANDLE;
    aState.myGBufferPipelineBindless = VK_NULL_HANDLE;
}

void SyncTextureMirror( const Rhi_Device& aDevice, Rhi_Texture aTexture, Vk_TextureResource& aOut ) {
    aOut.Image()      = RhiVulkan::TextureGetVkImage( aDevice, aTexture );
    aOut.ImageView()  = RhiVulkan::TextureGetVkView( aDevice, aTexture );
    aOut.Allocation() = VK_NULL_HANDLE;
}

void SyncNativeMirrors( Vk_Renderer& aCore ) {
    Vk_GBufferState& state = aCore.myPasses.myGBufferState;
    SyncTextureMirror( aCore.myGfxRhiDevice, state.myGfx.myAlbedo, state.myAlbedo );
    SyncTextureMirror( aCore.myGfxRhiDevice, state.myGfx.myNormalRoughness, state.myNormalRoughness );
    SyncTextureMirror( aCore.myGfxRhiDevice, state.myGfx.myWorldPosition, state.myWorldPosition );
    SyncTextureMirror( aCore.myGfxRhiDevice, state.myGfx.myMotionVector, state.myMotionVector );
    SyncTextureMirror( aCore.myGfxRhiDevice, state.myGfx.myEmissionOcclusion, state.myEmissionOcclusion );
    SyncTextureMirror( aCore.myGfxRhiDevice, state.myGfx.myDepth, state.myDepth );
    state.myRenderPass              = RhiVulkan::RenderPassGetVk( aCore.myGfxRhiDevice, state.myGfx.myRenderPass );
    state.myFramebuffer             = RhiVulkan::FramebufferGetVk( aCore.myGfxRhiDevice, state.myGfx.myFramebuffer );
    state.myGBufferPipeline         = RhiVulkan::PipelineGetVk( aCore.myGfxRhiDevice, state.myGfx.myPipeline );
    state.myGBufferPipelineBindless = RhiVulkan::PipelineGetVk( aCore.myGfxRhiDevice, state.myGfx.myBindlessPipeline );
}

void RebuildGBufferPipelines( Vk_Renderer& aCore ) {
    if ( !aCore.myGfxRhiDevice || !aCore.myPasses.myGBufferState.myGfx.myResourcesReady || aCore.mySceneGpuCtx.myPipelineLayout == VK_NULL_HANDLE ) {
        return;
    }

    const std::string         vertPath = UtilLoader::ResolvePath( aCore.EngineConfig(), kGBufferVertSpv );
    const std::string         fragPath = UtilLoader::ResolvePath( aCore.EngineConfig(), kGBufferFragSpv );
    const std::vector< char > vertSpv  = LoadSpirvBytes( vertPath );
    const std::vector< char > fragSpv  = LoadSpirvBytes( fragPath );

    Rhi_PipelineLayout  batchLayout = RhiVulkan::PipelineLayoutAdopt( aCore.myGfxRhiDevice, aCore.mySceneGpuCtx.myPipelineLayout );
    Rhi_PipelineLayout  bindlessLayout{};
    std::vector< char > bindlessFragSpv;
    if ( aCore.myRhi.myDeviceCtx.myMaterialPath == Vk_RenderMaterialPath::Bindless && aCore.mySceneGpuCtx.myBindlessPipelineLayout != VK_NULL_HANDLE ) {
        bindlessLayout                     = RhiVulkan::PipelineLayoutAdopt( aCore.myGfxRhiDevice, aCore.mySceneGpuCtx.myBindlessPipelineLayout );
        const std::string bindlessFragPath = UtilLoader::ResolvePath( aCore.EngineConfig(), kGBufferFragBindlessSpv );
        bindlessFragSpv                    = LoadSpirvBytes( bindlessFragPath );
    }

    Gfx_GBufferPass::PipelineInitDesc desc{};
    desc.myBatchLayout       = batchLayout;
    desc.myBindlessLayout    = bindlessLayout;
    desc.myVertSpirv         = vertSpv.data();
    desc.myVertSpirvBytes    = vertSpv.size();
    desc.myFragSpirv         = fragSpv.data();
    desc.myFragSpirvBytes    = fragSpv.size();
    desc.myBindlessFragSpirv = bindlessFragSpv.empty() ? nullptr : bindlessFragSpv.data();
    desc.myBindlessFragBytes = bindlessFragSpv.size();
    desc.myCreateBindless    = static_cast< bool >( bindlessLayout );

    if ( !Gfx_GBufferPass::RecreatePipelines( aCore.myGfxRhiDevice, desc, aCore.myPasses.myGBufferState.myGfx ) ) {
        if ( batchLayout ) {
            Rhi::DeviceDestroyPipelineLayout( aCore.myGfxRhiDevice, batchLayout );
        }
        if ( bindlessLayout ) {
            Rhi::DeviceDestroyPipelineLayout( aCore.myGfxRhiDevice, bindlessLayout );
        }
        throw std::runtime_error( "Vk_GBufferPass: Gfx RecreatePipelines failed" );
    }

    if ( batchLayout ) {
        Rhi::DeviceDestroyPipelineLayout( aCore.myGfxRhiDevice, batchLayout );
    }
    if ( bindlessLayout ) {
        Rhi::DeviceDestroyPipelineLayout( aCore.myGfxRhiDevice, bindlessLayout );
    }

    SyncNativeMirrors( aCore );
    UtilLogger::Info( "PIPELINE", "GBuffer pipelines created (Gfx)." );
}

void RebuildResources( Vk_Renderer& aCore ) {
    if ( !aCore.myGfxRhiDevice || aCore.mySwapchainCtx.mySwapChainExtent.width == 0 ) {
        return;
    }

    const Rhi_Format depthFormat = ToRhiDepthFormat( aCore.Rhi().FindDepthFormat() );
    if ( depthFormat == Rhi_Format::Undefined ) {
        throw std::runtime_error( "Vk_GBufferPass: unsupported depth format" );
    }

    Gfx_GBufferPass::ResourcesInitDesc desc{};
    desc.myWidth       = aCore.mySwapchainCtx.mySwapChainExtent.width;
    desc.myHeight      = aCore.mySwapchainCtx.mySwapChainExtent.height;
    desc.myDepthFormat = depthFormat;
    if ( !Gfx_GBufferPass::CreateOrRecreateResources( aCore.myGfxRhiDevice, desc, aCore.myPasses.myGBufferState.myGfx ) ) {
        throw std::runtime_error( "Vk_GBufferPass: Gfx CreateOrRecreateResources failed" );
    }

    SyncNativeMirrors( aCore );
    RebuildGBufferPipelines( aCore );
}

}  // namespace

namespace Vk_GBufferPass {

bool IsActive( const Vk_Renderer& aCore ) {
    return aCore.RenderFeatures().myHybridDeferred;
}

void Destroy( Vk_Renderer& aCore ) {
    if ( !aCore.myPasses.myGBufferState.myInitialized ) {
        return;
    }
    if ( aCore.myRhi.myDeviceCtx.myDevice != VK_NULL_HANDLE ) {
        vkDeviceWaitIdle( aCore.myRhi.myDeviceCtx.myDevice );
    }
    if ( aCore.myGfxRhiDevice ) {
        Gfx_GBufferPass::Destroy( aCore.myGfxRhiDevice, aCore.myPasses.myGBufferState.myGfx );
    }
    ClearNativeMirrors( aCore.myPasses.myGBufferState );
    aCore.myPasses.myGBufferState.myInitialized = false;
}

void RecreateForExtent( Vk_Renderer& aCore ) {
    // ForwardLit never calls Init; skip swapchain resize work when hybrid path is inactive.
    if ( !aCore.myPasses.myGBufferState.myInitialized ) {
        return;
    }
    RebuildResources( aCore );
    Vk_DepthPyramidPass::RecreateForExtent( aCore );
    Vk_SsrPass::RecreateForExtent( aCore );
    Vk_AoPass::RecreateForExtent( aCore );
    Vk_ShadowAoSoftPass::RecreateForExtent( aCore );
    Vk_PostProcessPass::RecreateForExtent( aCore );
    Vk_DeferredLightingPass::RecreateForExtent( aCore );
    Vk_GfxPipelineCache::CreateHybridResolveGfxPipelines( aCore );
}

void RecreatePipelines( Vk_Renderer& aCore ) {
    if ( !aCore.myPasses.myGBufferState.myInitialized ) {
        return;
    }
    RebuildGBufferPipelines( aCore );
}

void Init( Vk_Renderer& aCore ) {
    if ( aCore.myPasses.myGBufferState.myInitialized ) {
        return;
    }
    UtilLogger::Info( "FG", "Vk_GBufferPass::Init (Gfx create)." );
    RebuildResources( aCore );
    aCore.myPasses.myGBufferState.myInitialized = true;
}

void RecordFrame( Vk_Renderer& aCore, const Gfx_FrameDebugToggles& aToggles, VkCommandBuffer aCommandBuffer, uint32_t anImageIndex,
                  const std::array< VkViewport, kGfxMaxRenderViews >& aViewports, const std::array< VkRect2D, kGfxMaxRenderViews >& aScissors,
                  const std::array< VkDescriptorSet, kGfxMaxRenderViews >& aFrameDescriptors, uint32_t aViewCount,
                  const std::array< Gfx_FrameRenderPacket, kGfxMaxRenderViews >& aViewPackets ) {

    static bool sIndirectPathLoggedOnce    = false;
    static bool sGpuIndirectPathLoggedOnce = false;

    Vk_HybridFrameExecutorContext fgCtx{};
    fgCtx.myCore             = &aCore;
    fgCtx.myToggles          = &aToggles;
    fgCtx.myCommandBuffer    = aCommandBuffer;
    fgCtx.myImageIndex       = anImageIndex;
    fgCtx.myFrameIndex       = aCore.myFrameCtx.myCurrentFrame;
    fgCtx.myViewports        = &aViewports;
    fgCtx.myScissors         = &aScissors;
    fgCtx.myFrameDescriptors = &aFrameDescriptors;
    fgCtx.myViewCount        = aViewCount;
    fgCtx.myViewPackets      = &aViewPackets;

    Gfx_PipelineBuildInput buildInput{};
    buildInput.myLighting                  = aCore.myLightingSettings;
    buildInput.myAo                        = aCore.myAoSettings;
    buildInput.mySunDirectionTowardLight   = glm::normalize( glm::vec3( aCore.myEnvironmentData.mySunlightDirection ) );
    buildInput.myReady.myShadowMap         = aCore.myPasses.myShadowMapState.myInitialized;
    buildInput.myReady.myDepthPyramid      = aCore.myPasses.myDepthPyramidState.myInitialized;
    buildInput.myReady.mySsr               = aCore.myPasses.mySsrState.myInitialized;
    buildInput.myReady.myAo                = aCore.myPasses.myAoState.myInitialized;
    buildInput.myReady.myShadowAoSoft      = aCore.myPasses.myShadowAoSoftState.myInitialized;
    buildInput.myReady.myDeferredLighting  = aCore.myPasses.myDeferredLightingState.myInitialized;
    buildInput.myReady.myPostHybridResolve = Vk_PostProcessPass::HasHybridResolve( aCore );
    fgCtx.myEnable                         = Gfx_RenderPipeline::ResolveEnableFlags( buildInput );

    Vk_HybridFrameExecutor::Execute( fgCtx );

    constexpr uint32_t           viewIndex        = 0;
    const Gfx_FrameRenderPacket* packet           = viewIndex < aViewCount ? &aViewPackets[ viewIndex ] : nullptr;
    const bool                   legacyDirectDraw = aToggles.myLegacyDirectDraw;
    const bool                   gpuCullRecord    = aToggles.myGpuCullEnabled && !legacyDirectDraw;

    if ( aViewCount > 0 && packet != nullptr && gpuCullRecord && !sGpuIndirectPathLoggedOnce ) {
        UtilLogger::Info( "RENDER", "Scene record using GPU-filled slot indirect (EntityCull.comp -> myGpuCullIndirectBuffer)." );
        sGpuIndirectPathLoggedOnce = true;
    }

    if ( aViewCount > 0 && packet != nullptr && !legacyDirectDraw && !gpuCullRecord && !sIndirectPathLoggedOnce ) {
        UtilLogger::Info( "RENDER", "Scene record using CPU-filled indirect draws (draw templates uploaded each frame)." );
        sIndirectPathLoggedOnce = true;
    }
}

}  // namespace Vk_GBufferPass
