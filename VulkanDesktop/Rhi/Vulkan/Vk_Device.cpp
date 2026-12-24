#include "../Rhi_Device.h"

#include "../../Util/Util_Logger.h"
#include "Vk_FormatMap.h"
#include "Vk_NativeBridge.h"

#include <algorithm>
#include <cstring>
#include <set>
#include <string>
#include <vector>

namespace {

using RhiVkInternal::DeviceImpl;
using RhiVkInternal::QueueImpl;

static_assert( sizeof( DeviceImpl ) <= Rhi_Device::kStorageSize, "DeviceImpl exceeds Rhi_Device inline storage." );
static_assert( alignof( DeviceImpl ) <= Rhi_Device::kStorageAlign, "DeviceImpl exceeds Rhi_Device inline alignment." );

struct SelectedQueues {
    uint32_t myGraphicsFamily   = UINT32_MAX;
    uint32_t myComputeFamily    = UINT32_MAX;
    uint32_t myCopyFamily       = UINT32_MAX;
    uint32_t myPresentFamily    = UINT32_MAX;
    bool     myDedicatedCompute = false;
    bool     myDedicatedCopy    = false;
};

bool HasExtension( const std::vector< VkExtensionProperties >& someExts, const char* aName ) noexcept {
    return std::any_of( someExts.begin(), someExts.end(), [ aName ]( const VkExtensionProperties& e ) { return std::strcmp( e.extensionName, aName ) == 0; } );
}

void AppendUnique( std::vector< const char* >& someList, const char* aName ) {
    if ( aName == nullptr || aName[ 0 ] == '\0' ) {
        return;
    }
    if ( std::none_of( someList.begin(), someList.end(), [ aName ]( const char* s ) { return std::strcmp( s, aName ) == 0; } ) ) {
        someList.push_back( aName );
    }
}

bool SelectQueueFamilies( VkPhysicalDevice aPhysicalDevice, VkSurfaceKHR aSurface, SelectedQueues& aOut ) {
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties( aPhysicalDevice, &count, nullptr );
    if ( count == 0 ) {
        return false;
    }
    std::vector< VkQueueFamilyProperties > families( count );
    vkGetPhysicalDeviceQueueFamilyProperties( aPhysicalDevice, &count, families.data() );

    // Graphics (+ unified present when a WSI surface is bound).
    for ( uint32_t i = 0; i < count; ++i ) {
        if ( ( families[ i ].queueFlags & VK_QUEUE_GRAPHICS_BIT ) == 0 ) {
            continue;
        }
        if ( aOut.myGraphicsFamily == UINT32_MAX ) {
            aOut.myGraphicsFamily = i;
        }
        if ( aSurface != VK_NULL_HANDLE ) {
            VkBool32 present = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR( aPhysicalDevice, i, aSurface, &present );
            if ( present == VK_TRUE ) {
                aOut.myGraphicsFamily = i;
                aOut.myPresentFamily  = i;
                break;
            }
        }
    }
    if ( aOut.myGraphicsFamily == UINT32_MAX ) {
        return false;
    }

    if ( aSurface != VK_NULL_HANDLE && aOut.myPresentFamily == UINT32_MAX ) {
        for ( uint32_t i = 0; i < count; ++i ) {
            VkBool32 present = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR( aPhysicalDevice, i, aSurface, &present );
            if ( present == VK_TRUE ) {
                aOut.myPresentFamily = i;
                break;
            }
        }
        if ( aOut.myPresentFamily == UINT32_MAX ) {
            return false;
        }
    }
    else if ( aSurface == VK_NULL_HANDLE ) {
        aOut.myPresentFamily = aOut.myGraphicsFamily;
    }

    // Compute: prefer dedicated async compute (COMPUTE && !GRAPHICS), else fall back to graphics.
    aOut.myComputeFamily = aOut.myGraphicsFamily;
    for ( uint32_t i = 0; i < count; ++i ) {
        if ( ( families[ i ].queueFlags & ( VK_QUEUE_COMPUTE_BIT | VK_QUEUE_GRAPHICS_BIT ) ) == VK_QUEUE_COMPUTE_BIT ) {
            aOut.myComputeFamily    = i;
            aOut.myDedicatedCompute = true;
            break;
        }
    }

    // Copy: prefer dedicated DMA transfer (TRANSFER && !GRAPHICS && !COMPUTE), then TRANSFER && !GRAPHICS.
    aOut.myCopyFamily = aOut.myGraphicsFamily;
    for ( uint32_t i = 0; i < count; ++i ) {
        if ( ( families[ i ].queueFlags & ( VK_QUEUE_TRANSFER_BIT | VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT ) ) == VK_QUEUE_TRANSFER_BIT ) {
            aOut.myCopyFamily    = i;
            aOut.myDedicatedCopy = true;
            break;
        }
    }
    if ( !aOut.myDedicatedCopy ) {
        for ( uint32_t i = 0; i < count; ++i ) {
            if ( ( families[ i ].queueFlags & ( VK_QUEUE_TRANSFER_BIT | VK_QUEUE_GRAPHICS_BIT ) ) == VK_QUEUE_TRANSFER_BIT ) {
                aOut.myCopyFamily    = i;
                aOut.myDedicatedCopy = true;
                break;
            }
        }
    }
    return true;
}

bool IsDeviceSuitable( VkPhysicalDevice aPhysicalDevice, const Rhi_DeviceDesc& aDesc, SelectedQueues& aOutQueues ) {
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties( aPhysicalDevice, &props );
    if ( props.apiVersion < VK_API_VERSION_1_4 ) {
        return false;
    }

    VkPhysicalDeviceVulkan13Features avail13{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
    VkPhysicalDeviceVulkan12Features avail12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &avail13 };
    VkPhysicalDeviceFeatures2        avail2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &avail12 };
    vkGetPhysicalDeviceFeatures2( aPhysicalDevice, &avail2 );
    if ( avail12.timelineSemaphore != VK_TRUE || avail13.synchronization2 != VK_TRUE || avail13.dynamicRendering != VK_TRUE || avail2.features.samplerAnisotropy != VK_TRUE ) {
        return false;
    }

