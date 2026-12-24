#pragma once

#include "Rhi_Storage.h"
#include "Rhi_Types.h"

#include <cstdint>

// Module: Rhi_Queue — Vulkan 1.4 native TimelineFence and multi-queue submission (zero vulkan.h).

class Rhi_TimelineFence {
public:
    static constexpr size_t kStorageSize  = 48;
    static constexpr size_t kStorageAlign = 8;

    Rhi_TimelineFence() = default;
    ~Rhi_TimelineFence();

    Rhi_TimelineFence( const Rhi_TimelineFence& )            = delete;
    Rhi_TimelineFence& operator=( const Rhi_TimelineFence& ) = delete;
    Rhi_TimelineFence( Rhi_TimelineFence&& aOther ) noexcept;
    Rhi_TimelineFence& operator=( Rhi_TimelineFence&& aOther ) noexcept;

    void Shutdown();

    [[nodiscard]] bool IsValid() const noexcept {
        return myStorage.IsValid();
    }
    [[nodiscard]] explicit operator bool() const noexcept {
        return IsValid();
    }

    [[nodiscard]] uint64_t AcquireNextValue();
    void                   NotifySubmitted( uint64_t aValue );
    [[nodiscard]] uint64_t LastSubmittedValue() const;
    [[nodiscard]] uint64_t CompletedValue() const;
    [[nodiscard]] bool     Wait( uint64_t aValue, uint64_t aTimeoutNs = UINT64_MAX ) const;
    [[nodiscard]] bool     SignalHost( uint64_t aValue );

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

struct Rhi_FenceWait {
    const Rhi_TimelineFence* myFence = nullptr;
    uint64_t                 myValue = 0;
    Rhi_PipelineStage        myStage = Rhi_PipelineStage::AllCommands;
};

struct Rhi_FenceSignal {
    Rhi_TimelineFence* myFence = nullptr;
    uint64_t           myValue = 0;
    Rhi_PipelineStage  myStage = Rhi_PipelineStage::AllCommands;
};

struct Rhi_SubmitBatch {
    const Rhi_FenceWait*   myWaits       = nullptr;
    uint32_t               myWaitCount   = 0;
    const Rhi_FenceSignal* mySignals     = nullptr;
    uint32_t               mySignalCount = 0;

    // Transitional native command buffer escape hatch until Phase C Rhi_CmdListBase lands.
    void* const* myNativeCommandBuffers = nullptr;
    uint32_t     myCommandBufferCount   = 0;

    // Optional WSI binary semaphore hooks owned by Rhi_SwapChain.
    void*             myNativeWaitBinarySemaphore   = nullptr;
    Rhi_PipelineStage myNativeWaitBinaryStage       = Rhi_PipelineStage::ColorAttachment;
    void*             myNativeSignalBinarySemaphore = nullptr;
};

class Rhi_Queue {
public:
    static constexpr size_t kStorageSize  = 48;
    static constexpr size_t kStorageAlign = 8;

    Rhi_Queue() = default;
    ~Rhi_Queue();

    Rhi_Queue( const Rhi_Queue& )            = delete;
    Rhi_Queue& operator=( const Rhi_Queue& ) = delete;
    Rhi_Queue( Rhi_Queue&& aOther ) noexcept;
    Rhi_Queue& operator=( Rhi_Queue&& aOther ) noexcept;

    void Shutdown();

    [[nodiscard]] bool IsValid() const noexcept {
        return myStorage.IsValid();
    }
    [[nodiscard]] explicit operator bool() const noexcept {
        return IsValid();
    }

    [[nodiscard]] Rhi_QueueType GetType() const;
    [[nodiscard]] uint32_t      GetFamilyIndex() const;
    [[nodiscard]] bool          IsDedicated() const;

    [[nodiscard]] bool Submit( const Rhi_SubmitBatch& aBatch );
    [[nodiscard]] bool Signal( Rhi_TimelineFence& aFence, uint64_t aValue );
    [[nodiscard]] bool WaitIdle() const;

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
