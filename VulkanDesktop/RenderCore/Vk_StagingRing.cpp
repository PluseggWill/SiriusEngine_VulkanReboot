#include "Vk_StagingRing.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace {

uint64_t AlignUp( uint64_t aValue, uint64_t anAlignment ) {
    const uint64_t alignment = std::max< uint64_t >( 1, anAlignment );
    return ( ( aValue + alignment - 1 ) / alignment ) * alignment;
}

}  // namespace

void Vk_StagingRingAllocator::Init( uint64_t aCapacity ) {
    if ( aCapacity == 0 ) {
        throw std::invalid_argument( "Vk_StagingRingAllocator: capacity must be greater than zero" );
    }
    Reset();
    myCapacity = aCapacity;
}

void Vk_StagingRingAllocator::Reset() {
    myCapacity      = 0;
    myHead          = 0;
    myTail          = 0;
    myPeakUsedBytes = 0;
    myPending.clear();
}

bool Vk_StagingRingAllocator::TryReserve( uint64_t aSize, uint64_t anAlignment, Vk_StagingReservation& anOut ) {
    anOut = {};
    if ( aSize == 0 || aSize > myCapacity ) {
        return false;
    }

    uint64_t begin  = AlignUp( myHead, anAlignment );
    uint64_t offset = begin % myCapacity;
    if ( offset + aSize > myCapacity ) {
        // A Vulkan copy region cannot straddle the end of one VkBuffer.
        begin += myCapacity - offset;
        offset = 0;
    }

    const uint64_t end = begin + aSize;
    if ( end - myTail > myCapacity ) {
        return false;
    }

    anOut.myBegin   = begin;
    anOut.myEnd     = end;
    anOut.myOffset  = static_cast< VkDeviceSize >( offset );
    anOut.mySize    = static_cast< VkDeviceSize >( aSize );
    myHead          = end;
    myPeakUsedBytes = std::max( myPeakUsedBytes, UsedBytes() );
    return true;
}

void Vk_StagingRingAllocator::Commit( const Vk_StagingReservation& aReservation, uint64_t aCompletionValue ) {
    if ( !aReservation.IsValid() ) {
        return;
    }
    if ( !myPending.empty() && aReservation.myEnd < myPending.back().myEnd ) {
        throw std::logic_error( "Vk_StagingRingAllocator: reservations must be committed in allocation order" );
    }
    myPending.push_back( { aReservation.myEnd, aCompletionValue } );
}

void Vk_StagingRingAllocator::Collect( uint64_t aCompletedValue ) {
    while ( !myPending.empty() && myPending.front().myCompletionValue <= aCompletedValue ) {
        myTail = myPending.front().myEnd;
        myPending.pop_front();
    }
    if ( myPending.empty() && myTail == myHead ) {
        // Avoid unbounded absolute counters during long editor sessions.
        myHead = 0;
        myTail = 0;
    }
}

void Vk_StagingRing::Init( VmaAllocator anAllocator, VkDeviceSize aCapacity, uint32_t aGraphicsQueueFamily, uint32_t aTransferQueueFamily ) {
    Shutdown();
    if ( anAllocator == VK_NULL_HANDLE || aCapacity == 0 ) {
        throw std::invalid_argument( "Vk_StagingRing: invalid allocator or capacity" );
    }

    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType               = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size                = aCapacity;
    bufferInfo.usage               = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    const uint32_t queueFamilies[] = { aGraphicsQueueFamily, aTransferQueueFamily };
    if ( aGraphicsQueueFamily == aTransferQueueFamily ) {
        bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    }
    else {
        // The same persistent ring serves immediate transfer uploads and
        // budgeted graphics-queue batches; concurrent sharing avoids ownership
        // hand-offs for this host-visible scratch buffer.
        bufferInfo.sharingMode           = VK_SHARING_MODE_CONCURRENT;
        bufferInfo.queueFamilyIndexCount = 2;
        bufferInfo.pQueueFamilyIndices   = queueFamilies;
    }

    VmaAllocationCreateInfo allocationInfo{};
    allocationInfo.usage = VMA_MEMORY_USAGE_CPU_TO_GPU;
    allocationInfo.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;

    VmaAllocationInfo createdInfo{};
    if ( vmaCreateBuffer( anAllocator, &bufferInfo, &allocationInfo, &myBuffer.myBuffer, &myBuffer.myAllocation, &createdInfo ) != VK_SUCCESS ) {
        throw std::runtime_error( "Vk_StagingRing: persistent staging buffer creation failed" );
    }

    myAllocator  = anAllocator;
    myMappedData = createdInfo.pMappedData;
    if ( myMappedData == nullptr ) {
        vmaDestroyBuffer( myAllocator, myBuffer.myBuffer, myBuffer.myAllocation );
        myAllocator = VK_NULL_HANDLE;
        myBuffer    = {};
        throw std::runtime_error( "Vk_StagingRing: persistent map was not provided by VMA" );
    }
    myAllocatorState.Init( static_cast< uint64_t >( aCapacity ) );
}

void Vk_StagingRing::Shutdown() {
    if ( myAllocator != VK_NULL_HANDLE && myBuffer.myBuffer != VK_NULL_HANDLE ) {
        vmaDestroyBuffer( myAllocator, myBuffer.myBuffer, myBuffer.myAllocation );
    }
    myAllocator  = VK_NULL_HANDLE;
    myBuffer     = {};
    myMappedData = nullptr;
    myAllocatorState.Reset();
}

bool Vk_StagingRing::Stage( const void* someData, VkDeviceSize aSize, VkDeviceSize anAlignment, Vk_StagingSlice& anOut ) {
    anOut = {};
    if ( someData == nullptr || myMappedData == nullptr ) {
        return false;
    }

    Vk_StagingReservation reservation{};
    if ( !myAllocatorState.TryReserve( static_cast< uint64_t >( aSize ), static_cast< uint64_t >( anAlignment ), reservation ) ) {
        return false;
    }

    std::memcpy( static_cast< uint8_t* >( myMappedData ) + reservation.myOffset, someData, static_cast< size_t >( aSize ) );
    vmaFlushAllocation( myAllocator, myBuffer.myAllocation, reservation.myOffset, reservation.mySize );

    anOut.myBuffer      = myBuffer.myBuffer;
    anOut.myReservation = reservation;
    return true;
}

void Vk_StagingRing::Commit( const Vk_StagingSlice& aSlice, uint64_t aCompletionValue ) {
    myAllocatorState.Commit( aSlice.myReservation, aCompletionValue );
}

void Vk_StagingRing::Collect( uint64_t aCompletedValue ) {
    myAllocatorState.Collect( aCompletedValue );
}