    const VkSurfaceKHR surface = reinterpret_cast< VkSurfaceKHR >( aDesc.myNativeSurface );
    if ( !SelectQueueFamilies( aPhysicalDevice, surface, aOutQueues ) ) {
        return false;
    }

    uint32_t extCount = 0;
    vkEnumerateDeviceExtensionProperties( aPhysicalDevice, nullptr, &extCount, nullptr );
    std::vector< VkExtensionProperties > availExts( extCount );
    vkEnumerateDeviceExtensionProperties( aPhysicalDevice, nullptr, &extCount, availExts.data() );

    if ( aDesc.myRequireSwapChain && !HasExtension( availExts, VK_KHR_SWAPCHAIN_EXTENSION_NAME ) ) {
        return false;
    }
    if ( aDesc.myExtraDeviceExtensions != nullptr ) {
        for ( uint32_t i = 0; i < aDesc.myExtraDeviceExtensionCount; ++i ) {
            if ( aDesc.myExtraDeviceExtensions[ i ] != nullptr && !HasExtension( availExts, aDesc.myExtraDeviceExtensions[ i ] ) ) {
                return false;
            }
        }
    }
    if ( aDesc.myRequireSwapChain && surface != VK_NULL_HANDLE ) {
        uint32_t fmtCount = 0, modeCount = 0;
        vkGetPhysicalDeviceSurfaceFormatsKHR( aPhysicalDevice, surface, &fmtCount, nullptr );
        vkGetPhysicalDeviceSurfacePresentModesKHR( aPhysicalDevice, surface, &modeCount, nullptr );
        return fmtCount > 0 && modeCount > 0;
    }
    return true;
}

