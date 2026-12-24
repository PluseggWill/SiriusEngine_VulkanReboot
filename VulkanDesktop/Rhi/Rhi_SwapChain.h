#pragma once

#include "Rhi_Storage.h"
#include "Rhi_Types.h"

#include <cstdint>

// Module: Rhi_SwapChain — WSI presentation swapchain and internal binary semaphores (zero vulkan.h).

struct Rhi_SwapChainDesc {
    void*           myNativeSurface       = nullptr;  // Opaque VkSurfaceKHR handle.
    uint32_t        myWidth               = 0;
    uint32_t        myHeight              = 0;
    uint32_t        myPreferredImageCount = 3;
    uint32_t        myMinImageCountFloor  = 2;
    uint32_t        myFramesInFlight      = 2;
    Rhi_PresentMode myPresentMode         = Rhi_PresentMode::Fifo;
    bool            myAllowTransferSrc    = false;
    const char*     myDebugName           = nullptr;
};

struct Rhi_SwapChainAcquireResult {
    Rhi_SwapChainStatus myStatus     = Rhi_SwapChainStatus::Error;
    uint32_t            myImageIndex = 0;
};

class Rhi_SwapChain {
public:
    static constexpr size_t kStorageSize  = 320;
    static constexpr size_t kStorageAlign = 8;

    Rhi_SwapChain() = default;
    ~Rhi_SwapChain();

    Rhi_SwapChain( const Rhi_SwapChain& )            = delete;
    Rhi_SwapChain& operator=( const Rhi_SwapChain& ) = delete;
    Rhi_SwapChain( Rhi_SwapChain&& aOther ) noexcept;
    Rhi_SwapChain& operator=( Rhi_SwapChain&& aOther ) noexcept;

    void Shutdown();

    [[nodiscard]] bool IsValid() const noexcept {
        return myStorage.IsValid();
    }

    [[nodiscard]] explicit operator bool() const noexcept {
        return IsValid();
    }

    // Rebuilds the underlying WSI swapchain using oldSwapchain handoff.
    // Caller must ensure GPU work referencing old swapchain images has finished.
    [[nodiscard]] bool Resize( uint32_t aWidth, uint32_t aHeight, Rhi_PresentMode aPresentMode, bool aAllowTransferSrc );

    // Rebinds to a recreated native surface (e.g. after SurfaceLost).
    void SetNativeSurface( void* aNativeSurface );

    // Acquires next presentable image, signaling this frame slot's internal WSI acquire semaphore.
    [[nodiscard]] Rhi_SwapChainAcquireResult AcquireNextImage( uint32_t aFrameSlot, uint64_t aTimeoutNs = UINT64_MAX );

    // Presents aImageIndex, waiting on the image's internal render-finished binary semaphore.
    [[nodiscard]] Rhi_SwapChainStatus Present( uint32_t aImageIndex, float* aOutPresentWaitMs = nullptr );

    [[nodiscard]] Rhi_Extent2D    GetExtent() const;
    [[nodiscard]] Rhi_Format      GetFormat() const;
    [[nodiscard]] uint32_t        GetImageCount() const;
    [[nodiscard]] Rhi_PresentMode GetPresentMode() const;

    void SetDebugName( const char* aName );

    Rhi_OpaqueStorage< kStorageSize, kStorageAlign >& Storage() noexcept {
        return myStorage;
    }
    const Rhi_OpaqueStorage< kStorageSize, kStorageAlign >& Storage() const noexcept {
        return myStorage;
    }

private:
    Rhi_OpaqueStorage< kStorageSize, kStorageAlign > myStorage;
};
