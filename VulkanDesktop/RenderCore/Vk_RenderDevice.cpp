#include "Vk_RenderDevice.h"

#include "../Platform/Pf_PlatformHost.h"
#include "../Util/Util_Logger.h"
#include "Vk_Bindless.h"
#include "Vk_DeviceCapabilities.h"
#include "Vk_DevicePipelineCache.h"
#include "Vk_Renderer.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace {

bool DeviceExtensionAvailable( VkPhysicalDevice aPhysicalDevice, const char* aName ) {
    uint32_t extensionCount = 0;
    vkEnumerateDeviceExtensionProperties( aPhysicalDevice, nullptr, &extensionCount, nullptr );
    std::vector< VkExtensionProperties > available( extensionCount );
    vkEnumerateDeviceExtensionProperties( aPhysicalDevice, nullptr, &extensionCount, available.data() );
    return std::any_of( available.begin(), available.end(), [ & ]( const VkExtensionProperties& aExt ) { return std::strcmp( aExt.extensionName, aName ) == 0; } );
}

void AppendDeviceExtensionIfMissing( std::vector< const char* >& aExtensions, const char* aName ) {
    const auto it = std::find_if( aExtensions.begin(), aExtensions.end(), [ & ]( const char* aExisting ) { return std::strcmp( aExisting, aName ) == 0; } );
    if ( it == aExtensions.end() ) {
        aExtensions.push_back( aName );
    }
}

void EnableOptionalDrawIndirectCountExtension( Vk_Renderer& aCore ) {
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties( aCore.myRhi.myDeviceCtx.myPhysicalDevice, &props );
    if ( props.apiVersion >= VK_API_VERSION_1_2 ) {
        return;
    }
    if ( DeviceExtensionAvailable( aCore.myRhi.myDeviceCtx.myPhysicalDevice, VK_KHR_DRAW_INDIRECT_COUNT_EXTENSION_NAME ) ) {
        AppendDeviceExtensionIfMissing( aCore.myRhi.myDeviceCtx.myDeviceExtensions, VK_KHR_DRAW_INDIRECT_COUNT_EXTENSION_NAME );
    }
}

}  // namespace

void Vk_RenderDevice::Init( Vk_Renderer& aCore, Pf_PlatformHost& aPlatformHost ) {
    UtilLogger::Info( "VULKAN", "Vk_RenderDevice::Init: instance/device/allocator." );

    aCore.CreateInstance();
    aPlatformHost.CreateSurface( aCore.myRhi );
    aCore.PickPhysicalDevice();
    aCore.myRhi.myDeviceCtx.myBindlessCaps = Vk_ProbeBindlessCapabilities( aCore.myRhi.myDeviceCtx.myPhysicalDevice, aCore.myRhi.myDeviceCtx.myDeviceExtensions );
    EnableOptionalDrawIndirectCountExtension( aCore );
    aCore.InitVk_QueueFamilyIndices();
    const bool dedicatedTransfer = aCore.myRhi.myDeviceCtx.myQueueFamilyIndices.myTransferFamily != aCore.myRhi.myDeviceCtx.myQueueFamilyIndices.myGraphicsFamily;
    VkDeviceCapabilities::PopulatePhysicalDevice( aCore.myRhi.myDeviceCtx.myPhysicalDevice, aCore.myRhi.myDeviceCtx.myQueueFamilyIndices.myGraphicsFamily.value(),
                                                  dedicatedTransfer, aCore.myRhi.myDeviceCtx.myBindlessCaps.myDescriptorIndexingExtension,
                                                  aCore.myRhi.myDeviceCtx.myCapabilities );
    VkDeviceCapabilities::Log( aCore.myRhi.myDeviceCtx.myCapabilities );
    if ( aCore.myRhi.myDeviceCtx.myCapabilities.mySynchronization2 ) {
        AppendDeviceExtensionIfMissing( aCore.myRhi.myDeviceCtx.myDeviceExtensions, VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME );
    }
    aCore.CreateLogicalDevice();
    aCore.myRhi.myDeviceCtx.mySubmissionTimeline.Init( aCore.myRhi.myDeviceCtx.myDevice, aCore.myRhi.myDeviceCtx.myCapabilities.myTimelineSemaphore );
    aCore.myRhi.myDeviceCtx.myMaterialPath = Vk_SelectRenderMaterialPath( aCore.myRhi.myDeviceCtx.myBindlessCaps );
    UtilLogger::Info( "BINDLESS", std::string( "materialPath=" ) + Vk_RenderMaterialPathName( aCore.myRhi.myDeviceCtx.myMaterialPath ) );
    // After material path is known (bindless frag included in shader fingerprint when applicable).
    Vk_DevicePipelineCache::Create( aCore );
    aCore.CreateCommandPool();
    aCore.InitAllocator();
}