const Rhi_DeviceCapabilities kEmptyCaps{};
Rhi_Queue                    kInvalidQueue{};

}  // namespace

Rhi_Device::~Rhi_Device() {
    Shutdown();
}

Rhi_Device::Rhi_Device( Rhi_Device&& aOther ) noexcept : myImpl( aOther.myImpl ) {
    aOther.myImpl = nullptr;
    myStorage.MoveFrom< DeviceImpl >( aOther.myStorage );
}

Rhi_Device& Rhi_Device::operator=( Rhi_Device&& aOther ) noexcept {
    if ( this != &aOther ) {
        Shutdown();
        myImpl        = aOther.myImpl;
        aOther.myImpl = nullptr;
        myStorage.MoveFrom< DeviceImpl >( aOther.myStorage );
    }
    return *this;
}

bool Rhi_Device::Init( const Rhi_Instance& aInstance, const Rhi_DeviceDesc& aDesc ) {
    Shutdown();

    if ( aDesc.myExtraDeviceExtensionCount > 0 && aDesc.myExtraDeviceExtensions == nullptr ) {
        return false;
    }
    const VkInstance vkInstance = RhiVkBridge::GetVkInstance( aInstance );
    if ( vkInstance == VK_NULL_HANDLE ) {
        return false;
    }

    uint32_t deviceCount = 0;
    if ( vkEnumeratePhysicalDevices( vkInstance, &deviceCount, nullptr ) != VK_SUCCESS || deviceCount == 0 ) {
        return false;
    }
    std::vector< VkPhysicalDevice > devices( deviceCount );
    vkEnumeratePhysicalDevices( vkInstance, &deviceCount, devices.data() );

    VkPhysicalDevice chosenPhysical = VK_NULL_HANDLE;
    SelectedQueues   queues{};
    if ( aDesc.myAdapterIndex < deviceCount ) {
        if ( IsDeviceSuitable( devices[ aDesc.myAdapterIndex ], aDesc, queues ) ) {
            chosenPhysical = devices[ aDesc.myAdapterIndex ];
        }
    }
    else {
        uint64_t bestScore = 0;
        for ( VkPhysicalDevice candidate : devices ) {
            SelectedQueues candidateQueues{};
            if ( !IsDeviceSuitable( candidate, aDesc, candidateQueues ) ) {
                continue;
            }
            const uint64_t score = RhiVkInternal::ScorePhysicalDevice( candidate );
            if ( score > bestScore ) {
                bestScore      = score;
                chosenPhysical = candidate;
                queues         = candidateQueues;
            }
        }
    }

    if ( chosenPhysical == VK_NULL_HANDLE ) {
        UtilLogger::Error( "RHI", "No suitable Vulkan 1.4 physical device found." );
        return false;
    }

    // Query Vulkan 1.4 core feature & property chains.
    VkPhysicalDeviceVulkan14Features avail14{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES };
    VkPhysicalDeviceVulkan13Features avail13{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, &avail14 };
    VkPhysicalDeviceVulkan12Features avail12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &avail13 };
    VkPhysicalDeviceFeatures2        avail2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &avail12 };
    vkGetPhysicalDeviceFeatures2( chosenPhysical, &avail2 );

    VkPhysicalDeviceVulkan12Properties props12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES };
    VkPhysicalDeviceProperties2        props2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &props12 };
    vkGetPhysicalDeviceProperties2( chosenPhysical, &props2 );
    const VkPhysicalDeviceProperties& props = props2.properties;

    // Enable Vulkan 1.4 core features directly (no 1.2/1.3 KHR extension fallbacks).
    VkPhysicalDeviceVulkan14Features feat14{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES };
    feat14.pushDescriptor = avail14.pushDescriptor;

    VkPhysicalDeviceVulkan13Features feat13{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, &feat14 };
    feat13.synchronization2 = VK_TRUE;
    feat13.dynamicRendering = VK_TRUE;

    const bool enableBindless = aDesc.myEnableBindless && avail12.runtimeDescriptorArray == VK_TRUE && avail12.shaderSampledImageArrayNonUniformIndexing == VK_TRUE
                                && avail12.descriptorBindingPartiallyBound == VK_TRUE;

    VkPhysicalDeviceVulkan12Features feat12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &feat13 };
    feat12.timelineSemaphore                            = VK_TRUE;
    feat12.drawIndirectCount                            = avail12.drawIndirectCount;
    feat12.bufferDeviceAddress                          = avail12.bufferDeviceAddress;
    feat12.runtimeDescriptorArray                       = enableBindless ? VK_TRUE : VK_FALSE;
    feat12.shaderSampledImageArrayNonUniformIndexing    = enableBindless ? VK_TRUE : VK_FALSE;
    feat12.descriptorBindingPartiallyBound              = enableBindless ? VK_TRUE : VK_FALSE;
    feat12.descriptorBindingSampledImageUpdateAfterBind = enableBindless ? avail12.descriptorBindingSampledImageUpdateAfterBind : VK_FALSE;

    VkPhysicalDeviceFeatures2 feat2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &feat12 };
    feat2.features.drawIndirectFirstInstance = avail2.features.drawIndirectFirstInstance;
    feat2.features.multiDrawIndirect         = avail2.features.multiDrawIndirect;
    feat2.features.samplerAnisotropy         = avail2.features.samplerAnisotropy;
    feat2.features.sampleRateShading         = avail2.features.sampleRateShading;
    feat2.features.fillModeNonSolid          = avail2.features.fillModeNonSolid;
    feat2.features.textureCompressionBC      = avail2.features.textureCompressionBC;
    feat2.features.pipelineStatisticsQuery   = avail2.features.pipelineStatisticsQuery;

    const std::set< uint32_t >             uniqueFamilies = { queues.myGraphicsFamily, queues.myComputeFamily, queues.myCopyFamily, queues.myPresentFamily };
    const float                            priority       = 1.0f;
    std::vector< VkDeviceQueueCreateInfo > queueInfos;
    queueInfos.reserve( uniqueFamilies.size() );
    for ( uint32_t family : uniqueFamilies ) {
        VkDeviceQueueCreateInfo qInfo{ VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
        qInfo.queueFamilyIndex = family;
        qInfo.queueCount       = 1;
        qInfo.pQueuePriorities = &priority;
        queueInfos.push_back( qInfo );
    }

    std::vector< const char* > enabledExtensions;
    if ( aDesc.myRequireSwapChain ) {
        AppendUnique( enabledExtensions, VK_KHR_SWAPCHAIN_EXTENSION_NAME );
    }
    for ( uint32_t i = 0; i < aDesc.myExtraDeviceExtensionCount; ++i ) {
        AppendUnique( enabledExtensions, aDesc.myExtraDeviceExtensions[ i ] );
    }

    VkDeviceCreateInfo createInfo{ VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &feat2 };
    createInfo.queueCreateInfoCount    = static_cast< uint32_t >( queueInfos.size() );
    createInfo.pQueueCreateInfos       = queueInfos.data();
    createInfo.enabledExtensionCount   = static_cast< uint32_t >( enabledExtensions.size() );
    createInfo.ppEnabledExtensionNames = enabledExtensions.data();

    VkDevice vkDevice = VK_NULL_HANDLE;
    if ( vkCreateDevice( chosenPhysical, &createInfo, nullptr, &vkDevice ) != VK_SUCCESS ) {
        UtilLogger::Error( "RHI", "vkCreateDevice failed." );
        return false;
    }

    VmaAllocatorCreateInfo vmaInfo{};
    vmaInfo.physicalDevice   = chosenPhysical;
    vmaInfo.device           = vkDevice;
    vmaInfo.instance         = vkInstance;
    vmaInfo.vulkanApiVersion = VK_API_VERSION_1_3;  // VMA 3.0 asserts minor <= 3; logical device runs Vulkan 1.4.
    if ( feat12.bufferDeviceAddress == VK_TRUE ) {
        vmaInfo.flags |= VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT;
    }

    VmaAllocator vmaAllocator = VK_NULL_HANDLE;
    if ( vmaCreateAllocator( &vmaInfo, &vmaAllocator ) != VK_SUCCESS ) {
        vkDestroyDevice( vkDevice, nullptr );
        UtilLogger::Error( "RHI", "vmaCreateAllocator failed." );
        return false;
    }

    DeviceImpl& impl          = myStorage.Emplace< DeviceImpl >();
    impl.myInstance           = vkInstance;
    impl.myPhysicalDevice     = chosenPhysical;
    impl.myDevice             = vkDevice;
    impl.myAllocator          = vmaAllocator;
    impl.myPresentFamily      = queues.myPresentFamily;
    impl.mySetDebugName       = reinterpret_cast< PFN_vkSetDebugUtilsObjectNameEXT >( vkGetDeviceProcAddr( vkDevice, "vkSetDebugUtilsObjectNameEXT" ) );
    impl.myCmdBeginDebugLabel = reinterpret_cast< PFN_vkCmdBeginDebugUtilsLabelEXT >( vkGetDeviceProcAddr( vkDevice, "vkCmdBeginDebugUtilsLabelEXT" ) );
    impl.myCmdEndDebugLabel   = reinterpret_cast< PFN_vkCmdEndDebugUtilsLabelEXT >( vkGetDeviceProcAddr( vkDevice, "vkCmdEndDebugUtilsLabelEXT" ) );

    VkQueue gfxQueue = VK_NULL_HANDLE, computeQueue = VK_NULL_HANDLE, copyQueue = VK_NULL_HANDLE;
    vkGetDeviceQueue( vkDevice, queues.myGraphicsFamily, 0, &gfxQueue );
    vkGetDeviceQueue( vkDevice, queues.myComputeFamily, 0, &computeQueue );
    vkGetDeviceQueue( vkDevice, queues.myCopyFamily, 0, &copyQueue );
    vkGetDeviceQueue( vkDevice, queues.myPresentFamily, 0, &impl.myPresentQueue );

    const auto initQueue = [ & ]( Rhi_QueueType aType, VkQueue aQueue, uint32_t aFamily, bool aDedicated, const char* aLabel ) {
        Rhi_Queue& slot = impl.myQueues[ static_cast< size_t >( aType ) ];
        RhiVkInternal::InitQueueImpl( slot, QueueImpl{ vkDevice, aQueue, impl.mySetDebugName, aFamily, aType, aDedicated } );
        slot.SetDebugName( aLabel );
    };
    initQueue( Rhi_QueueType::Graphics, gfxQueue, queues.myGraphicsFamily, true, "RhiQueue.Graphics" );
    initQueue( Rhi_QueueType::Compute, computeQueue, queues.myComputeFamily, queues.myDedicatedCompute, "RhiQueue.Compute" );
    initQueue( Rhi_QueueType::Copy, copyQueue, queues.myCopyFamily, queues.myDedicatedCopy, "RhiQueue.Copy" );

    uint32_t qfCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties( chosenPhysical, &qfCount, nullptr );
    std::vector< VkQueueFamilyProperties > qfProps( qfCount );
    vkGetPhysicalDeviceQueueFamilyProperties( chosenPhysical, &qfCount, qfProps.data() );

    Rhi_DeviceCapabilities& caps           = impl.myCapabilities;
    caps.myLoaderApiVersion                = aInstance.GetLoaderApiVersion();
    caps.myRequestedInstanceApiVersion     = aInstance.GetRequestedApiVersion();
    caps.myDeviceApiVersion                = props.apiVersion;
    caps.myDriverVersion                   = props.driverVersion;
    caps.myVendorId                        = props.vendorID;
    caps.myDeviceId                        = props.deviceID;
    caps.myTimestampPeriodNanoseconds      = props.limits.timestampPeriod;
    caps.myGraphicsTimestampValidBits      = qfProps[ queues.myGraphicsFamily ].timestampValidBits;
    caps.myMaxPushConstantsSize            = props.limits.maxPushConstantsSize;
    caps.myMinUniformBufferOffsetAlignment = props.limits.minUniformBufferOffsetAlignment;
    caps.myMaxSamplerAnisotropy            = props.limits.maxSamplerAnisotropy;
    caps.myMaxBindlessSampledImages        = props12.maxDescriptorSetUpdateAfterBindSampledImages;
    caps.myTimestampQueries                = caps.myGraphicsTimestampValidBits > 0 && caps.myTimestampPeriodNanoseconds > 0.0f;
    caps.myDescriptorIndexing              = enableBindless;
    caps.myBufferDeviceAddress             = feat12.bufferDeviceAddress == VK_TRUE;
    caps.myPushDescriptor                  = feat14.pushDescriptor == VK_TRUE;
    caps.myDrawIndirectCount               = feat12.drawIndirectCount == VK_TRUE;
    caps.myMultiDrawIndirect               = feat2.features.multiDrawIndirect == VK_TRUE;
    caps.myDrawIndirectFirstInstance       = feat2.features.drawIndirectFirstInstance == VK_TRUE;
    caps.myDedicatedComputeQueue           = queues.myDedicatedCompute;
    caps.myDedicatedCopyQueue              = queues.myDedicatedCopy;

    SetDebugName( aDesc.myDebugName );

    UtilLogger::Info( "RHI", std::string( "Rhi_Device (Vulkan 1.4) on '" ) + props.deviceName + "' api=" + RhiVkFormatMap::FormatApiVersion( props.apiVersion )
                                 + " queues(G=" + std::to_string( queues.myGraphicsFamily ) + ",C=" + std::to_string( queues.myComputeFamily )
                                 + ( queues.myDedicatedCompute ? "*" : "" ) + ",T=" + std::to_string( queues.myCopyFamily ) + ( queues.myDedicatedCopy ? "*" : "" )
                                 + ") bda=" + ( caps.myBufferDeviceAddress ? "yes" : "no" ) + " pushDesc=" + ( caps.myPushDescriptor ? "yes" : "no" ) );
    return true;
}

