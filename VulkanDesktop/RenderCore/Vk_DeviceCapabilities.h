#pragma once

#include <cstdint>
#include <string>
#include <vulkan/vulkan.h>

struct Rhi_DeviceCapabilities;

// Capability level retained for transitional RenderCore diagnostics and GfxTests.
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
    bool myDedicatedComputeQueue  = false;
    bool myDedicatedTransferQueue = false;
};

namespace VkDeviceCapabilities {

uint32_t    QueryLoaderApiVersion();
uint32_t    ChooseInstanceApiVersion( uint32_t aLoaderApiVersion );
Vk_ApiTier  ClassifyApiTier( uint32_t anApiVersion );
const char* ApiTierName( Vk_ApiTier aTier );
std::string FormatApiVersion( uint32_t anApiVersion );

void FromRhiCapabilities( const Rhi_DeviceCapabilities& aSrc, Vk_DeviceCapabilities& anOut );
void Log( const Vk_DeviceCapabilities& aCaps );

}  // namespace VkDeviceCapabilities
