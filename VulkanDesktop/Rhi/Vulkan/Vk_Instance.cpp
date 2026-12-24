#include "../Rhi_Instance.h"

#include "../../Util/Util_DebugMessenger.h"
#include "../../Util/Util_Logger.h"
#include "Vk_FormatMap.h"
#include "Vk_NativeBridge.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace {

using RhiVkInternal::InstanceImpl;

static_assert( sizeof( InstanceImpl ) <= Rhi_Instance::kStorageSize, "InstanceImpl exceeds Rhi_Instance inline storage." );
static_assert( alignof( InstanceImpl ) <= Rhi_Instance::kStorageAlign, "InstanceImpl exceeds Rhi_Instance inline alignment." );

bool HasName( const std::vector< VkExtensionProperties >& someExts, const char* aName ) noexcept {
    return std::any_of( someExts.begin(), someExts.end(), [ aName ]( const VkExtensionProperties& e ) { return std::strcmp( e.extensionName, aName ) == 0; } );
}

bool HasLayer( const std::vector< VkLayerProperties >& someLayers, const char* aName ) noexcept {
    return std::any_of( someLayers.begin(), someLayers.end(), [ aName ]( const VkLayerProperties& l ) { return std::strcmp( l.layerName, aName ) == 0; } );
}

void AppendUnique( std::vector< const char* >& someList, const char* aName ) {
    if ( aName == nullptr || aName[ 0 ] == '\0' ) {
        return;
    }
    if ( std::none_of( someList.begin(), someList.end(), [ aName ]( const char* s ) { return std::strcmp( s, aName ) == 0; } ) ) {
        someList.push_back( aName );
    }
}

Rhi_AdapterType MapAdapterType( VkPhysicalDeviceType aType ) noexcept {
    switch ( aType ) {
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
        return Rhi_AdapterType::IntegratedGpu;
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
        return Rhi_AdapterType::DiscreteGpu;
    case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
        return Rhi_AdapterType::VirtualGpu;
    case VK_PHYSICAL_DEVICE_TYPE_CPU:
        return Rhi_AdapterType::Cpu;
    default:
        return Rhi_AdapterType::Other;
    }
}

