#include "RhiUtil_DeletionQueue.h"

#include <algorithm>

void RhiUtil_DeletionQueue::Retire( uint64_t aCompletionValue, std::function< void() >&& aDeletor ) {
    if ( !aDeletor ) {
        return;
    }
    const auto pos =
        std::upper_bound( myEntries.begin(), myEntries.end(), aCompletionValue, []( uint64_t aValue, const Entry& anEntry ) { return aValue < anEntry.myCompletionValue; } );
    myEntries.insert( pos, Entry{ aCompletionValue, std::move( aDeletor ) } );
}

void RhiUtil_DeletionQueue::RetireAfterLastSubmit( const Rhi_TimelineFence& aFence, std::function< void() >&& aDeletor ) {
    if ( !aDeletor ) {
        return;
    }
    const uint64_t lastValue = aFence.LastSubmittedValue();
    if ( !aFence.IsValid() || lastValue == 0 ) {
        aDeletor();
        return;
    }
    Retire( lastValue, std::move( aDeletor ) );
}

void RhiUtil_DeletionQueue::Collect( uint64_t aCompletedValue ) {
    while ( !myEntries.empty() && myEntries.front().myCompletionValue <= aCompletedValue ) {
        auto deletor = std::move( myEntries.front().myDeletor );
        myEntries.pop_front();
        deletor();
    }
}

void RhiUtil_DeletionQueue::Collect( const Rhi_TimelineFence& aFence ) {
    if ( !myEntries.empty() && aFence.IsValid() ) {
        Collect( aFence.CompletedValue() );
    }
}

void RhiUtil_DeletionQueue::Flush() {
    while ( !myEntries.empty() ) {
        auto deletor = std::move( myEntries.front().myDeletor );
        myEntries.pop_front();
        deletor();
    }
}
