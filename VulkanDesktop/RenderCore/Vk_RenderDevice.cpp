#include "Vk_RenderDevice.h"

#include "../Platform/Pf_PlatformHost.h"
#include "../Util/Util_Logger.h"
#include "Vk_Bindless.h"
#include "Vk_DeviceCapabilities.h"
#include "Vk_DevicePipelineCache.h"
#include "Vk_Renderer.h"

#include <algorithm>
#include <string>

void Vk_RenderDevice::Init( Vk_Renderer& aCore, Pf_PlatformHost& aPlatformHost ) {
    UtilLogger::Info( "VULKAN", "Vk_RenderDevice::Init: instance/device/allocator." );

    aCore.CreateInstance();
    aPlatformHost.CreateSurface( aCore.myRhi );
    aCore.PickPhysicalDevice();
    aCore.myRhi.myDeviceCtx.myBindlessCaps = Vk_ProbeBindlessCapabilities( aCore.myRhi.myDeviceCtx.myPhysicalDevice, aCore.myRhi.myDeviceCtx.myDeviceExtensions );
    aCore.InitVk_QueueFamilyIndices();
    const bool dedicatedTransfer = aCore.myRhi.myDeviceCtx.myQueueFamilyIndices.myTransferFamily != aCore.myRhi.myDeviceCtx.myQueueFamilyIndices.myGraphicsFamily;
    VkDeviceCapabilities::PopulatePhysicalDevice( aCore.myRhi.myDeviceCtx.myPhysicalDevice, aCore.myRhi.myDeviceCtx.myQueueFamilyIndices.myGraphicsFamily.value(),
                                                  dedicatedTransfer, aCore.myRhi.myDeviceCtx.myBindlessCaps.myDescriptorIndexingExtension,
                                                  aCore.myRhi.myDeviceCtx.myCapabilities );
    VkDeviceCapabilities::Log( aCore.myRhi.myDeviceCtx.myCapabilities );
    if ( aCore.myRhi.myDeviceCtx.myCapabilities.mySynchronization2 ) {
        const auto& extensions       = aCore.myRhi.myDeviceCtx.myDeviceExtensions;
        const bool  alreadyRequested = std::any_of( extensions.begin(), extensions.end(),
                                                    []( const char* aName ) { return aName != nullptr && std::string( aName ) == VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME; } );
        if ( !alreadyRequested ) {
            aCore.myRhi.myDeviceCtx.myDeviceExtensions.push_back( VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME );
        }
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
