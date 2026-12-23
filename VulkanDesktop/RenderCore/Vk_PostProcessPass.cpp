// Module: Vk_PostProcessPass — HDR hybrid resolve target + tonemap/bloom to swapchain.
#include "Vk_PostProcessPass.h"

#include "../Gfx/PostEffect/Gfx_PostProcessPass.h"
#include "../Gfx/PostEffect/Gfx_PostSettings.h"
#include "../Util/Util_EngineConfig.h"
#include "../Util/Util_Loader.h"
#include "../Util/Util_Logger.h"
#include "Vk_FrameCmd.h"
#include "Vk_FrameLimits.h"
#include "Vk_Renderer.h"
#include "Vk_RhiBackend.h"
#include "Vk_RhiConversions.h"

#include "../Rhi/Rhi_Device.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

Rhi_ImageLayout TextureLayout( Vk_Renderer& aCore, Rhi_Texture aTexture ) {
    return VkRhiConvert::FromVkLayout( RhiVulkan::TextureGetVkLayout( aCore.myGfxRhiDevice, aTexture ) );
}

void NoteTextureLayout( Vk_Renderer& aCore, Rhi_Texture aTexture, Rhi_ImageLayout aLayout ) {
    RhiVulkan::TextureNoteVkLayout( aCore.myGfxRhiDevice, aTexture, VkRhiConvert::ToVkLayout( aLayout ) );
}

constexpr char kTonemapVertSpv[]    = "VulkanDesktop/Shader_Generated/TonemapVert.spv";
constexpr char kTonemapFragSpv[]    = "VulkanDesktop/Shader_Generated/TonemapFrag.spv";
constexpr char kBloomThresholdSpv[] = "VulkanDesktop/Shader_Generated/BloomThreshold.spv";
constexpr char kBloomBlurSpv[]      = "VulkanDesktop/Shader_Generated/BloomBlur.spv";
constexpr char kTaaResolveSpv[]     = "VulkanDesktop/Shader_Generated/TaaResolve.spv";

VkExtent2D BloomExtent( const VkExtent2D& aFullExtent ) {
    return { std::max( 1u, aFullExtent.width / 2 ), std::max( 1u, aFullExtent.height / 2 ) };
}

bool UseTaaResolvedPostSource( const Vk_Renderer& aCore ) {
    const auto& gfx = aCore.myPasses.myPostProcessState.myGfx;
    return aCore.myPostSettings.myTaaEnabled && static_cast< bool >( gfx.myTaaResolved );
}

Rhi_Texture PostSourceTexture( const Vk_Renderer& aCore ) {
    const auto& gfx = aCore.myPasses.myPostProcessState.myGfx;
    return UseTaaResolvedPostSource( aCore ) ? gfx.myTaaResolved : gfx.mySceneColor;
}

Rhi_Texture TonemapSourceTexture( const Vk_Renderer& aCore ) {
    const auto& gfx = aCore.myPasses.myPostProcessState.myGfx;
    if ( aCore.myPostSettings.myTaaEnabled && aCore.myPostSettings.myTaaDebugMode > 0 && gfx.myTaaDebug ) {
        return gfx.myTaaDebug;
    }
    return PostSourceTexture( aCore );
}

bool CreateOrRefreshImages( Vk_Renderer& aCore ) {
    if ( !aCore.myGfxRhiDevice ) {
        return false;
    }
    Vk_PostProcessState& state = aCore.myPasses.myPostProcessState;

    Gfx_PostProcessPass::ImageInitDesc imageDesc{};
    imageDesc.myWidth  = aCore.mySwapchainCtx.mySwapChainExtent.width;
    imageDesc.myHeight = aCore.mySwapchainCtx.mySwapChainExtent.height;
    if ( !Gfx_PostProcessPass::CreateOrRecreateImages( aCore.myGfxRhiDevice, imageDesc, state.myGfx ) ) {
        return false;
    }
    return state.myGfx.myImagesReady;
}

