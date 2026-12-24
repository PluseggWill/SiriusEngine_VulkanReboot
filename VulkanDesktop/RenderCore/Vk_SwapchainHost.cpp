#include "Vk_SwapchainHost.h"

#include "../Rhi/Vulkan/Vk_NativeBridge.h"
#include "../Util/Util_EngineConfig.h"
#include "../Util/Util_Logger.h"
#include "Vk_ClusterBuildPass.h"
#include "Vk_DeferredLightingPass.h"
#include "Vk_GBufferPass.h"
#include "Vk_GfxPipelineCache.h"
#include "Vk_Renderer.h"
#include "Vk_Temporal.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr uint32_t kPreferredSwapchainImageCount = 3;

Rhi_PresentMode DesiredPresentMode( const Vk_Renderer& aCore ) {
    return aCore.myVsync ? Rhi_PresentMode::Fifo : Rhi_PresentMode::Mailbox;
}

void SyncSwapchainMirrors( Vk_Renderer& aCore ) {
    Vk_SwapchainContext& ctx     = aCore.mySwapchainCtx;
    const Rhi_SwapChain& rhiSwap = ctx.myRhiSwapChain;
    ctx.mySwapChain              = RhiVkBridge::GetVkSwapchain( rhiSwap );
    ctx.mySwapChainImages        = RhiVkBridge::GetSwapchainImages( rhiSwap );
    ctx.mySwapChainImageViews    = RhiVkBridge::GetSwapchainImageViews( rhiSwap );
    ctx.mySwapChainImageFormat   = RhiVkBridge::GetSwapchainVkFormat( rhiSwap );
    ctx.mySwapChainExtent        = RhiVkBridge::GetSwapchainVkExtent( rhiSwap );
}

void DestroyExtentAttachments( Vk_Renderer& aCore, bool aIncludeRenderPass ) {
    auto&        deletors = aCore.mySwapchainCtx.mySwapChainDeletionQueue.myDeletors;
    const size_t keep     = aIncludeRenderPass ? 0u : 1u;  // index 0 is the render pass deletor.
    while ( deletors.size() > keep ) {
        auto fn = std::move( deletors.back() );
        deletors.pop_back();
        fn();
    }
}

Vk_FrameResult ClassifySwapStatus( Rhi_SwapChainStatus aStatus, const char* aOperation ) {
    if ( aStatus == Rhi_SwapChainStatus::Ok ) {
        return Vk_FrameResult::Ok;
    }
    if ( aStatus == Rhi_SwapChainStatus::DeviceLost ) {
        UtilLogger::Error( "VK", std::string( aOperation ) + " returned DeviceLost." );
        return Vk_FrameResult::RequestShutdown;
    }
    UtilLogger::Error( "VK", std::string( aOperation ) + " failed (status=" + std::to_string( static_cast< int >( aStatus ) ) + ")." );
    return Vk_FrameResult::SkipFrame;
}

}  // namespace

bool Vk_SwapchainHost::HandleSurfaceLost( Vk_Renderer& aCore ) {
    UtilLogger::Warn( "SWAPCHAIN", "Surface lost; recreating surface and swapchain." );
    ( void )aCore.myRhi.myDeviceCtx.myRhiDevice.WaitIdle();
    // Destroy swapchain bound to old surface before destroying the VkSurfaceKHR itself.
    aCore.mySwapchainCtx.myRhiSwapChain.SetNativeSurface( nullptr );
    aCore.RecreateSurface();
    aCore.mySwapchainCtx.myRhiSwapChain.SetNativeSurface( reinterpret_cast< void* >( aCore.myRhi.myDeviceCtx.mySurface ) );
    Recreate( aCore );
    return true;
}

void Vk_SwapchainHost::Init( Vk_Renderer& aCore ) {
    UtilLogger::Info( "SWAPCHAIN", "Vk_SwapchainHost::Init." );
    CreateSwapChain( aCore );
    CreateRenderPass( aCore );
    CreateColorResources( aCore );
    CreateDepthResources( aCore );
    CreateFrameBuffers( aCore );
}