void Rhi_Device::Shutdown() {
    if ( !myStorage.IsValid() ) {
        return;
    }
    DeviceImpl& impl = myStorage.Get< DeviceImpl >();
    vkDeviceWaitIdle( impl.myDevice );
    for ( Rhi_Queue& q : impl.myQueues ) {
        q.Shutdown();
    }
    vmaDestroyAllocator( impl.myAllocator );
    vkDestroyDevice( impl.myDevice, nullptr );
    myStorage.Destroy< DeviceImpl >();
}

const Rhi_DeviceCapabilities& Rhi_Device::GetCapabilities() const {
    return myStorage.IsValid() ? myStorage.Get< DeviceImpl >().myCapabilities : kEmptyCaps;
}

Rhi_Queue& Rhi_Device::GetQueue( Rhi_QueueType aType ) {
    const size_t idx = static_cast< size_t >( aType );
    return ( myStorage.IsValid() && idx < static_cast< size_t >( Rhi_QueueType::Count ) ) ? myStorage.Get< DeviceImpl >().myQueues[ idx ] : kInvalidQueue;
}

const Rhi_Queue& Rhi_Device::GetQueue( Rhi_QueueType aType ) const {
    const size_t idx = static_cast< size_t >( aType );
    return ( myStorage.IsValid() && idx < static_cast< size_t >( Rhi_QueueType::Count ) ) ? myStorage.Get< DeviceImpl >().myQueues[ idx ] : kInvalidQueue;
}