void UpdateComputeDescriptors( Vk_Renderer& aCore, uint32_t aFrameIndex = 0xffffffffu ) {
    Vk_PostProcessState& state = aCore.myPasses.myPostProcessState;
    Rhi_Device&          rhi   = aCore.myGfxRhiDevice;
    if ( !rhi || !state.myGfx.mySetsAllocated || !state.myGfx.myImagesReady ) {
        return;
    }

    Gfx_PostProcessPass::DescriptorUpdateDesc desc{};
    desc.myFramesInFlight      = MAX_FRAMES_IN_FLIGHT;
    desc.myTaaHistoryReadIndex = 1u - state.myGfx.myTaaHistoryWriteIndex;
    desc.myFrameIndex          = aFrameIndex;
    desc.myMotionVector        = aCore.myPasses.myGBufferState.myGfx.myMotionVector;
    desc.myCurrentDepth        = aCore.myPasses.myGBufferState.myGfx.myDepth;
    desc.myWorldPosition       = aCore.myPasses.myGBufferState.myGfx.myWorldPosition;
    desc.myBloomSource         = PostSourceTexture( aCore );
    Gfx_PostProcessPass::UpdateComputeDescriptors( rhi, desc, state.myGfx );
}

void UpdateTonemapDescriptors( Vk_Renderer& aCore, uint32_t aFrameIndex = 0xffffffffu ) {
    Vk_PostProcessState& state = aCore.myPasses.myPostProcessState;
    Rhi_Device&          rhi   = aCore.myGfxRhiDevice;
    if ( !rhi || !state.myGfx.myTonemapReady || !state.myGfx.myImagesReady ) {
        return;
    }

    Gfx_PostProcessPass::TonemapDescriptorUpdateDesc desc{};
    desc.myFramesInFlight = MAX_FRAMES_IN_FLIGHT;
    desc.myFrameIndex     = aFrameIndex;
    desc.myUseTaaResolved = aCore.myPostSettings.myTaaEnabled && static_cast< bool >( state.myGfx.myTaaResolved );
    desc.mySourceOverride = TonemapSourceTexture( aCore );
    Gfx_PostProcessPass::UpdateTonemapDescriptors( rhi, desc, state.myGfx );
}

uint32_t SwapchainSampleCount( const Vk_Renderer& aCore ) {
    switch ( aCore.mySwapchainCtx.myMSAASamples ) {
    case VK_SAMPLE_COUNT_2_BIT:
        return 2;
    case VK_SAMPLE_COUNT_4_BIT:
        return 4;
    case VK_SAMPLE_COUNT_8_BIT:
        return 8;
    default:
        return 1;
    }
}

void CreateHybridRenderPass( Vk_Renderer& aCore ) {
    if ( !aCore.myGfxRhiDevice ) {
        throw std::runtime_error( "Vk_PostProcessPass: myGfxRhiDevice required for hybrid render pass" );
    }

    Rhi_Device& rhi          = aCore.myGfxRhiDevice;
    uint32_t    depthSamples = 1;
    switch ( aCore.mySwapchainCtx.myMSAASamples ) {
    case VK_SAMPLE_COUNT_2_BIT:
        depthSamples = 2;
        break;
    case VK_SAMPLE_COUNT_4_BIT:
        depthSamples = 4;
        break;
    case VK_SAMPLE_COUNT_8_BIT:
        depthSamples = 8;
        break;
    default:
        depthSamples = 1;
        break;
    }

    Rhi_Format depthFormat = Rhi_Format::Undefined;
    switch ( aCore.Rhi().FindDepthFormat() ) {
    case VK_FORMAT_D32_SFLOAT:
        depthFormat = Rhi_Format::D32_Sfloat;
        break;
    case VK_FORMAT_D32_SFLOAT_S8_UINT:
        depthFormat = Rhi_Format::D32_Sfloat_S8_Uint;
        break;
    case VK_FORMAT_D24_UNORM_S8_UINT:
        depthFormat = Rhi_Format::D24_Unorm_S8_Uint;
        break;
    default:
        throw std::runtime_error( "Vk_PostProcessPass: unsupported depth format for hybrid render pass" );
    }

    std::array< Rhi::AttachmentDesc, 2 > attachments{};
    attachments[ 0 ].myFormat        = Rhi_Format::RGBA16_Sfloat;
    attachments[ 0 ].myLoadOp        = Rhi_AttachmentLoadOp::Clear;
    attachments[ 0 ].myStoreOp       = Rhi_AttachmentStoreOp::Store;
    attachments[ 0 ].myInitialLayout = Rhi_ImageLayout::Undefined;
    attachments[ 0 ].myFinalLayout   = Rhi_ImageLayout::ShaderReadOnly;
    attachments[ 0 ].mySampleCount   = 1;

    attachments[ 1 ].myFormat        = depthFormat;
    attachments[ 1 ].myLoadOp        = Rhi_AttachmentLoadOp::Load;
    attachments[ 1 ].myStoreOp       = Rhi_AttachmentStoreOp::Store;
    attachments[ 1 ].myInitialLayout = Rhi_ImageLayout::DepthStencilAttachment;
    attachments[ 1 ].myFinalLayout   = Rhi_ImageLayout::DepthStencilAttachment;
    attachments[ 1 ].mySampleCount   = depthSamples;

    const uint32_t      colorIdx = 0;
    Rhi::RenderPassDesc rpDesc{};
    rpDesc.myAttachments                 = attachments.data();
    rpDesc.myAttachmentCount             = static_cast< uint32_t >( attachments.size() );
    rpDesc.myColorAttachmentIndices      = &colorIdx;
    rpDesc.myColorAttachmentCount        = 1;
    rpDesc.myHasDepthStencil             = true;
    rpDesc.myDepthStencilAttachmentIndex = 1;

    aCore.myPasses.myPostProcessState.myRhiHybridRenderPass = Rhi::DeviceCreateRenderPass( rhi, rpDesc );
    aCore.myPasses.myPostProcessState.myHybridRenderPass    = RhiVulkan::RenderPassGetVk( rhi, aCore.myPasses.myPostProcessState.myRhiHybridRenderPass );
    if ( !aCore.myPasses.myPostProcessState.myRhiHybridRenderPass || aCore.myPasses.myPostProcessState.myHybridRenderPass == VK_NULL_HANDLE ) {
        throw std::runtime_error( "Vk_PostProcessPass: DeviceCreateRenderPass hybrid failed" );
    }
}