void Vk_SwapchainHost::RecreateWsiOnly( Vk_Renderer& aCore ) {
    UtilLogger::Debug( "SWAPCHAIN", "rebuild layer=wsi" );
    aCore.myPlatformCtx.myImGuiLayer.DestroySwapchainResources();

    CreateSwapChain( aCore );

    const uint32_t imageCount    = static_cast< uint32_t >( aCore.mySwapchainCtx.mySwapChainImageViews.size() );
    const uint32_t minImageCount = std::max( 2u, imageCount );
    aCore.myPlatformCtx.myImGuiLayer.CreateSwapchainResources( aCore.mySwapchainCtx.mySwapChainImageFormat, aCore.mySwapchainCtx.mySwapChainExtent,
                                                               aCore.mySwapchainCtx.mySwapChainImageViews, imageCount, minImageCount );
}

void Vk_SwapchainHost::RebuildExtentDependentResources( Vk_Renderer& aCore, bool aIncludeRenderPass ) {
    UtilLogger::Debug( "SWAPCHAIN", "rebuild layer=extent renderPass=" + std::string( aIncludeRenderPass ? "yes" : "reuse" ) );
    DestroyExtentAttachments( aCore, aIncludeRenderPass );

    if ( aIncludeRenderPass ) {
        CreateRenderPass( aCore );
    }
    CreateColorResources( aCore );
    CreateDepthResources( aCore );
    CreateFrameBuffers( aCore );
    // Cluster lists before GBuffer/Deferred so Deferred Set0 binds live ClusterLists SSBOs.
    Vk_ClusterBuildPass::RecreateForExtent( aCore );
    Vk_GBufferPass::RecreateForExtent( aCore );
}

void Vk_SwapchainHost::RebuildScenePipelinesIfNeeded( Vk_Renderer& aCore ) {
    if ( !aCore.HasLoadedScene() ) {
        return;
    }
    UtilLogger::Debug( "SWAPCHAIN", "rebuild layer=pipeline" );
    Vk_GfxPipelineCache::DestroyScenePipelines( aCore );
    Vk_GfxPipelineCache::InitScenePipelines( aCore );
    aCore.RefreshMaterialPipelinesAfterSwapchainRecreate();
}

void Vk_SwapchainHost::Recreate( Vk_Renderer& aCore ) {
    UtilLogger::Info( "SWAPCHAIN", "Recreating swapchain." );
    int width = 0, height = 0;
    glfwGetFramebufferSize( aCore.myPlatformCtx.myWindow, &width, &height );
    while ( width == 0 || height == 0 ) {
        glfwGetFramebufferSize( aCore.myPlatformCtx.myWindow, &width, &height );
        glfwWaitEvents();
    }

    const VkExtent2D previousExtent           = aCore.mySwapchainCtx.mySwapChainExtent;
    const VkFormat   previousFormat           = aCore.mySwapchainCtx.mySwapChainImageFormat;
    aCore.mySwapchainCtx.myFramebufferResized = false;

    // Wait on graphics timeline plus device idle for WSI presentation ownership handoff.
    aCore.WaitForSubmittedGpuWork();
    ( void )aCore.myRhi.myDeviceCtx.myRhiDevice.WaitIdle();

    RecreateWsiOnly( aCore );

    const bool extentChanged = aCore.mySwapchainCtx.mySwapChainExtent.width != previousExtent.width || aCore.mySwapchainCtx.mySwapChainExtent.height != previousExtent.height;
    const bool includeRenderPass = aCore.mySwapchainCtx.mySwapChainImageFormat != previousFormat;

    RebuildExtentDependentResources( aCore, includeRenderPass );

    if ( extentChanged || includeRenderPass ) {
        RebuildScenePipelinesIfNeeded( aCore );
        if ( Vk_GBufferPass::IsActive( aCore ) ) {
            Vk_GBufferPass::RecreatePipelines( aCore );
        }
        Vk_Temporal::NotifyResize( aCore );
    }
    UtilLogger::Info( "SWAPCHAIN", "Swapchain recreation completed." );
}

