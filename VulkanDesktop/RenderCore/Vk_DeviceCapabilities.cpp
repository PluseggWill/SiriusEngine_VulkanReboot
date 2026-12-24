#include "Vk_DeviceCapabilities.h"

#include "../Rhi/Rhi_Device.h"
#include "../Util/Util_Logger.h"

#include <algorithm>

namespace VkDeviceCapabilities {

uint32_t QueryLoaderApiVersion() {
    uint32_t loaderVersion = VK_API_VERSION_1_0;
    return vkEnumerateInstanceVersion( &loaderVersion ) == VK_SUCCESS ? loaderVersion : VK_API_VERSION_1_0;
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
        return "Vulkan 1.4 modern baseline";
    }
    return "Unknown";
}

std::string FormatApiVersion( uint32_t anApiVersion ) {
    return std::to_string( VK_API_VERSION_MAJOR( anApiVersion ) ) + "." + std::to_string( VK_API_VERSION_MINOR( anApiVersion ) ) + "."
           + std::to_string( VK_API_VERSION_PATCH( anApiVersion ) );
}

void FromRhiCapabilities( const Rhi_DeviceCapabilities& aSrc, Vk_DeviceCapabilities& anOut ) {
    anOut.myLoaderApiVersion            = aSrc.myLoaderApiVersion;
    anOut.myRequestedInstanceApiVersion = aSrc.myRequestedInstanceApiVersion;
    anOut.myDeviceApiVersion            = aSrc.myDeviceApiVersion;
    anOut.myDriverVersion               = aSrc.myDriverVersion;
    anOut.myVendorId                    = aSrc.myVendorId;
    anOut.myDeviceId                    = aSrc.myDeviceId;
    anOut.myGraphicsTimestampValidBits  = aSrc.myGraphicsTimestampValidBits;
    anOut.myTimestampPeriodNanoseconds  = aSrc.myTimestampPeriodNanoseconds;
    anOut.myApiTier                     = ClassifyApiTier( aSrc.myDeviceApiVersion );
    anOut.myTimestampQueries            = aSrc.myTimestampQueries;
    anOut.myTimelineSemaphore           = true;
    anOut.mySynchronization2            = true;
    anOut.myDescriptorIndexing          = aSrc.myDescriptorIndexing;
    anOut.myDedicatedComputeQueue       = aSrc.myDedicatedComputeQueue;
    anOut.myDedicatedTransferQueue      = aSrc.myDedicatedCopyQueue;
}

void Log( const Vk_DeviceCapabilities& aCaps ) {
    UtilLogger::Info( "GPU-CAPS", "loader=" + FormatApiVersion( aCaps.myLoaderApiVersion ) + " instance=" + FormatApiVersion( aCaps.myRequestedInstanceApiVersion )
                                      + " device=" + FormatApiVersion( aCaps.myDeviceApiVersion ) + " tier='" + ApiTierName( aCaps.myApiTier )
                                      + "' header=" + FormatApiVersion( VK_HEADER_VERSION_COMPLETE ) );
    UtilLogger::Info( "GPU-CAPS", std::string( "timestampQueries=" ) + ( aCaps.myTimestampQueries ? "yes" : "no" )
                                      + " periodNs=" + std::to_string( aCaps.myTimestampPeriodNanoseconds ) + " timelineSemaphore=yes synchronization2=yes descriptorIndexing="
                                      + ( aCaps.myDescriptorIndexing ? "yes" : "no" ) + " dedicatedComputeQueue=" + ( aCaps.myDedicatedComputeQueue ? "yes" : "no" )
                                      + " dedicatedTransferQueue=" + ( aCaps.myDedicatedTransferQueue ? "yes" : "no" ) );
}

}  // namespace VkDeviceCapabilities