Rhi_AdapterInfo QueryAdapterInfo( VkPhysicalDevice aPhysicalDevice, uint32_t anAdapterIndex ) {
    Rhi_AdapterInfo info{};
    info.myAdapterIndex = anAdapterIndex;

    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties( aPhysicalDevice, &props );
    const size_t nameLen = std::min( std::strlen( props.deviceName ), sizeof( info.myName ) - 1 );
    std::memcpy( info.myName, props.deviceName, nameLen );
    info.myName[ nameLen ]                 = '\0';
    info.myVendorId                        = props.vendorID;
    info.myDeviceId                        = props.deviceID;
    info.myDriverVersion                   = props.driverVersion;
    info.myApiVersion                      = props.apiVersion;
    info.myType                            = MapAdapterType( props.deviceType );
    info.myTimestampPeriodNs               = props.limits.timestampPeriod;
    info.myMaxPushConstantsSize            = props.limits.maxPushConstantsSize;
    info.myMinUniformBufferOffsetAlignment = props.limits.minUniformBufferOffsetAlignment;

    VkPhysicalDeviceMemoryProperties memProps{};
    vkGetPhysicalDeviceMemoryProperties( aPhysicalDevice, &memProps );
    for ( uint32_t i = 0; i < memProps.memoryHeapCount; ++i ) {
        if ( ( memProps.memoryHeaps[ i ].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT ) != 0 ) {
            info.myDedicatedVideoMemoryBytes += memProps.memoryHeaps[ i ].size;
        }
    }

    uint32_t qfCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties( aPhysicalDevice, &qfCount, nullptr );
    std::vector< VkQueueFamilyProperties > families( qfCount );
    vkGetPhysicalDeviceQueueFamilyProperties( aPhysicalDevice, &qfCount, families.data() );

    uint32_t graphicsFamily = UINT32_MAX;
    for ( uint32_t i = 0; i < qfCount; ++i ) {
        const VkQueueFlags flags = families[ i ].queueFlags;
        if ( ( flags & VK_QUEUE_GRAPHICS_BIT ) != 0 ) {
            info.mySupportsGraphics = true;
            if ( graphicsFamily == UINT32_MAX ) {
                graphicsFamily                    = i;
                info.myGraphicsTimestampValidBits = families[ i ].timestampValidBits;
            }
        }
        if ( ( flags & VK_QUEUE_COMPUTE_BIT ) != 0 ) {
            info.mySupportsCompute          = true;
            info.myHasDedicatedComputeQueue = info.myHasDedicatedComputeQueue || ( flags & VK_QUEUE_GRAPHICS_BIT ) == 0;
        }
        if ( ( flags & VK_QUEUE_TRANSFER_BIT ) != 0 ) {
            info.mySupportsCopy          = true;
            info.myHasDedicatedCopyQueue = info.myHasDedicatedCopyQueue || ( flags & VK_QUEUE_GRAPHICS_BIT ) == 0;
        }
    }
    info.mySupportsTimestampQueries = info.myGraphicsTimestampValidBits > 0 && info.myTimestampPeriodNs > 0.0f;

    if ( props.apiVersion >= VK_API_VERSION_1_4 ) {
        VkPhysicalDeviceVulkan13Features f13{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
        VkPhysicalDeviceVulkan12Features f12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13 };
        VkPhysicalDeviceFeatures2        f2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f12 };
        vkGetPhysicalDeviceFeatures2( aPhysicalDevice, &f2 );

        info.mySupportsTimelineSemaphore = f12.timelineSemaphore == VK_TRUE;
        info.mySupportsSynchronization2  = f13.synchronization2 == VK_TRUE;
        info.mySupportsDynamicRendering  = f13.dynamicRendering == VK_TRUE;
        info.mySupportsDescriptorIndexing =
            f12.runtimeDescriptorArray == VK_TRUE && f12.shaderSampledImageArrayNonUniformIndexing == VK_TRUE && f12.descriptorBindingPartiallyBound == VK_TRUE;
    }

    return info;
}

}  // namespace

Rhi_Instance::~Rhi_Instance() {
    Shutdown();
}

Rhi_Instance::Rhi_Instance( Rhi_Instance&& aOther ) noexcept {
    myStorage.MoveFrom< InstanceImpl >( aOther.myStorage );
}

Rhi_Instance& Rhi_Instance::operator=( Rhi_Instance&& aOther ) noexcept {
    if ( this != &aOther ) {
        Shutdown();
        myStorage.MoveFrom< InstanceImpl >( aOther.myStorage );
    }
    return *this;
}

