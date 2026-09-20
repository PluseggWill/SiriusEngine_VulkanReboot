#pragma once

#include "Vk_AllocatedResource.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <vk_mem_alloc.h>
#include <vulkan/vulkan.h>

// Logical reservation in a circular upload buffer. The absolute begin/end
// counters make wrap-around bookkeeping independent from the Vulkan buffer
// offset, which keeps the allocator easy to test.
struct Vk_StagingReservation {
    uint64_t     myBegin  = 0;
    uint64_t     myEnd    = 0;
    VkDeviceSize myOffset = 0;
    VkDeviceSize mySize   = 0;

    bool IsValid() const {
        return mySize > 0;
    }
};

// CPU-only ring arithmetic. Reservations are reclaimed in submission order
// after the transfer completion clock reaches their completion value.
class Vk_StagingRingAllocator {
public:
    void Init( uint64_t aCapacity );
    void Reset();

    bool TryReserve( uint64_t aSize, uint64_t anAlignment, Vk_StagingReservation& anOut );
    void Commit( const Vk_StagingReservation& aReservation, uint64_t aCompletionValue );
    void Collect( uint64_t aCompletedValue );

    uint64_t Capacity() const {
        return myCapacity;
    }
    uint64_t UsedBytes() const {
        return myHead - myTail;
    }
    uint64_t PeakUsedBytes() const {
        return myPeakUsedBytes;
    }
    size_t PendingCount() const {
        return myPending.size();
    }

private:
    struct PendingRange {
        uint64_t myEnd             = 0;
        uint64_t myCompletionValue = 0;
    };

    uint64_t                   myCapacity      = 0;
    uint64_t                   myHead          = 0;
    uint64_t                   myTail          = 0;
    uint64_t                   myPeakUsedBytes = 0;
    std::deque< PendingRange > myPending;
};

// View returned to an uploader. Bytes are already copied by Stage(); callers
// record from myBuffer/myReservation.myOffset, then retire the slice with the
// completion value returned by that submission.
struct Vk_StagingSlice {
    VkBuffer              myBuffer = VK_NULL_HANDLE;
    Vk_StagingReservation myReservation{};

    bool IsValid() const {
        return myBuffer != VK_NULL_HANDLE && myReservation.IsValid();
    }
};

class Vk_StagingRing {
public:
    void Init( VmaAllocator anAllocator, VkDeviceSize aCapacity, uint32_t aGraphicsQueueFamily, uint32_t aTransferQueueFamily );
    void Shutdown();

    bool Stage( const void* someData, VkDeviceSize aSize, VkDeviceSize anAlignment, Vk_StagingSlice& anOut );
    void Commit( const Vk_StagingSlice& aSlice, uint64_t aCompletionValue );
    void Collect( uint64_t aCompletedValue );

    VkDeviceSize Capacity() const {
        return static_cast< VkDeviceSize >( myAllocatorState.Capacity() );
    }
    VkDeviceSize UsedBytes() const {
        return static_cast< VkDeviceSize >( myAllocatorState.UsedBytes() );
    }
    VkDeviceSize PeakUsedBytes() const {
        return static_cast< VkDeviceSize >( myAllocatorState.PeakUsedBytes() );
    }

private:
    VmaAllocator            myAllocator = VK_NULL_HANDLE;
    Vk_AllocatedBuffer      myBuffer{};
    void*                   myMappedData = nullptr;
    Vk_StagingRingAllocator myAllocatorState;
};