Vk_FrameResult Vk_SwapchainHost::AcquireNextImage( Vk_Renderer& aCore, uint32_t& anOutImageIndex ) {
    const uint32_t             frameSlot = aCore.myFrameCtx.myCurrentFrame;
    Rhi_SwapChainAcquireResult acq       = aCore.mySwapchainCtx.myRhiSwapChain.AcquireNextImage( frameSlot );
    if ( acq.myStatus == Rhi_SwapChainStatus::SurfaceLost ) {
        HandleSurfaceLost( aCore );
        return Vk_FrameResult::SkipFrame;
    }
    if ( acq.myStatus == Rhi_SwapChainStatus::OutOfDate ) {
        UtilLogger::Warn( "SWAPCHAIN", "Acquire outdated; recreating and retrying." );
        Recreate( aCore );
        acq = aCore.mySwapchainCtx.myRhiSwapChain.AcquireNextImage( frameSlot );
        if ( acq.myStatus == Rhi_SwapChainStatus::SurfaceLost ) {
            HandleSurfaceLost( aCore );
            return Vk_FrameResult::SkipFrame;
        }
    }
    if ( acq.myStatus == Rhi_SwapChainStatus::Suboptimal ) {
        // Image is acquired and acquire semaphore is signaled: render & present this frame, recreate after Present.
        aCore.mySwapchainCtx.myFramebufferResized = true;
        anOutImageIndex                           = acq.myImageIndex;
        return Vk_FrameResult::Ok;
    }
    if ( acq.myStatus != Rhi_SwapChainStatus::Ok ) {
        return acq.myStatus == Rhi_SwapChainStatus::OutOfDate ? Vk_FrameResult::SkipFrame : ClassifySwapStatus( acq.myStatus, "Rhi_SwapChain::AcquireNextImage" );
    }

    anOutImageIndex = acq.myImageIndex;
    return Vk_FrameResult::Ok;
}

Vk_FrameResult Vk_SwapchainHost::SubmitAndPresent( Vk_Renderer& aCore, Vk_FrameData& aFrameData, uint32_t anImageIndex, float* aOutPresentWaitMs ) {
    if ( aOutPresentWaitMs != nullptr ) {
        *aOutPresentWaitMs = 0.0f;
    }

    Vk_DeviceContext&      deviceCtx   = aCore.myRhi.myDeviceCtx;
    Vk_SubmissionTimeline& timeline    = deviceCtx.mySubmissionTimeline;
    const Rhi_SwapChain&   swapChain   = aCore.mySwapchainCtx.myRhiSwapChain;
    const uint32_t         frameSlot   = aCore.myFrameCtx.myCurrentFrame;
    const uint64_t         signalValue = timeline.AcquireSignalValue();

    Rhi_FenceSignal timelineSignal{ &timeline.Fence(), signalValue, Rhi_PipelineStage::AllCommands };

    void*           cmdBuf = reinterpret_cast< void* >( aFrameData.myCommandBuffer );
    Rhi_SubmitBatch batch{};
    batch.myNativeCommandBuffers        = &cmdBuf;
    batch.myCommandBufferCount          = 1;
    batch.myNativeWaitBinarySemaphore   = reinterpret_cast< void* >( RhiVkBridge::GetAcquireSemaphore( swapChain, frameSlot ) );
    batch.myNativeWaitBinaryStage       = Rhi_PipelineStage::ColorAttachment;
    batch.myNativeSignalBinarySemaphore = reinterpret_cast< void* >( RhiVkBridge::GetRenderFinishedSemaphore( swapChain, anImageIndex ) );
    batch.mySignals                     = &timelineSignal;
    batch.mySignalCount                 = 1;

    if ( !deviceCtx.myRhiDevice.GetQueue( Rhi_QueueType::Graphics ).Submit( batch ) ) {
        return Vk_FrameResult::RequestShutdown;
    }
    aFrameData.myGraphicsSubmitValue = signalValue;

    const Rhi_SwapChainStatus presentStatus = aCore.mySwapchainCtx.myRhiSwapChain.Present( anImageIndex, aOutPresentWaitMs );
    if ( presentStatus == Rhi_SwapChainStatus::SurfaceLost ) {
        HandleSurfaceLost( aCore );
        return Vk_FrameResult::SkipFrame;
    }
    if ( presentStatus == Rhi_SwapChainStatus::OutOfDate || presentStatus == Rhi_SwapChainStatus::Suboptimal || aCore.mySwapchainCtx.myFramebufferResized ) {
        aCore.mySwapchainCtx.myFramebufferResized = false;
        UtilLogger::Warn( "SWAPCHAIN", "Present reported outdated/suboptimal framebuffer; recreating swapchain." );
        Recreate( aCore );
        return Vk_FrameResult::SkipFrame;
    }
    return ClassifySwapStatus( presentStatus, "Rhi_SwapChain::Present" );
}