bool Rhi_Device::HasDedicatedQueue( Rhi_QueueType aType ) const {
    if ( !myStorage.IsValid() ) {
        return false;
    }
    const Rhi_DeviceCapabilities& caps = myStorage.Get< DeviceImpl >().myCapabilities;
    if ( aType == Rhi_QueueType::Compute )
        return caps.myDedicatedComputeQueue;
    if ( aType == Rhi_QueueType::Copy )
        return caps.myDedicatedCopyQueue;
    return aType == Rhi_QueueType::Graphics;
}

Rhi_TimelineFence Rhi_Device::CreateTimelineFence( uint64_t aInitialValue, const char* aDebugName ) const {
    if ( !myStorage.IsValid() ) {
        return {};
    }
    const DeviceImpl& impl = myStorage.Get< DeviceImpl >();
    return RhiVkInternal::CreateTimelineFenceFromVk( impl.myDevice, aInitialValue, impl.mySetDebugName, aDebugName );
}

Rhi_QueryPool Rhi_Device::CreateQueryPool( const Rhi_QueryPoolDesc& aDesc ) const {
    if ( !myStorage.IsValid() ) {
        return {};
    }
    const DeviceImpl& impl = myStorage.Get< DeviceImpl >();
    return RhiVkInternal::CreateQueryPoolFromVk( impl.myDevice, aDesc, impl.mySetDebugName );
}

