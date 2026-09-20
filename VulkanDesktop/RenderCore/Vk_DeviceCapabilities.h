#pragma once

#include <cstdint>
#include <string>
#include <vulkan/vulkan.h>

// Capability level understood by the current, vendored Vulkan 1.2 headers.
// The exact device API version is retained separately so newer drivers are
// reported truthfully even before the engine adopts newer headers.
enum class Vk_ApiTier : uint8_t { Vulkan10, Vulkan11, Vulkan12OrNewer };

struct Vk_DeviceCapabilities {
    uint32_t   myLoaderApiVersion            = VK_API_VERSION_1_0;
    uint32_t   myRequestedInstanceApiVersion = VK_API_VERSION_1_0;
    uint32_t   myDeviceApiVersion            = VK_API_VERSION_1_0;
    uint32_t   myDriverVersion               = 0;
    uint32_t   myVendorId                    = 0;
    uint32_t   myDeviceId                    = 0;
    uint32_t   myGraphicsTimestampValidBits  = 0;
    float      myTimestampPeriodNanoseconds  = 0.0f;
    Vk_ApiTier myApiTier                     = Vk_ApiTier::Vulkan10;

    bool myTimestampQueries       = false;
    bool myTimelineSemaphore      = false;
    bool mySynchronization2       = false;
    bool myDescriptorIndexing     = false;
    bool myDedicatedTransferQueue = false;
};

namespace VkDeviceCapabilities {

// vkEnumerateInstanceVersion is optional on a Vulkan 1.0 loader. Missing means 1.0.
uint32_t QueryLoaderApiVersion();

// The engine currently vendors 1.2 headers. Never advertise an API version
// newer than the commands and structures this build knows how to use.
uint32_t ChooseInstanceApiVersion( uint32_t aLoaderApiVersion );

Vk_ApiTier  ClassifyApiTier( uint32_t anApiVersion );
const char* ApiTierName( Vk_ApiTier aTier );
std::string FormatApiVersion( uint32_t anApiVersion );

void PopulatePhysicalDevice( VkPhysicalDevice aPhysicalDevice, uint32_t aGraphicsQueueFamily, bool aHasDedicatedTransferQueue, bool aHasDescriptorIndexing,
                             Vk_DeviceCapabilities& anOut );
void Log( const Vk_DeviceCapabilities& aCaps );

}  // namespace VkDeviceCapabilities