void CreateHybridFramebuffer( Vk_Renderer& aCore ) {
    if ( !aCore.myGfxRhiDevice || !aCore.myPasses.myPostProcessState.myRhiHybridRenderPass || !aCore.myPasses.myPostProcessState.myGfx.mySceneColor ) {
        throw std::runtime_error( "Vk_PostProcessPass: hybrid render pass + Gfx scene color required before framebuffer" );
    }

    Rhi_Device& rhi      = aCore.myGfxRhiDevice;
    Rhi_Texture colorTex = aCore.myPasses.myPostProcessState.myGfx.mySceneColor;
    Rhi_Texture depthTex =
        RhiVulkan::TextureAdopt( rhi, aCore.mySwapchainCtx.myDepthTexture.Image(), aCore.mySwapchainCtx.myDepthTexture.ImageView(), aCore.Rhi().FindDepthFormat(), 1 );
    const std::array< Rhi_Texture, 2 > attachments = { colorTex, depthTex };

    Rhi::FramebufferDesc fbDesc{};
    fbDesc.myRenderPass      = aCore.myPasses.myPostProcessState.myRhiHybridRenderPass;
    fbDesc.myAttachments     = attachments.data();
    fbDesc.myAttachmentCount = static_cast< uint32_t >( attachments.size() );
    fbDesc.myWidth           = aCore.mySwapchainCtx.mySwapChainExtent.width;
    fbDesc.myHeight          = aCore.mySwapchainCtx.mySwapChainExtent.height;

    aCore.myPasses.myPostProcessState.myRhiHybridFramebuffer = Rhi::DeviceCreateFramebuffer( rhi, fbDesc );
    aCore.myPasses.myPostProcessState.myHybridFramebuffer    = RhiVulkan::FramebufferGetVk( rhi, aCore.myPasses.myPostProcessState.myRhiHybridFramebuffer );
    Rhi::DeviceDestroyTexture( rhi, depthTex );
    if ( !aCore.myPasses.myPostProcessState.myRhiHybridFramebuffer || aCore.myPasses.myPostProcessState.myHybridFramebuffer == VK_NULL_HANDLE ) {
        throw std::runtime_error( "Vk_PostProcessPass: DeviceCreateFramebuffer hybrid failed" );
    }
}

