#pragma once

#include "Rhi_Storage.h"
#include "Rhi_Types.h"

#include <cstdint>
#include <vector>

// Module: Rhi_Instance — GPU API instance and adapter discovery (zero vulkan.h).

struct Rhi_InstanceDesc {
    const char*        myAppName              = "Sirius Engine";
    const char*        myEngineName           = "Sirius Engine";
    bool               myEnableValidation     = false;
    bool               myEnableDebugUtils     = false;
    const char* const* myExtraExtensions      = nullptr;
    uint32_t           myExtraExtensionCount  = 0;
    const char* const* myValidationLayers     = nullptr;
    uint32_t           myValidationLayerCount = 0;
};

struct Rhi_AdapterInfo {
    uint32_t        myAdapterIndex = 0;
    char            myName[ 256 ]{};
    uint32_t        myVendorId                        = 0;
    uint32_t        myDeviceId                        = 0;
    uint32_t        myDriverVersion                   = 0;
    uint32_t        myApiVersion                      = 0;
    Rhi_AdapterType myType                            = Rhi_AdapterType::Other;
    bool            mySupportsGraphics                = false;
    bool            mySupportsCompute                 = false;
    bool            mySupportsCopy                    = false;
    bool            myHasDedicatedComputeQueue        = false;
    bool            myHasDedicatedCopyQueue           = false;
    bool            mySupportsTimelineSemaphore       = false;
    bool            mySupportsSynchronization2        = false;
    bool            mySupportsDescriptorIndexing      = false;
    bool            mySupportsDynamicRendering        = false;
    bool            mySupportsTimestampQueries        = false;
    float           myTimestampPeriodNs               = 0.0f;
    uint32_t        myGraphicsTimestampValidBits      = 0;
    uint32_t        myMaxPushConstantsSize            = 0;
    uint64_t        myMinUniformBufferOffsetAlignment = 0;
    uint64_t        myDedicatedVideoMemoryBytes       = 0;
};

class Rhi_Instance {
public:
    static constexpr size_t kStorageSize  = 64;
    static constexpr size_t kStorageAlign = 8;

    Rhi_Instance() = default;
    ~Rhi_Instance();

    Rhi_Instance( const Rhi_Instance& )            = delete;
    Rhi_Instance& operator=( const Rhi_Instance& ) = delete;
    Rhi_Instance( Rhi_Instance&& aOther ) noexcept;
    Rhi_Instance& operator=( Rhi_Instance&& aOther ) noexcept;

    [[nodiscard]] bool Init( const Rhi_InstanceDesc& aDesc );
    void               Shutdown();

    [[nodiscard]] bool IsValid() const noexcept {
        return myStorage.IsValid();
    }

    [[nodiscard]] explicit operator bool() const noexcept {
        return IsValid();
    }

    [[nodiscard]] uint32_t GetLoaderApiVersion() const;
    [[nodiscard]] uint32_t GetRequestedApiVersion() const;
    [[nodiscard]] bool     IsValidationEnabled() const;
    [[nodiscard]] bool     IsDebugUtilsEnabled() const;

    [[nodiscard]] std::vector< Rhi_AdapterInfo > EnumerateAdapters() const;
    [[nodiscard]] uint32_t                       SelectBestAdapterIndex() const;

    // Internal storage accessor for Rhi/Vulkan/ implementation only.
    Rhi_OpaqueStorage< kStorageSize, kStorageAlign >& Storage() noexcept {
        return myStorage;
    }
    const Rhi_OpaqueStorage< kStorageSize, kStorageAlign >& Storage() const noexcept {
        return myStorage;
    }

private:
    Rhi_OpaqueStorage< kStorageSize, kStorageAlign > myStorage;
};
