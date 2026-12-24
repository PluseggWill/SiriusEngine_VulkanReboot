#pragma once

#include "../Rhi/Rhi_Device.h"
#include "../Rhi/Rhi_Queue.h"
#include "../RhiUtil/RhiUtil_DeletionQueue.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vulkan/vulkan.h>

// Module: Vk_SubmissionTimeline — transitional RenderCore wrapper over Rhi_TimelineFence + RhiUtil_DeletionQueue.

using Vk_DeferredDeletionQueue = RhiUtil_DeletionQueue;

class Vk_SubmissionTimeline {
public:
    void Init( const Rhi_Device& aDevice, const char* aDebugName = nullptr );
    void Init( VkDevice aDevice, bool aTimelineSupported );
    void Shutdown();

    [[nodiscard]] bool IsEnabled() const {
        return myFence.IsValid();
    }

    [[nodiscard]] Rhi_TimelineFence& Fence() {
        return myFence;
    }
    [[nodiscard]] const Rhi_TimelineFence& Fence() const {
        return myFence;
    }
    [[nodiscard]] VkSemaphore Semaphore() const;

    [[nodiscard]] uint64_t AcquireSignalValue() {
        return myFence.AcquireNextValue();
    }
    void NotifySubmitted( uint64_t aSignalValue ) {
        myFence.NotifySubmitted( aSignalValue );
    }
    [[nodiscard]] uint64_t LastSubmittedValue() const {
        return myFence.LastSubmittedValue();
    }
    [[nodiscard]] bool WaitFor( uint64_t aCompletionValue, uint64_t aTimeoutNanoseconds = UINT64_MAX ) const {
        return myFence.Wait( aCompletionValue, aTimeoutNanoseconds );
    }
    [[nodiscard]] uint64_t CompletedValue() const {
        return myFence.CompletedValue();
    }

    void CollectRetired() {
        myRetired.Collect( myFence );
    }
    void RetireAfterLastSubmit( std::function< void() >&& aDeletor ) {
        myRetired.RetireAfterLastSubmit( myFence, std::move( aDeletor ) );
    }
    void FlushRetired() {
        myRetired.Flush();
    }

    [[nodiscard]] size_t PendingRetirementCount() const {
        return myRetired.PendingCount();
    }

private:
    Rhi_TimelineFence     myFence;
    RhiUtil_DeletionQueue myRetired;
};