std::vector< char > LoadSpirvFile( const std::string& aPath ) {
    std::ifstream file( aPath, std::ios::ate | std::ios::binary );
    if ( !file.is_open() ) {
        throw std::runtime_error( "Vk_PostProcessPass: failed to open shader " + aPath );
    }
    const size_t        fileSize = static_cast< size_t >( file.tellg() );
    std::vector< char > buffer( fileSize );
    file.seekg( 0 );
    file.read( buffer.data(), static_cast< std::streamsize >( fileSize ) );
    return buffer;
}

void DestroyHybridResolveRhi( Vk_Renderer& aCore ) {
    if ( !aCore.myGfxRhiDevice ) {
        aCore.myPasses.myPostProcessState.myHybridFramebuffer    = VK_NULL_HANDLE;
        aCore.myPasses.myPostProcessState.myHybridRenderPass     = VK_NULL_HANDLE;
        aCore.myPasses.myPostProcessState.myRhiHybridFramebuffer = {};
        aCore.myPasses.myPostProcessState.myRhiHybridRenderPass  = {};
        return;
    }
    Rhi_Device& rhi = aCore.myGfxRhiDevice;
    Rhi::DeviceDestroyFramebuffer( rhi, aCore.myPasses.myPostProcessState.myRhiHybridFramebuffer );
    Rhi::DeviceDestroyRenderPass( rhi, aCore.myPasses.myPostProcessState.myRhiHybridRenderPass );
    aCore.myPasses.myPostProcessState.myHybridFramebuffer = VK_NULL_HANDLE;
    aCore.myPasses.myPostProcessState.myHybridRenderPass  = VK_NULL_HANDLE;
}

bool CreateGfxComputeResources( Vk_Renderer& aCore ) {
    if ( !aCore.myGfxRhiDevice ) {
        return false;
    }
    Vk_PostProcessState& state = aCore.myPasses.myPostProcessState;
    if ( state.myGfx.myComputeReady ) {
        return true;
    }

    const std::vector< char > thresholdSpv = LoadSpirvFile( UtilLoader::ResolvePath( aCore.EngineConfig(), kBloomThresholdSpv ) );
    const std::vector< char > blurSpv      = LoadSpirvFile( UtilLoader::ResolvePath( aCore.EngineConfig(), kBloomBlurSpv ) );
    const std::vector< char > taaSpv       = LoadSpirvFile( UtilLoader::ResolvePath( aCore.EngineConfig(), kTaaResolveSpv ) );

    Gfx_PostProcessPass::ComputeInitDesc desc{};
    desc.myThresholdSpirv      = thresholdSpv.data();
    desc.myThresholdSpirvBytes = thresholdSpv.size();
    desc.myBlurSpirv           = blurSpv.data();
    desc.myBlurSpirvBytes      = blurSpv.size();
    desc.myTaaSpirv            = taaSpv.data();
    desc.myTaaSpirvBytes       = taaSpv.size();
    desc.myFramesInFlight      = MAX_FRAMES_IN_FLIGHT;
    return Gfx_PostProcessPass::CreateComputeResources( aCore.myGfxRhiDevice, desc, state.myGfx );
}

bool CreateGfxTonemapResources( Vk_Renderer& aCore ) {
    if ( !aCore.myGfxRhiDevice || aCore.mySwapchainCtx.myRenderPass == VK_NULL_HANDLE ) {
        return false;
    }
    Vk_PostProcessState& state = aCore.myPasses.myPostProcessState;

    const std::vector< char > vertSpv = LoadSpirvFile( UtilLoader::ResolvePath( aCore.EngineConfig(), kTonemapVertSpv ) );
    const std::vector< char > fragSpv = LoadSpirvFile( UtilLoader::ResolvePath( aCore.EngineConfig(), kTonemapFragSpv ) );

    Gfx_PostProcessPass::TonemapInitDesc desc{};
    desc.myVertSpirv      = vertSpv.data();
    desc.myVertSpirvBytes = vertSpv.size();
    desc.myFragSpirv      = fragSpv.data();
    desc.myFragSpirvBytes = fragSpv.size();
    // Swapchain RP borrow, only needed while the tonemap pipeline is (re)created.
    desc.myRenderPass     = RhiVulkan::RenderPassAdopt( aCore.myGfxRhiDevice, aCore.mySwapchainCtx.myRenderPass );
    desc.mySampleCount    = SwapchainSampleCount( aCore );
    desc.myFramesInFlight = MAX_FRAMES_IN_FLIGHT;

    const bool created = state.myGfx.myTonemapReady ? Gfx_PostProcessPass::CreateOrRecreateTonemapPipeline( aCore.myGfxRhiDevice, desc, state.myGfx )
                                                    : Gfx_PostProcessPass::CreateTonemapResources( aCore.myGfxRhiDevice, desc, state.myGfx );
    Rhi::DeviceDestroyRenderPass( aCore.myGfxRhiDevice, desc.myRenderPass );
    return created;
}