Rhi_SwapChain Rhi_Device::CreateSwapChain( const Rhi_SwapChainDesc& aDesc ) const {
    return myStorage.IsValid() ? RhiVkInternal::CreateSwapChainFromVk( myStorage.Get< DeviceImpl >(), aDesc ) : Rhi_SwapChain{};
}

bool Rhi_Device::WaitIdle() const {
    return myStorage.IsValid() && vkDeviceWaitIdle( myStorage.Get< DeviceImpl >().myDevice ) == VK_SUCCESS;
}

void Rhi_Device::SetDebugName( const char* aName ) {
    if ( !myStorage.IsValid() ) {
        return;
    }
    const DeviceImpl& impl = myStorage.Get< DeviceImpl >();
    RhiVkInternal::SetObjectDebugName( impl.myDevice, impl.mySetDebugName, VK_OBJECT_TYPE_DEVICE, reinterpret_cast< uint64_t >( impl.myDevice ), aName );
}

namespace RhiVkBridge {

VkPhysicalDevice GetVkPhysicalDevice( const Rhi_Device& aDevice ) noexcept {
    return aDevice.IsV2Valid() ? aDevice.Storage().Get< DeviceImpl >().myPhysicalDevice : VK_NULL_HANDLE;
}

VkDevice GetVkDevice( const Rhi_Device& aDevice ) noexcept {
    return aDevice.IsV2Valid() ? aDevice.Storage().Get< DeviceImpl >().myDevice : VK_NULL_HANDLE;
}

VmaAllocator GetVmaAllocator( const Rhi_Device& aDevice ) noexcept {
    return aDevice.IsV2Valid() ? aDevice.Storage().Get< DeviceImpl >().myAllocator : VK_NULL_HANDLE;
}

PFN_vkCmdBeginDebugUtilsLabelEXT GetCmdBeginDebugLabel( const Rhi_Device& aDevice ) noexcept {
    return aDevice.IsV2Valid() ? aDevice.Storage().Get< DeviceImpl >().myCmdBeginDebugLabel : nullptr;
}

PFN_vkCmdEndDebugUtilsLabelEXT GetCmdEndDebugLabel( const Rhi_Device& aDevice ) noexcept {
    return aDevice.IsV2Valid() ? aDevice.Storage().Get< DeviceImpl >().myCmdEndDebugLabel : nullptr;
}

}  // namespace RhiVkBridge
