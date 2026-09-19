#pragma once

#include "Vk_DataStruct.h"
#include "Vk_DeviceContext.h"
#include "Vk_ResourceContext.h"

#include <string>
#include <vector>

#include <vk_mem_alloc.h>
#include <vulkan/vulkan.h>

// Owns Vulkan instance/device state. Resource allocation and upload live in
// Vk_ResourceContext; keeping that work in one place avoids chains of forwarding
// helpers that hide the real owner from callers.
class Vk_RhiDevice {
public:
    Vk_DeviceContext   myDeviceCtx;
    Vk_ResourceContext myResourceContext;

    void SetEnableValidationLayers( bool aEnableValidationLayers, std::vector< const char* > someValidationLayers );
    void SetRequiredExtension( std::vector< const char* > someDeviceExtensions );

    // Instance without GLFW (GfxTests / headless probe).
    bool CreateInstanceHeadless();

    void SyncResourceContext();
    void InitAllocator();

    VkShaderModule CreateShaderModule( const std::vector< char >& someShaderCode ) const;

    VkFormat              FindDepthFormat() const;
    VkFormat              FindSupportedFormat( const std::vector< VkFormat >& someCandidates, VkImageTiling aTiling, VkFormatFeatureFlagBits someFeatures ) const;
    VkSampleCountFlagBits GetMaxUsableSampleCount() const;
    size_t                PadUniformBufferSize( size_t anOriginalSize ) const;

    bool IsInstanceCreated() const {
        return myDeviceCtx.myInstance != VK_NULL_HANDLE;
    }

private:
    uint32_t FindMemoryType( uint32_t aTypeFilter, VkMemoryPropertyFlags someProperties ) const;
};