void CreatePipelineResources( Vk_Renderer& aCore ) {
    if ( aCore.mySwapchainCtx.myRenderPass == VK_NULL_HANDLE ) {
        throw std::runtime_error( "Vk_PostProcessPass: swapchain render pass is required" );
    }
    if ( !aCore.myGfxRhiDevice ) {
        throw std::runtime_error( "Vk_PostProcessPass: myGfxRhiDevice required for Gfx Init" );
    }

    if ( !CreateGfxComputeResources( aCore ) ) {
        throw std::runtime_error( "Vk_PostProcessPass: Gfx CreateComputeResources failed" );
    }
    if ( !CreateGfxTonemapResources( aCore ) ) {
        throw std::runtime_error( "Vk_PostProcessPass: Gfx CreateTonemapResources failed" );
    }
}

void RebuildResources( Vk_Renderer& aCore ) {
    if ( aCore.myRhi.myDeviceCtx.myDevice == VK_NULL_HANDLE || aCore.mySwapchainCtx.mySwapChainExtent.width == 0 ) {
        return;
    }
    if ( !aCore.myGfxRhiDevice ) {
        throw std::runtime_error( "Vk_PostProcessPass: myGfxRhiDevice required for RebuildResources" );
    }

    // Extent-scoped only (RP/FB). Sampler + compute/tonemap layouts live for pass lifetime — never destroy them here.
    DestroyHybridResolveRhi( aCore );
    aCore.myPasses.myPostProcessState.myDeletionQueue.flush();
    Vk_PostProcessState& state         = aCore.myPasses.myPostProcessState;
    state.myGfx.myTaaHistoryReady      = false;
    state.myGfx.myTaaHistoryWriteIndex = 0u;

    if ( !CreateOrRefreshImages( aCore ) ) {
        throw std::runtime_error( "Vk_PostProcessPass: Gfx CreateOrRecreateImages failed" );
    }

    CreateHybridRenderPass( aCore );
    CreateHybridFramebuffer( aCore );

    const uint32_t width  = aCore.mySwapchainCtx.mySwapChainExtent.width;
    const uint32_t height = aCore.mySwapchainCtx.mySwapChainExtent.height;
    UtilLogger::Info( "POST", "HDR scene color: extent=" + std::to_string( width ) + "x" + std::to_string( height ) + " format=R16G16B16A16_SFLOAT (Gfx)" );

    if ( state.myGfx.mySetsAllocated ) {
        UpdateComputeDescriptors( aCore );
    }
    if ( state.myGfx.myTonemapReady ) {
        UpdateTonemapDescriptors( aCore );
    }
    if ( !CreateGfxTonemapResources( aCore ) ) {
        throw std::runtime_error( "Vk_PostProcessPass: Gfx CreateOrRecreateTonemapPipeline failed" );
    }
}