void Vk_SwapchainHost::CreateSwapChain( Vk_Renderer& aCore ) {
    int width = 0, height = 0;
    glfwGetFramebufferSize( aCore.myPlatformCtx.myWindow, &width, &height );

    const bool            allowCapture = !aCore.EngineConfig().GetCapturePath().empty();
    const Rhi_PresentMode presentMode  = DesiredPresentMode( aCore );
    Vk_SwapchainContext&  ctx          = aCore.mySwapchainCtx;

    if ( ctx.myRhiSwapChain.IsValid() ) {
        if ( !ctx.myRhiSwapChain.Resize( static_cast< uint32_t >( width ), static_cast< uint32_t >( height ), presentMode, allowCapture ) ) {
            throw std::runtime_error( "Vk_SwapchainHost: Rhi_SwapChain::Resize failed" );
        }
    }
    else {
        Rhi_SwapChainDesc desc{};
        desc.myNativeSurface       = reinterpret_cast< void* >( aCore.myRhi.myDeviceCtx.mySurface );
        desc.myWidth               = static_cast< uint32_t >( width );
        desc.myHeight              = static_cast< uint32_t >( height );
        desc.myPreferredImageCount = kPreferredSwapchainImageCount;
        desc.myMinImageCountFloor  = static_cast< uint32_t >( MAX_FRAMES_IN_FLIGHT );
        desc.myFramesInFlight      = static_cast< uint32_t >( MAX_FRAMES_IN_FLIGHT );
        desc.myPresentMode         = presentMode;
        desc.myAllowTransferSrc    = allowCapture;
        desc.myDebugName           = "Sirius.SwapChain";
        ctx.myRhiSwapChain         = aCore.myRhi.myDeviceCtx.myRhiDevice.CreateSwapChain( desc );
        if ( !ctx.myRhiSwapChain.IsValid() ) {
            throw std::runtime_error( "Vk_SwapchainHost: Rhi_Device::CreateSwapChain failed" );
        }
    }

    SyncSwapchainMirrors( aCore );
    UtilLogger::Info( "SWAPCHAIN", "Swapchain ready: images=" + std::to_string( ctx.mySwapChainImages.size() ) + " extent=" + std::to_string( ctx.mySwapChainExtent.width )
                                       + "x" + std::to_string( ctx.mySwapChainExtent.height ) );
}

