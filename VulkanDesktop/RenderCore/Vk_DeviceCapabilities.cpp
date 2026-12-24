#include "Vk_DeviceCapabilities.h"

#include "../Util/Util_Logger.h"

#include <algorithm>
#include <vector>

namespace VkDeviceCapabilities {

namespace {

    bool HasDeviceExtension( VkPhysicalDevice aPhysicalDevice, const char* anExtensionName ) {
        uint32_t count = 0;
        vkEnumerateDeviceExtensionProperties( aPhysicalDevice, nullptr, &count, nullptr );
        std::vector< VkExtensionProperties > extensions( count );
        vkEnumerateDeviceExtensionProperties( aPhysicalDevice, nullptr, &count, extensions.data() );
        return std::any_of( extensions.begin(), extensions.end(),
                            [ anExtensionName ]( const VkExtensionProperties& anExtension ) { return std::string( anExtension.extensionName ) == anExtensionName; } );
    }

}  // namespace

uint32_t QueryLoaderApiVersion() {
    const auto enumerateVersion = reinterpret_cast< PFN_vkEnumerateInstanceVersion >( vkGetInstanceProcAddr( VK_NULL_HANDLE, "vkEnumerateInstanceVersion" ) );
    if ( enumerateVersion == nullptr ) {
        return VK_API_VERSION_1_0;
    }

    uint32_t loaderVersion = VK_API_VERSION_1_0;
    if ( enumerateVersion( &loaderVersion ) != VK_SUCCESS ) {
        return VK_API_VERSION_1_0;
    }
    return loaderVersion;
}

uint32_t ChooseInstanceApiVersion( uint32_t aLoaderApiVersion ) {
    return std::min( aLoaderApiVersion, static_cast< uint32_t >( VK_API_VERSION_1_2 ) );
}

Vk_ApiTier ClassifyApiTier( uint32_t anApiVersion ) {
    if ( anApiVersion >= VK_API_VERSION_1_2 ) {
        return Vk_ApiTier::Vulkan12OrNewer;
    }
    if ( anApiVersion >= VK_API_VERSION_1_1 ) {
        return Vk_ApiTier::Vulkan11;
    }
    return Vk_ApiTier::Vulkan10;
}

const char* ApiTierName( Vk_ApiTier aTier ) {
    switch ( aTier ) {
    case Vk_ApiTier::Vulkan10:
        return "Vulkan 1.0 compatibility";
    case Vk_ApiTier::Vulkan11:
        return "Vulkan 1.1";
    case Vk_ApiTier::Vulkan12OrNewer:
        return "Vulkan 1.2+ modern baseline";
    }
    return "Unknown";
}

std::string FormatApiVersion( uint32_t anApiVersion ) {
    return std::to_string( VK_API_VERSION_MAJOR( anApiVersion ) ) + "." + std::to_string( VK_API_VERSION_MINOR( anApiVersion ) ) + "."
           + std::to_string( VK_API_VERSION_PATCH( anApiVersion ) );
}

void PopulatePhysicalDevice( VkPhysicalDevice aPhysicalDevice, uint32_t aGraphicsQueueFamily, bool aHasDedicatedTransferQueue, bool aHasDescriptorIndexing,
                             Vk_DeviceCapabilities& anOut ) {
    if ( aPhysicalDevice == VK_NULL_HANDLE ) {
        return;
    }

    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties( aPhysicalDevice, &properties );

    anOut.myDeviceApiVersion           = properties.apiVersion;
    anOut.myDriverVersion              = properties.driverVersion;
    anOut.myVendorId                   = properties.vendorID;
    anOut.myDeviceId                   = properties.deviceID;
    anOut.myTimestampPeriodNanoseconds = properties.limits.timestampPeriod;
    anOut.myApiTier                    = ClassifyApiTier( properties.apiVersion );
    anOut.myDescriptorIndexing         = aHasDescriptorIndexing;
    anOut.myDedicatedTransferQueue     = aHasDedicatedTransferQueue;

    uint32_t queueFamilyCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties( aPhysicalDevice, &queueFamilyCount, nullptr );
    std::vector< VkQueueFamilyProperties > queueFamilies( queueFamilyCount );
    vkGetPhysicalDeviceQueueFamilyProperties( aPhysicalDevice, &queueFamilyCount, queueFamilies.data() );
    if ( aGraphicsQueueFamily < queueFamilies.size() ) {
        anOut.myGraphicsTimestampValidBits = queueFamilies[ aGraphicsQueueFamily ].timestampValidBits;
    }
    anOut.myTimestampQueries = anOut.myGraphicsTimestampValidBits > 0 && anOut.myTimestampPeriodNanoseconds > 0.0f;

    // Timeline semaphores are core in Vulkan 1.2. Synchronization2 is queried
    // through its extension because this build intentionally requests Vulkan
    // 1.2 even when a newer driver is installed.
    if ( properties.apiVersion >= VK_API_VERSION_1_2 ) {
        VkPhysicalDeviceTimelineSemaphoreFeatures timeline{};
        timeline.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES;

        VkPhysicalDeviceSynchronization2FeaturesKHR synchronization2{};
        synchronization2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES_KHR;
        if ( HasDeviceExtension( aPhysicalDevice, VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME ) ) {
            timeline.pNext = &synchronization2;
        }

        VkPhysicalDeviceFeatures2 features{};
        features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        features.pNext = &timeline;
        vkGetPhysicalDeviceFeatures2( aPhysicalDevice, &features );
        anOut.myTimelineSemaphore = timeline.timelineSemaphore == VK_TRUE;
        anOut.mySynchronization2  = synchronization2.synchronization2 == VK_TRUE;
    }
}

void Log( const Vk_DeviceCapabilities& aCaps ) {
    UtilLogger::Info( "GPU-CAPS", "loader=" + FormatApiVersion( aCaps.myLoaderApiVersion ) + " instance=" + FormatApiVersion( aCaps.myRequestedInstanceApiVersion )
                                      + " device=" + FormatApiVersion( aCaps.myDeviceApiVersion ) + " tier='" + ApiTierName( aCaps.myApiTier )
                                      + "' header=" + FormatApiVersion( VK_HEADER_VERSION_COMPLETE ) );
    UtilLogger::Info( "GPU-CAPS", std::string( "timestampQueries=" ) + ( aCaps.myTimestampQueries ? "yes" : "no" ) + " periodNs="
                                      + std::to_string( aCaps.myTimestampPeriodNanoseconds ) + " timelineSemaphore=" + ( aCaps.myTimelineSemaphore ? "yes" : "no" )
                                      + " synchronization2=" + ( aCaps.mySynchronization2 ? "yes" : "no" ) + " descriptorIndexing="
                                      + ( aCaps.myDescriptorIndexing ? "yes" : "no" ) + " dedicatedTransferQueue=" + ( aCaps.myDedicatedTransferQueue ? "yes" : "no" ) );
}

}  // namespace VkDeviceCapabilities