void RecordBloom( Vk_Renderer& aCore, Rhi_CommandList& aCmd, uint32_t aFrameIndex ) {
    Vk_PostProcessState&    state = aCore.myPasses.myPostProcessState;
    const auto&             gfx   = state.myGfx;
    const Gfx_PostSettings& post  = aCore.myPostSettings;
    if ( !post.myBloomEnabled ) {
        return;
    }
    const VkExtent2D bloomExtent = BloomExtent( aCore.mySwapchainCtx.mySwapChainExtent );

    Gfx_PostProcessPass::BloomGpu gpu{};
    gpu.myThresholdPipeline = gfx.myThresholdPipeline;
    gpu.myThresholdLayout   = gfx.myThresholdLayout;
    gpu.myThresholdSet      = gfx.myThresholdSets[ aFrameIndex ];
    gpu.myBlurPipeline      = gfx.myBlurPipeline;
    gpu.myBlurLayout        = gfx.myBlurLayout;
    gpu.myBlurHorizSet      = gfx.myBlurHorizSets[ aFrameIndex ];
    gpu.myBlurVertSet       = gfx.myBlurVertSets[ aFrameIndex ];
    gpu.mySourceColor       = PostSourceTexture( aCore );
    gpu.myBloomPing         = gfx.myBloomPing;
    gpu.myBloomPong         = gfx.myBloomPong;

    Rhi_ImageLayout sourceLayout = TextureLayout( aCore, gpu.mySourceColor );
    Rhi_ImageLayout pingLayout   = TextureLayout( aCore, gfx.myBloomPing );
    Rhi_ImageLayout pongLayout   = TextureLayout( aCore, gfx.myBloomPong );

    Gfx_PostProcessPass::BloomInput input{};
    input.myWidth        = bloomExtent.width;
    input.myHeight       = bloomExtent.height;
    input.myThreshold    = post.myBloomThreshold;
    input.mySoftKnee     = post.myBloomSoftKnee;
    input.mySourceLayout = &sourceLayout;
    input.myPingLayout   = &pingLayout;
    input.myPongLayout   = &pongLayout;

    Gfx_PostProcessPass::RecordBloom( aCmd, gpu, input );

    NoteTextureLayout( aCore, gpu.mySourceColor, sourceLayout );
    NoteTextureLayout( aCore, gfx.myBloomPing, pingLayout );
    NoteTextureLayout( aCore, gfx.myBloomPong, pongLayout );
}

