#pragma once

#include "../Rhi/Rhi_Queue.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>

// Module: RhiUtil_DeletionQueue — timeline-ordered deferred resource destruction (zero vulkan.h).

class RhiUtil_DeletionQueue {
public:
    void Retire( uint64_t aCompletionValue, std::function< void() >&& aDeletor );
    void RetireAfterLastSubmit( const Rhi_TimelineFence& aFence, std::function< void() >&& aDeletor );
    void Collect( uint64_t aCompletedValue );
    void Collect( const Rhi_TimelineFence& aFence );
    void Flush();

    [[nodiscard]] size_t PendingCount() const noexcept {
        return myEntries.size();
    }

private:
    struct Entry {
        uint64_t                myCompletionValue = 0;
        std::function< void() > myDeletor;
    };

    std::deque< Entry > myEntries;
};
