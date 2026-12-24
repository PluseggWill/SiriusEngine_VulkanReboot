#include "Vk_RenderDevice.h"

#include "../Platform/Pf_PlatformHost.h"
#include "../Rhi/Vulkan/Vk_NativeBridge.h"
#include "../Util/Util_Logger.h"
#include "Vk_Bindless.h"
#include "Vk_DeviceCapabilities.h"
#include "Vk_DevicePipelineCache.h"
#include "Vk_Renderer.h"

#include <GLFW/glfw3.h>

#include <stdexcept>
#include <string>
#include <vector>

void Vk_RenderDevice::Init( Vk_Renderer& aCore, Pf_PlatformHost& aPlatformHost ) {
    UtilLogger::Info( "VULKAN", "Vk_RenderDevice::Init: bootstrapping via Rhi_Instance + Rhi_Device." );

    Vk_DeviceContext& ctx = aCore.myRhi.myDeviceCtx;

    // 1. Create Rhi_Instance (GLFW WSI extensions + optional validation/debug-utils).
    uint32_t                   glfwExtCount = 0;
    const char**               glfwExts     = glfwGetRequiredInstanceExtensions( &glfwExtCount );
    std::vector< const char* > extraInstanceExts( glfwExts, glfwExts + glfwExtCount );

    Rhi_InstanceDesc instanceDesc{};
    instanceDesc.myAppName              = "Sirius VulkanDesktop";
    instanceDesc.myEngineName           = "Sirius Engine";
    instanceDesc.myEnableValidation     = ctx.myEnableValidationLayers;
    instanceDesc.myEnableDebugUtils     = ctx.myEnableValidationLayers || aCore.myPlatformCtx.myRenderDoc.WantsDebugUtilsExtension();
    instanceDesc.myExtraExtensions      = extraInstanceExts.empty() ? nullptr : extraInstanceExts.data();
    instanceDesc.myExtraExtensionCount  = static_cast< uint32_t >( extraInstanceExts.size() );
    instanceDesc.myValidationLayers     = ctx.myValidationLayers.empty() ? nullptr : ctx.myValidationLayers.data();
    instanceDesc.myValidationLayerCount = static_cast< uint32_t >( ctx.myValidationLayers.size() );

    if ( !ctx.myRhiInstance.Init( instanceDesc ) ) {
        throw std::runtime_error( "Vk_RenderDevice::Init: Rhi_Instance::Init failed" );
    }
    ctx.myInstance               = RhiVkBridge::GetVkInstance( ctx.myRhiInstance );
    ctx.myEnableValidationLayers = ctx.myRhiInstance.IsValidationEnabled();

    // 2. Create WSI surface on the live VkInstance.
    aPlatformHost.CreateSurface( aCore.myRhi );

    // 3. Create Rhi_Device (Vulkan 1.4 adapter, Graphics/Compute/Copy/Present queues, VMA allocator).
    Rhi_DeviceDesc deviceDesc{};
    deviceDesc.myNativeSurface             = reinterpret_cast< void* >( ctx.mySurface );
    deviceDesc.myRequireSwapChain          = true;
    deviceDesc.myEnableBindless            = true;
    deviceDesc.myExtraDeviceExtensions     = ctx.myDeviceExtensions.empty() ? nullptr : ctx.myDeviceExtensions.data();
    deviceDesc.myExtraDeviceExtensionCount = static_cast< uint32_t >( ctx.myDeviceExtensions.size() );
    deviceDesc.myDebugName                 = "Sirius.RhiDevice";

    if ( !ctx.myRhiDevice.Init( ctx.myRhiInstance, deviceDesc ) ) {
        if ( ctx.mySurface != VK_NULL_HANDLE ) {
            vkDestroySurfaceKHR( ctx.myInstance, ctx.mySurface, nullptr );
            ctx.mySurface = VK_NULL_HANDLE;
        }
        throw std::runtime_error( "Vk_RenderDevice::Init: Rhi_Device::Init failed" );
    }

    // 4. Mirror native handles into Vk_DeviceContext for transitional RenderCore subsystems.
    const Rhi_DeviceCapabilities& rhiCaps = ctx.myRhiDevice.GetCapabilities();
    ctx.myPhysicalDevice                  = RhiVkBridge::GetVkPhysicalDevice( ctx.myRhiDevice );
    ctx.myDevice                          = RhiVkBridge::GetVkDevice( ctx.myRhiDevice );
    ctx.myAllocator                       = RhiVkBridge::GetVmaAllocator( ctx.myRhiDevice );
    ctx.myGraphicsQueue                   = RhiVkBridge::GetVkQueue( ctx.myRhiDevice.GetQueue( Rhi_QueueType::Graphics ) );
    ctx.myComputeQueue                    = RhiVkBridge::GetVkQueue( ctx.myRhiDevice.GetQueue( Rhi_QueueType::Compute ) );
    ctx.myTransferQueue                   = RhiVkBridge::GetVkQueue( ctx.myRhiDevice.GetQueue( Rhi_QueueType::Copy ) );

    ctx.myQueueFamilyIndices.myGraphicsFamily = ctx.myRhiDevice.GetQueue( Rhi_QueueType::Graphics ).GetFamilyIndex();
    ctx.myQueueFamilyIndices.myComputeFamily  = ctx.myRhiDevice.GetQueue( Rhi_QueueType::Compute ).GetFamilyIndex();
    ctx.myQueueFamilyIndices.myTransferFamily = ctx.myRhiDevice.GetQueue( Rhi_QueueType::Copy ).GetFamilyIndex();

    vkGetPhysicalDeviceProperties( ctx.myPhysicalDevice, &ctx.myPhysicalDeviceProperties );
    aCore.mySwapchainCtx.myMSAASamples = VK_SAMPLE_COUNT_1_BIT;

    // Vulkan 1.4 core symbols (wired into legacy fields until Phase C/E deletes them).
    ctx.myCmdPipelineBarrier2         = &vkCmdPipelineBarrier2;
    ctx.myCmdDrawIndexedIndirectCount = rhiCaps.myDrawIndirectCount ? &vkCmdDrawIndexedIndirectCount : nullptr;
    ctx.myDrawIndirectCountSupported  = rhiCaps.myDrawIndirectCount;
    ctx.myMultiDrawIndirect           = rhiCaps.myMultiDrawIndirect;
    ctx.myDrawIndirectFirstInstance   = rhiCaps.myDrawIndirectFirstInstance;

    ctx.myBindlessCaps.myDescriptorIndexingExtension = rhiCaps.myDescriptorIndexing;
    ctx.myBindlessCaps.myRuntimeDescriptorArray      = rhiCaps.myDescriptorIndexing;
    ctx.myBindlessCaps.myNonUniformIndexing          = rhiCaps.myDescriptorIndexing;

    VkDeviceCapabilities::FromRhiCapabilities( rhiCaps, ctx.myCapabilities );
    VkDeviceCapabilities::Log( ctx.myCapabilities );

    ctx.mySubmissionTimeline.Init( ctx.myRhiDevice, "Timeline.Graphics" );
    ctx.myMaterialPath = Vk_SelectRenderMaterialPath( ctx.myBindlessCaps );
    UtilLogger::Info( "BINDLESS", std::string( "materialPath=" ) + Vk_RenderMaterialPathName( ctx.myMaterialPath ) );

    // After material path is known (bindless frag included in shader fingerprint when applicable).
    Vk_DevicePipelineCache::Create( aCore );
    aCore.CreateCommandPool();
    aCore.InitAllocator();
}