void RecordTaaResolve( Vk_Renderer& aCore, Rhi_CommandList& aCmd, uint32_t aFrameIndex ) {
    Vk_PostProcessState&    state = aCore.myPasses.myPostProcessState;
    auto&                   gfx   = state.myGfx;
    const Gfx_PostSettings& post  = aCore.myPostSettings;
    if ( !post.myTaaEnabled ) {
        gfx.myTaaHistoryReady = false;
        return;
    }

    if ( !aCore.myTemporalState.myHistoryValid ) {
        gfx.myTaaHistoryReady = false;
    }

    const uint32_t   writeIndex = gfx.myTaaHistoryWriteIndex;
    const uint32_t   readIndex  = 1u - writeIndex;
    const VkExtent2D extent     = aCore.mySwapchainCtx.mySwapChainExtent;

    Gfx_PostProcessPass::TaaGpu gpu{};
    gpu.myPipeline          = gfx.myTaaPipeline;
    gpu.myLayout            = gfx.myTaaLayout;
    gpu.mySet               = gfx.myTaaSets[ aFrameIndex ];
    gpu.mySceneColor        = gfx.mySceneColor;
    gpu.myCurrentDepth      = aCore.myPasses.myGBufferState.myGfx.myDepth;
    gpu.myWorldPosition     = aCore.myPasses.myGBufferState.myGfx.myWorldPosition;
    gpu.myResolved          = gfx.myTaaResolved;
    gpu.myDebug             = gfx.myTaaDebug;
    gpu.myHistoryRead       = ( readIndex == 0u ) ? gfx.myTaaHistory0 : gfx.myTaaHistory1;
    gpu.myHistoryWrite      = ( writeIndex == 0u ) ? gfx.myTaaHistory0 : gfx.myTaaHistory1;
    gpu.myDepthHistoryRead  = ( readIndex == 0u ) ? gfx.myTaaDepthHistory0 : gfx.myTaaDepthHistory1;
    gpu.myDepthHistoryWrite = ( writeIndex == 0u ) ? gfx.myTaaDepthHistory0 : gfx.myTaaDepthHistory1;

    Rhi_ImageLayout sceneLayout         = TextureLayout( aCore, gfx.mySceneColor );
    Rhi_ImageLayout currentDepthLayout  = TextureLayout( aCore, gpu.myCurrentDepth );
    Rhi_ImageLayout worldPositionLayout = TextureLayout( aCore, gpu.myWorldPosition );
    Rhi_ImageLayout resolvedLayout      = TextureLayout( aCore, gfx.myTaaResolved );
    Rhi_ImageLayout debugLayout         = TextureLayout( aCore, gfx.myTaaDebug );
    Rhi_ImageLayout histReadLayout      = TextureLayout( aCore, gpu.myHistoryRead );
    Rhi_ImageLayout histWriteLayout     = TextureLayout( aCore, gpu.myHistoryWrite );
    Rhi_ImageLayout depthReadLayout     = TextureLayout( aCore, gpu.myDepthHistoryRead );
    Rhi_ImageLayout depthWriteLayout    = TextureLayout( aCore, gpu.myDepthHistoryWrite );

    Gfx_PostProcessPass::TaaInput input{};
    input.myWidth                  = extent.width;
    input.myHeight                 = extent.height;
    input.myPush.historyBlend      = post.myTaaBlend;
    input.myPush.historyValid      = ( aCore.myTemporalState.myHistoryValid && gfx.myTaaHistoryReady ) ? 1.0f : 0.0f;
    input.myPush.varianceGamma     = post.myTaaVarianceGamma;
    input.myPush.sharpen           = post.myTaaSharpen;
    const glm::vec2 jitterDeltaPx  = aCore.myTemporalState.myJitterPixel - aCore.myTemporalState.myPrevJitterPixel;
    input.myPush.jitterDeltaPxX    = jitterDeltaPx.x;
    input.myPush.jitterDeltaPxY    = jitterDeltaPx.y;
    input.myPush.jitterPxX         = aCore.myTemporalState.myJitterPixel.x;
    input.myPush.jitterPxY         = aCore.myTemporalState.myJitterPixel.y;
    input.myPush.debugMode         = static_cast< float >( std::clamp( post.myTaaDebugMode, 0, 8 ) );
    const uint32_t debugHoldFrames = static_cast< uint32_t >( std::max( post.myTaaDebugHoldFrames, 1 ) );
    input.myPush.debugUpdate       = ( !gfx.myTaaHistoryReady || post.myTaaDebugMode <= 0 || ( aCore.myFrameCtx.myFrameNumber % debugHoldFrames ) == 0u ) ? 1.0f : 0.0f;
    input.myPush.prevViewProj      = aCore.myTemporalState.myPrevViewProj;
    input.mySceneLayout            = &sceneLayout;
    input.myCurrentDepthLayout     = &currentDepthLayout;
    input.myWorldPositionLayout    = &worldPositionLayout;
    input.myResolvedLayout         = &resolvedLayout;
    input.myDebugLayout            = &debugLayout;
    input.myHistoryReadLayout      = &histReadLayout;
    input.myHistoryWriteLayout     = &histWriteLayout;
    input.myDepthReadLayout        = &depthReadLayout;
    input.myDepthWriteLayout       = &depthWriteLayout;

    Gfx_PostProcessPass::RecordTaa( aCmd, gpu, input );

    NoteTextureLayout( aCore, gfx.mySceneColor, sceneLayout );
    NoteTextureLayout( aCore, gpu.myCurrentDepth, currentDepthLayout );
    NoteTextureLayout( aCore, gpu.myWorldPosition, worldPositionLayout );
    NoteTextureLayout( aCore, gfx.myTaaResolved, resolvedLayout );
    NoteTextureLayout( aCore, gfx.myTaaDebug, debugLayout );
    NoteTextureLayout( aCore, gpu.myHistoryRead, histReadLayout );
    NoteTextureLayout( aCore, gpu.myHistoryWrite, histWriteLayout );
    NoteTextureLayout( aCore, gpu.myDepthHistoryRead, depthReadLayout );
    NoteTextureLayout( aCore, gpu.myDepthHistoryWrite, depthWriteLayout );
    gfx.myTaaHistoryWriteIndex = 1u - gfx.myTaaHistoryWriteIndex;
    gfx.myTaaHistoryReady      = true;
}

}  // namespace