bool Rhi_Instance::Init( const Rhi_InstanceDesc& aDesc ) {
    Shutdown();
    if ( aDesc.myExtraExtensionCount > 0 && aDesc.myExtraExtensions == nullptr ) {
        return false;
    }

    uint32_t loaderVersion = 0;
    if ( vkEnumerateInstanceVersion( &loaderVersion ) != VK_SUCCESS || loaderVersion < VK_API_VERSION_1_4 ) {
        UtilLogger::Error( "RHI", "Vulkan 1.4 loader required (found " + RhiVkFormatMap::FormatApiVersion( loaderVersion ) + ")." );
        return false;
    }

    uint32_t availExtCount = 0;
    vkEnumerateInstanceExtensionProperties( nullptr, &availExtCount, nullptr );
    std::vector< VkExtensionProperties > availExts( availExtCount );
    vkEnumerateInstanceExtensionProperties( nullptr, &availExtCount, availExts.data() );

    uint32_t availLayerCount = 0;
    vkEnumerateInstanceLayerProperties( &availLayerCount, nullptr );
    std::vector< VkLayerProperties > availLayers( availLayerCount );
    vkEnumerateInstanceLayerProperties( &availLayerCount, availLayers.data() );

    std::vector< const char* > enabledLayers;
    bool                       validationActive = false;
    if ( aDesc.myEnableValidation ) {
        std::vector< const char* > requested;
        if ( aDesc.myValidationLayers != nullptr && aDesc.myValidationLayerCount > 0 ) {
            for ( uint32_t i = 0; i < aDesc.myValidationLayerCount; ++i ) {
                AppendUnique( requested, aDesc.myValidationLayers[ i ] );
            }
        }
        else {
            requested.push_back( "VK_LAYER_KHRONOS_validation" );
        }

        if ( std::all_of( requested.begin(), requested.end(), [ & ]( const char* l ) { return HasLayer( availLayers, l ); } ) ) {
            enabledLayers    = std::move( requested );
            validationActive = true;
            UtilLogger::Info( "RHI", "Vulkan validation layers enabled." );
        }
        else {
            UtilLogger::Warn( "RHI", "Validation layers requested but unavailable; continuing without validation." );
        }
    }

    std::vector< const char* > enabledExtensions;
    for ( uint32_t i = 0; i < aDesc.myExtraExtensionCount; ++i ) {
        AppendUnique( enabledExtensions, aDesc.myExtraExtensions[ i ] );
    }

    const bool debugUtilsActive = ( validationActive || aDesc.myEnableDebugUtils ) && HasName( availExts, VK_EXT_DEBUG_UTILS_EXTENSION_NAME );
    if ( debugUtilsActive ) {
        AppendUnique( enabledExtensions, VK_EXT_DEBUG_UTILS_EXTENSION_NAME );
    }

    VkApplicationInfo appInfo{ VK_STRUCTURE_TYPE_APPLICATION_INFO };
    appInfo.pApplicationName   = aDesc.myAppName != nullptr ? aDesc.myAppName : "Sirius Engine";
    appInfo.applicationVersion = VK_MAKE_API_VERSION( 0, 1, 0, 0 );
    appInfo.pEngineName        = aDesc.myEngineName != nullptr ? aDesc.myEngineName : "Sirius Engine";
    appInfo.engineVersion      = VK_MAKE_API_VERSION( 0, 1, 0, 0 );
    appInfo.apiVersion         = VK_API_VERSION_1_4;

    VkInstanceCreateInfo createInfo{ VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    createInfo.pApplicationInfo        = &appInfo;
    createInfo.enabledExtensionCount   = static_cast< uint32_t >( enabledExtensions.size() );
    createInfo.ppEnabledExtensionNames = enabledExtensions.data();
    createInfo.enabledLayerCount       = static_cast< uint32_t >( enabledLayers.size() );
    createInfo.ppEnabledLayerNames     = enabledLayers.data();

    if ( validationActive && debugUtilsActive ) {
        UtilDebugMessenger::SetupForInstanceCreate( createInfo );
    }

    VkInstance instance = VK_NULL_HANDLE;
    if ( vkCreateInstance( &createInfo, nullptr, &instance ) != VK_SUCCESS ) {
        UtilLogger::Error( "RHI", "vkCreateInstance failed." );
        return false;
    }

    InstanceImpl& impl         = myStorage.Emplace< InstanceImpl >();
    impl.myInstance            = instance;
    impl.myLoaderApiVersion    = loaderVersion;
    impl.myRequestedApiVersion = VK_API_VERSION_1_4;
    impl.myValidationEnabled   = validationActive;
    impl.myDebugUtilsEnabled   = debugUtilsActive;
    if ( validationActive && debugUtilsActive ) {
        impl.myOwnsDebugMessenger = UtilDebugMessenger::Create( instance );
    }

    UtilLogger::Info( "RHI", "Rhi_Instance created (Vulkan 1.4, loader=" + RhiVkFormatMap::FormatApiVersion( loaderVersion )
                                 + " validation=" + ( validationActive ? "on" : "off" ) + ")." );
    return true;
}

void Rhi_Instance::Shutdown() {
    if ( !myStorage.IsValid() ) {
        return;
    }
    InstanceImpl& impl = myStorage.Get< InstanceImpl >();
    if ( impl.myOwnsDebugMessenger ) {
        UtilDebugMessenger::Destroy( impl.myInstance );
    }
    vkDestroyInstance( impl.myInstance, nullptr );
    myStorage.Destroy< InstanceImpl >();
}

uint32_t Rhi_Instance::GetLoaderApiVersion() const {
    return myStorage.IsValid() ? myStorage.Get< InstanceImpl >().myLoaderApiVersion : 0;
}

uint32_t Rhi_Instance::GetRequestedApiVersion() const {
    return myStorage.IsValid() ? myStorage.Get< InstanceImpl >().myRequestedApiVersion : 0;
}

bool Rhi_Instance::IsValidationEnabled() const {
    return myStorage.IsValid() && myStorage.Get< InstanceImpl >().myValidationEnabled;
}

bool Rhi_Instance::IsDebugUtilsEnabled() const {
    return myStorage.IsValid() && myStorage.Get< InstanceImpl >().myDebugUtilsEnabled;
}

std::vector< Rhi_AdapterInfo > Rhi_Instance::EnumerateAdapters() const {
    std::vector< Rhi_AdapterInfo > adapters;
    if ( !myStorage.IsValid() ) {
        return adapters;
    }
    const VkInstance instance = myStorage.Get< InstanceImpl >().myInstance;
    uint32_t         count    = 0;
    if ( vkEnumeratePhysicalDevices( instance, &count, nullptr ) != VK_SUCCESS || count == 0 ) {
        return adapters;
    }
    std::vector< VkPhysicalDevice > devices( count );
    if ( vkEnumeratePhysicalDevices( instance, &count, devices.data() ) != VK_SUCCESS ) {
        return adapters;
    }
    adapters.reserve( count );
    for ( uint32_t i = 0; i < count; ++i ) {
        adapters.push_back( QueryAdapterInfo( devices[ i ], i ) );
    }
    return adapters;
}

uint32_t Rhi_Instance::SelectBestAdapterIndex() const {
    if ( !myStorage.IsValid() ) {
        return UINT32_MAX;
    }
    const VkInstance instance = myStorage.Get< InstanceImpl >().myInstance;
    uint32_t         count    = 0;
    if ( vkEnumeratePhysicalDevices( instance, &count, nullptr ) != VK_SUCCESS || count == 0 ) {
        return UINT32_MAX;
    }
    std::vector< VkPhysicalDevice > devices( count );
    if ( vkEnumeratePhysicalDevices( instance, &count, devices.data() ) != VK_SUCCESS ) {
        return UINT32_MAX;
    }
    uint32_t bestIdx   = UINT32_MAX;
    uint64_t bestScore = 0;
    for ( uint32_t i = 0; i < count; ++i ) {
        const Rhi_AdapterInfo info = QueryAdapterInfo( devices[ i ], i );
        if ( !info.mySupportsGraphics || info.myApiVersion < VK_API_VERSION_1_4 ) {
            continue;
        }
        const uint64_t score = RhiVkInternal::ScorePhysicalDevice( devices[ i ] );
        if ( score > bestScore ) {
            bestScore = score;
            bestIdx   = i;
        }
    }
    return bestIdx;
}

namespace RhiVkBridge {

VkInstance GetVkInstance( const Rhi_Instance& aInstance ) noexcept {
    return aInstance.IsValid() ? aInstance.Storage().Get< InstanceImpl >().myInstance : VK_NULL_HANDLE;
}

}  // namespace RhiVkBridge
