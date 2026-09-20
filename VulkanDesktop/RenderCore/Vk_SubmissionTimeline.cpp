#include "Vk_SubmissionTimeline.h"

#include "../Util/Util_Logger.h"

#include <algorithm>
#include <stdexcept>

void Vk_DeferredDeletionQueue::Retire( uint64_t aCompletionValue, std::function< void() >&& aDeletor ) {
    if ( !aDeletor ) {
        return;
    }

    Entry      entry{ aCompletionValue, std::move( aDeletor ) };
    const auto insertAt =
        std::upper_bound( myEntries.begin(), myEntries.end(), aCompletionValue, []( uint64_t aValue, const Entry& anEntry ) { return aValue < anEntry.myCompletionValue; } );
    myEntries.insert( insertAt, std::move( entry ) );
}

void Vk_DeferredDeletionQueue::Collect( uint64_t aCompletedValue ) {
    while ( !myEntries.empty() && myEntries.front().myCompletionValue <= aCompletedValue ) {
        std::function< void() > deletor = std::move( myEntries.front().myDeletor );
        myEntries.pop_front();
        deletor();
    }
}

void Vk_DeferredDeletionQueue::Flush() {
    while ( !myEntries.empty() ) {
        std::function< void() > deletor = std::move( myEntries.front().myDeletor );
        myEntries.pop_front();
        deletor();
    }
}

void Vk_SubmissionTimeline::Init( VkDevice aDevice, bool aTimelineSupported ) {
    Shutdown();
    myDevice = aDevice;
    if ( myDevice == VK_NULL_HANDLE || !aTimelineSupported ) {
        UtilLogger::Warn( "SYNC", "Timeline semaphore unavailable; deferred GPU retirement uses compatibility waits." );
        return;
    }

    VkSemaphoreTypeCreateInfo typeInfo{};
    typeInfo.sType         = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
    typeInfo.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    typeInfo.initialValue  = 0;

    VkSemaphoreCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    createInfo.pNext = &typeInfo;
    if ( vkCreateSemaphore( myDevice, &createInfo, nullptr, &mySemaphore ) != VK_SUCCESS ) {
        myDevice = VK_NULL_HANDLE;
        throw std::runtime_error( "Vk_SubmissionTimeline: vkCreateSemaphore failed" );
    }
}

void Vk_SubmissionTimeline::Shutdown() {
    myRetired.Flush();
    if ( myDevice != VK_NULL_HANDLE && mySemaphore != VK_NULL_HANDLE ) {
        vkDestroySemaphore( myDevice, mySemaphore, nullptr );
    }
    myDevice             = VK_NULL_HANDLE;
    mySemaphore          = VK_NULL_HANDLE;
    myNextSignalValue    = 1;
    myLastSubmittedValue = 0;
}

uint64_t Vk_SubmissionTimeline::AcquireSignalValue() {
    return IsEnabled() ? myNextSignalValue++ : 0;
}

void Vk_SubmissionTimeline::NotifySubmitted( uint64_t aSignalValue ) {
    if ( IsEnabled() && aSignalValue > myLastSubmittedValue ) {
        myLastSubmittedValue = aSignalValue;
    }
}

bool Vk_SubmissionTimeline::WaitFor( uint64_t aCompletionValue, uint64_t aTimeoutNanoseconds ) const {
    if ( !IsEnabled() || aCompletionValue == 0 ) {
        return true;
    }

    VkSemaphoreWaitInfo waitInfo{};
    waitInfo.sType          = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
    waitInfo.semaphoreCount = 1;
    waitInfo.pSemaphores    = &mySemaphore;
    waitInfo.pValues        = &aCompletionValue;
    return vkWaitSemaphores( myDevice, &waitInfo, aTimeoutNanoseconds ) == VK_SUCCESS;
}

uint64_t Vk_SubmissionTimeline::CompletedValue() const {
    if ( !IsEnabled() ) {
        return myLastSubmittedValue;
    }

    uint64_t completedValue = 0;
    return vkGetSemaphoreCounterValue( myDevice, mySemaphore, &completedValue ) == VK_SUCCESS ? completedValue : 0;
}

void Vk_SubmissionTimeline::CollectRetired() {
    if ( !IsEnabled() ) {
        return;
    }

    myRetired.Collect( CompletedValue() );
}

void Vk_SubmissionTimeline::RetireAfterLastSubmit( std::function< void() >&& aDeletor ) {
    if ( !aDeletor ) {
        return;
    }
    if ( !IsEnabled() || myLastSubmittedValue == 0 ) {
        aDeletor();
        return;
    }
    myRetired.Retire( myLastSubmittedValue, std::move( aDeletor ) );
}

void Vk_SubmissionTimeline::FlushRetired() {
    myRetired.Flush();
}
