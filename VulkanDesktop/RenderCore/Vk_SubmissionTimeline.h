#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <vulkan/vulkan.h>

// CPU-side part of deferred destruction. Each callback becomes safe after the
// GPU timeline reaches its retirement value. This class contains no Vulkan
// calls, so its ordering rules are easy to unit test.
class Vk_DeferredDeletionQueue {
public:
    void Retire( uint64_t aCompletionValue, std::function< void() >&& aDeletor );
    void Collect( uint64_t aCompletedValue );
    void Flush();

    size_t PendingCount() const {
        return myEntries.size();
    }

private:
    struct Entry {
        uint64_t                myCompletionValue = 0;
        std::function< void() > myDeletor;
    };

    std::deque< Entry > myEntries;
};

// One monotonically increasing completion clock for submissions on one queue.
//
// A fence answers "is this frame slot reusable?". The timeline answers
// "has every submission up to value N finished?". Resource replacement uses
// the latter so old handles can stay alive without stopping the whole device.
class Vk_SubmissionTimeline {
public:
    void Init( VkDevice aDevice, bool aTimelineSupported );
    void Shutdown();

    bool IsEnabled() const {
        return mySemaphore != VK_NULL_HANDLE;
    }

    VkSemaphore Semaphore() const {
        return mySemaphore;
    }

    uint64_t AcquireSignalValue();
    void     NotifySubmitted( uint64_t aSignalValue );

    uint64_t LastSubmittedValue() const {
        return myLastSubmittedValue;
    }

    bool     WaitFor( uint64_t aCompletionValue, uint64_t aTimeoutNanoseconds = UINT64_MAX ) const;
    uint64_t CompletedValue() const;
    void     CollectRetired();
    void     RetireAfterLastSubmit( std::function< void() >&& aDeletor );
    void     FlushRetired();

    size_t PendingRetirementCount() const {
        return myRetired.PendingCount();
    }

private:
    VkDevice                 myDevice             = VK_NULL_HANDLE;
    VkSemaphore              mySemaphore          = VK_NULL_HANDLE;
    uint64_t                 myNextSignalValue    = 1;
    uint64_t                 myLastSubmittedValue = 0;
    Vk_DeferredDeletionQueue myRetired;
};