void Vk_SwapchainHost::CreateRenderPass( Vk_Renderer& aCore ) {
    UtilLogger::Info( "RENDERPASS", "Creating render pass." );

    VkAttachmentDescription depthAttachment{};
    depthAttachment.format         = aCore.Rhi().FindDepthFormat();
    depthAttachment.samples        = aCore.mySwapchainCtx.myMSAASamples;
    depthAttachment.loadOp         = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthAttachment.storeOp        = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthAttachment.stencilLoadOp  = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depthAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthAttachment.initialLayout  = VK_IMAGE_LAYOUT_UNDEFINED;
    depthAttachment.finalLayout    = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference depthAttachmentRef{ 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    VkAttachmentReference colorAttachmentRef{ 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkAttachmentReference colorAttachmentResolveRef{ 2, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint       = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount    = 1;
    subpass.pColorAttachments       = &colorAttachmentRef;
    subpass.pDepthStencilAttachment = &depthAttachmentRef;

    VkSubpassDependency dependency{};
    dependency.srcSubpass    = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass    = 0;
    dependency.srcStageMask  = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dependency.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dependency.dstStageMask  = dependency.srcStageMask;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    std::vector< VkAttachmentDescription > attachments;
    const bool                             useMsaaResolve = ( aCore.mySwapchainCtx.myMSAASamples != VK_SAMPLE_COUNT_1_BIT );

    VkAttachmentDescription colorAttachment{};
    colorAttachment.format         = aCore.mySwapchainCtx.mySwapChainImageFormat;
    colorAttachment.samples        = aCore.mySwapchainCtx.myMSAASamples;
    colorAttachment.loadOp         = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colorAttachment.storeOp        = VK_ATTACHMENT_STORE_OP_STORE;
    colorAttachment.stencilLoadOp  = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colorAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    colorAttachment.initialLayout  = VK_IMAGE_LAYOUT_UNDEFINED;
    colorAttachment.finalLayout    = useMsaaResolve ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

    attachments.push_back( colorAttachment );
    attachments.push_back( depthAttachment );

    if ( useMsaaResolve ) {
        VkAttachmentDescription resolveAttachment = colorAttachment;
        resolveAttachment.samples                 = VK_SAMPLE_COUNT_1_BIT;
        resolveAttachment.loadOp                  = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        resolveAttachment.finalLayout             = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        attachments.push_back( resolveAttachment );
        subpass.pResolveAttachments = &colorAttachmentResolveRef;
    }

    VkRenderPassCreateInfo renderPassInfo{};
    renderPassInfo.sType           = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    renderPassInfo.attachmentCount = static_cast< uint32_t >( attachments.size() );
    renderPassInfo.pAttachments    = attachments.data();
    renderPassInfo.subpassCount    = 1;
    renderPassInfo.pSubpasses      = &subpass;
    renderPassInfo.dependencyCount = 1;
    renderPassInfo.pDependencies   = &dependency;

    if ( vkCreateRenderPass( aCore.myRhi.myDeviceCtx.myDevice, &renderPassInfo, nullptr, &aCore.mySwapchainCtx.myRenderPass ) != VK_SUCCESS ) {
        throw std::runtime_error( "failed to create render pass!" );
    }

    const VkDevice     device = aCore.myRhi.myDeviceCtx.myDevice;
    const VkRenderPass render = aCore.mySwapchainCtx.myRenderPass;
    aCore.mySwapchainCtx.mySwapChainDeletionQueue.pushFunction( [ device, render ]() { vkDestroyRenderPass( device, render, nullptr ); } );
}

void Vk_SwapchainHost::CreateFrameBuffers( Vk_Renderer& aCore ) {
    const size_t imageCount     = aCore.mySwapchainCtx.mySwapChainImageViews.size();
    const bool   useMsaaResolve = ( aCore.mySwapchainCtx.myMSAASamples != VK_SAMPLE_COUNT_1_BIT );
    aCore.mySwapchainCtx.mySwapChainFrameBuffers.resize( imageCount );

    for ( size_t i = 0; i < imageCount; ++i ) {
        std::vector< VkImageView > attachments =
            useMsaaResolve ? std::vector< VkImageView >{ aCore.mySwapchainCtx.myColorTexture.ImageView(), aCore.mySwapchainCtx.myDepthTexture.ImageView(),
                                                         aCore.mySwapchainCtx.mySwapChainImageViews[ i ] }
                           : std::vector< VkImageView >{ aCore.mySwapchainCtx.mySwapChainImageViews[ i ], aCore.mySwapchainCtx.myDepthTexture.ImageView() };

        VkFramebufferCreateInfo fbInfo{};
        fbInfo.sType           = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fbInfo.renderPass      = aCore.mySwapchainCtx.myRenderPass;
        fbInfo.attachmentCount = static_cast< uint32_t >( attachments.size() );
        fbInfo.pAttachments    = attachments.data();
        fbInfo.width           = aCore.mySwapchainCtx.mySwapChainExtent.width;
        fbInfo.height          = aCore.mySwapchainCtx.mySwapChainExtent.height;
        fbInfo.layers          = 1;

        if ( vkCreateFramebuffer( aCore.myRhi.myDeviceCtx.myDevice, &fbInfo, nullptr, &aCore.mySwapchainCtx.mySwapChainFrameBuffers[ i ] ) != VK_SUCCESS ) {
            throw std::runtime_error( "failed to create framebuffer!" );
        }
    }

    const VkDevice device       = aCore.myRhi.myDeviceCtx.myDevice;
    const auto     frameBuffers = aCore.mySwapchainCtx.mySwapChainFrameBuffers;
    aCore.mySwapchainCtx.mySwapChainDeletionQueue.pushFunction( [ device, frameBuffers ]() {
        for ( VkFramebuffer fb : frameBuffers ) {
            vkDestroyFramebuffer( device, fb, nullptr );
        }
    } );
}

void Vk_SwapchainHost::CreateDepthResources( Vk_Renderer& aCore ) {
    const VkFormat depthFormat = aCore.Rhi().FindDepthFormat();
    aCore.Resources().CreateImage( aCore.mySwapchainCtx.mySwapChainExtent, depthFormat, VK_IMAGE_TILING_OPTIMAL,
                                   VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VMA_MEMORY_USAGE_GPU_ONLY, 1,
                                   aCore.mySwapchainCtx.myMSAASamples, aCore.mySwapchainCtx.myDepthTexture.AllocImage() );
    aCore.mySwapchainCtx.myDepthTexture.ImageView() = aCore.Resources().CreateImageView( aCore.mySwapchainCtx.myDepthTexture.Image(), depthFormat, VK_IMAGE_ASPECT_DEPTH_BIT );
    aCore.Resources().TransitionImageLayout( aCore.mySwapchainCtx.myDepthTexture.Image(), depthFormat, VK_IMAGE_LAYOUT_UNDEFINED,
                                             VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, 1 );

    const VkDevice      device     = aCore.myRhi.myDeviceCtx.myDevice;
    const VmaAllocator  allocator  = aCore.myRhi.myDeviceCtx.myAllocator;
    const VkImageView   depthView  = aCore.mySwapchainCtx.myDepthTexture.ImageView();
    const VkImage       depthImage = aCore.mySwapchainCtx.myDepthTexture.Image();
    const VmaAllocation depthAlloc = aCore.mySwapchainCtx.myDepthTexture.Allocation();
    aCore.mySwapchainCtx.mySwapChainDeletionQueue.pushFunction( [ device, allocator, depthView, depthImage, depthAlloc ]() {
        vkDestroyImageView( device, depthView, nullptr );
        vmaDestroyImage( allocator, depthImage, depthAlloc );
    } );
}

void Vk_SwapchainHost::CreateColorResources( Vk_Renderer& aCore ) {
    if ( aCore.mySwapchainCtx.myMSAASamples == VK_SAMPLE_COUNT_1_BIT ) {
        return;
    }

    const VkFormat colorFormat = aCore.mySwapchainCtx.mySwapChainImageFormat;
    aCore.Resources().CreateImage( aCore.mySwapchainCtx.mySwapChainExtent, colorFormat, VK_IMAGE_TILING_OPTIMAL,
                                   VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VMA_MEMORY_USAGE_GPU_ONLY, 1,
                                   aCore.mySwapchainCtx.myMSAASamples, aCore.mySwapchainCtx.myColorTexture.AllocImage() );
    aCore.mySwapchainCtx.myColorTexture.ImageView() = aCore.Resources().CreateImageView( aCore.mySwapchainCtx.myColorTexture.Image(), colorFormat, VK_IMAGE_ASPECT_COLOR_BIT );

    const VkDevice      device     = aCore.myRhi.myDeviceCtx.myDevice;
    const VmaAllocator  allocator  = aCore.myRhi.myDeviceCtx.myAllocator;
    const VkImageView   colorView  = aCore.mySwapchainCtx.myColorTexture.ImageView();
    const VkImage       colorImage = aCore.mySwapchainCtx.myColorTexture.Image();
    const VmaAllocation colorAlloc = aCore.mySwapchainCtx.myColorTexture.Allocation();
    aCore.mySwapchainCtx.mySwapChainDeletionQueue.pushFunction( [ device, allocator, colorView, colorImage, colorAlloc ]() {
        vkDestroyImageView( device, colorView, nullptr );
        vmaDestroyImage( allocator, colorImage, colorAlloc );
    } );
}