namespace Vk_PostProcessPass {

bool HasHybridResolve( const Vk_Renderer& aCore ) {
    return aCore.myPasses.myPostProcessState.myInitialized && aCore.myPasses.myPostProcessState.myHybridRenderPass != VK_NULL_HANDLE;
}

void MarkSceneColorShaderRead() {
    // Kept for API stability; scene color layout is backend-tracked after D1.
}

void Destroy( Vk_Renderer& aCore ) {
    if ( !aCore.myPasses.myPostProcessState.myInitialized ) {
        return;
    }
    Vk_PostProcessState& state = aCore.myPasses.myPostProcessState;
    state.myDeletionQueue.flush();
    DestroyHybridResolveRhi( aCore );
    if ( aCore.myGfxRhiDevice ) {
        Gfx_PostProcessPass::Destroy( aCore.myGfxRhiDevice, state.myGfx );
    }
    state.myInitialized = false;
}

void RecreateForExtent( Vk_Renderer& aCore ) {
    if ( !aCore.myPasses.myPostProcessState.myInitialized ) {
        return;
    }
    RebuildResources( aCore );
}

void Init( Vk_Renderer& aCore ) {
    if ( aCore.myPasses.myPostProcessState.myInitialized ) {
        RebuildResources( aCore );
        return;
    }
    if ( !aCore.RenderFeatures().myHybridDeferred ) {
        return;
    }
    UtilLogger::Info( "FG", "Vk_PostProcessPass::Init." );
    CreatePipelineResources( aCore );
    RebuildResources( aCore );
    aCore.myPasses.myPostProcessState.myInitialized = true;
}

void RecordPost( Vk_Renderer& aCore, VkCommandBuffer aCommandBuffer, uint32_t aImageIndex, uint32_t aFrameIndex ) {
    Vk_PostProcessState& state = aCore.myPasses.myPostProcessState;
    if ( !state.myInitialized || aFrameIndex >= MAX_FRAMES_IN_FLIGHT || !aCore.myGfxRhiDevice ) {
        return;
    }

    Vk_FrameCmd::Scope frameCmd = Vk_FrameCmd::Bind( aCore, aCommandBuffer );
    if ( !frameCmd ) {
        return;
    }

    // Update once before recording; TAA advances its history index during RecordTaaResolve.
    UpdateComputeDescriptors( aCore, aFrameIndex );
    RecordTaaResolve( aCore, frameCmd.Get(), aFrameIndex );
    RecordBloom( aCore, frameCmd.Get(), aFrameIndex );

    const Gfx_PostSettings& post   = aCore.myPostSettings;
    const VkExtent2D        extent = aCore.mySwapchainCtx.mySwapChainExtent;

    UpdateTonemapDescriptors( aCore, aFrameIndex );

    Gfx_PostProcessPass::TonemapGpu gpu{};
    gpu.myPipeline = state.myGfx.myTonemapPipeline;
    gpu.myLayout   = state.myGfx.myTonemapLayout;
    gpu.mySet      = state.myGfx.myTonemapSets[ aFrameIndex ];
    // Per-frame borrow of swapchain WSI objects; released right after RecordTonemap.
    gpu.myRenderPass  = RhiVulkan::RenderPassAdopt( aCore.myGfxRhiDevice, aCore.mySwapchainCtx.myRenderPass );
    gpu.myFramebuffer = RhiVulkan::FramebufferAdopt( aCore.myGfxRhiDevice, aCore.mySwapchainCtx.mySwapChainFrameBuffers[ aImageIndex ] );
    gpu.mySourceColor = TonemapSourceTexture( aCore );
    gpu.myBloomPing   = state.myGfx.myBloomPing;

    Rhi_ImageLayout sourceLayout = TextureLayout( aCore, gpu.mySourceColor );
    Rhi_ImageLayout pingLayout   = TextureLayout( aCore, state.myGfx.myBloomPing );

    Gfx_PostProcessPass::TonemapInput input{};
    input.myWidth               = extent.width;
    input.myHeight              = extent.height;
    input.myDebugLabels         = aCore.AreCommandDebugLabelsEnabled();
    input.myBloomEnabled        = post.myBloomEnabled;
    input.mySourceLayout        = &sourceLayout;
    input.myPingLayout          = &pingLayout;
    input.myPush.exposure       = post.myExposure;
    input.myPush.bloomIntensity = post.myBloomIntensity;
    input.myPush.tonemapEnabled = post.myTonemapEnabled ? 1u : 0u;
    input.myPush.bloomEnabled   = post.myBloomEnabled ? 1u : 0u;
    input.myPush.tonemapMode    = post.myTonemapMode != 0 ? 1u : 0u;

    Gfx_PostProcessPass::RecordTonemap( frameCmd.Get(), gpu, input );

    Rhi::DeviceDestroyRenderPass( aCore.myGfxRhiDevice, gpu.myRenderPass );
    Rhi::DeviceDestroyFramebuffer( aCore.myGfxRhiDevice, gpu.myFramebuffer );

    NoteTextureLayout( aCore, gpu.mySourceColor, sourceLayout );
    NoteTextureLayout( aCore, state.myGfx.myBloomPing, pingLayout );
}

}  // namespace Vk_PostProcessPass
