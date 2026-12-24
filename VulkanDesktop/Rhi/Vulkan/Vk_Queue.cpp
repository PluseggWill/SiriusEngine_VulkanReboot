#include "../Rhi_Queue.h"

#include "../../Util/Util_Logger.h"
#include "Vk_FormatMap.h"
#include "Vk_NativeBridge.h"

#include <array>
#include <string>
#include <vector>

namespace {

using RhiVkInternal::QueueImpl;
using RhiVkInternal::TimelineFenceImpl;

static_assert( sizeof( TimelineFenceImpl ) <= Rhi_TimelineFence::kStorageSize, "TimelineFenceImpl exceeds Rhi_TimelineFence inline storage." );
static_assert( alignof( TimelineFenceImpl ) <= Rhi_TimelineFence::kStorageAlign, "TimelineFenceImpl exceeds Rhi_TimelineFence inline alignment." );
static_assert( sizeof( QueueImpl ) <= Rhi_Queue::kStorageSize, "QueueImpl exceeds Rhi_Queue inline storage." );
static_assert( alignof( QueueImpl ) <= Rhi_Queue::kStorageAlign, "QueueImpl exceeds Rhi_Queue inline alignment." );

constexpr size_t kInlineBatchCap = 16;

}  // namespace

// --- Rhi_TimelineFence ---

Rhi_TimelineFence::~Rhi_TimelineFence() {
    Shutdown();
}

Rhi_TimelineFence::Rhi_TimelineFence( Rhi_TimelineFence&& aOther ) noexcept {
    myStorage.MoveFrom< TimelineFenceImpl >( aOther.myStorage );
}

Rhi_TimelineFence& Rhi_TimelineFence::operator=( Rhi_TimelineFence&& aOther ) noexcept {
    if ( this != &aOther ) {
        Shutdown();
        myStorage.MoveFrom< TimelineFenceImpl >( aOther.myStorage );
    }
    return *this;
}

void Rhi_TimelineFence::Shutdown() {
    if ( !myStorage.IsValid() ) {
        return;
    }
    TimelineFenceImpl& impl = myStorage.Get< TimelineFenceImpl >();
    vkDestroySemaphore( impl.myDevice, impl.mySemaphore, nullptr );
    myStorage.Destroy< TimelineFenceImpl >();
}

uint64_t Rhi_TimelineFence::AcquireNextValue() {
    return myStorage.IsValid() ? myStorage.Get< TimelineFenceImpl >().myNextSignalValue++ : 0;
}

void Rhi_TimelineFence::NotifySubmitted( uint64_t aValue ) {
    if ( !myStorage.IsValid() ) {
        return;
    }
    TimelineFenceImpl& impl = myStorage.Get< TimelineFenceImpl >();
    if ( aValue > impl.myLastSubmittedValue ) {
        impl.myLastSubmittedValue = aValue;
    }
    if ( aValue >= impl.myNextSignalValue ) {
        impl.myNextSignalValue = aValue + 1;
    }
}

uint64_t Rhi_TimelineFence::LastSubmittedValue() const {
    return myStorage.IsValid() ? myStorage.Get< TimelineFenceImpl >().myLastSubmittedValue : 0;
}

uint64_t Rhi_TimelineFence::CompletedValue() const {
    if ( !myStorage.IsValid() ) {
        return 0;
    }
    const TimelineFenceImpl& impl  = myStorage.Get< TimelineFenceImpl >();
    uint64_t                 value = 0;
    return vkGetSemaphoreCounterValue( impl.myDevice, impl.mySemaphore, &value ) == VK_SUCCESS ? value : 0;
}

bool Rhi_TimelineFence::Wait( uint64_t aValue, uint64_t aTimeoutNs ) const {
    if ( aValue == 0 ) {
        return true;
    }
    if ( !myStorage.IsValid() ) {
        return false;
    }
    const TimelineFenceImpl& impl = myStorage.Get< TimelineFenceImpl >();
    VkSemaphoreWaitInfo      waitInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO };
    waitInfo.semaphoreCount = 1;
    waitInfo.pSemaphores    = &impl.mySemaphore;
    waitInfo.pValues        = &aValue;
    return vkWaitSemaphores( impl.myDevice, &waitInfo, aTimeoutNs ) == VK_SUCCESS;
}

bool Rhi_TimelineFence::SignalHost( uint64_t aValue ) {
    if ( !myStorage.IsValid() ) {
        return false;
    }
    const TimelineFenceImpl& impl = myStorage.Get< TimelineFenceImpl >();
    VkSemaphoreSignalInfo    signalInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO };
    signalInfo.semaphore = impl.mySemaphore;
    signalInfo.value     = aValue;
    if ( vkSignalSemaphore( impl.myDevice, &signalInfo ) != VK_SUCCESS ) {
        return false;
    }
    NotifySubmitted( aValue );
    return true;
}

void Rhi_TimelineFence::SetDebugName( const char* aName ) {
    if ( !myStorage.IsValid() ) {
        return;
    }
    const TimelineFenceImpl& impl = myStorage.Get< TimelineFenceImpl >();
    RhiVkInternal::SetObjectDebugName( impl.myDevice, impl.mySetDebugName, VK_OBJECT_TYPE_SEMAPHORE, reinterpret_cast< uint64_t >( impl.mySemaphore ), aName );
}

// --- Rhi_Queue ---

Rhi_Queue::~Rhi_Queue() {
    Shutdown();
}

Rhi_Queue::Rhi_Queue( Rhi_Queue&& aOther ) noexcept {
    myStorage.MoveFrom< QueueImpl >( aOther.myStorage );
}

Rhi_Queue& Rhi_Queue::operator=( Rhi_Queue&& aOther ) noexcept {
    if ( this != &aOther ) {
        Shutdown();
        myStorage.MoveFrom< QueueImpl >( aOther.myStorage );
    }
    return *this;
}

void Rhi_Queue::Shutdown() {
    if ( myStorage.IsValid() ) {
        myStorage.Destroy< QueueImpl >();
    }
}

Rhi_QueueType Rhi_Queue::GetType() const {
    return myStorage.IsValid() ? myStorage.Get< QueueImpl >().myType : Rhi_QueueType::Graphics;
}

uint32_t Rhi_Queue::GetFamilyIndex() const {
    return myStorage.IsValid() ? myStorage.Get< QueueImpl >().myFamilyIndex : UINT32_MAX;
}

bool Rhi_Queue::IsDedicated() const {
    return myStorage.IsValid() && myStorage.Get< QueueImpl >().myIsDedicated;
}

bool Rhi_Queue::Submit( const Rhi_SubmitBatch& aBatch ) {
    if ( !myStorage.IsValid() ) {
        return false;
    }
    if ( ( aBatch.myWaitCount > 0 && aBatch.myWaits == nullptr ) || ( aBatch.myCommandBufferCount > 0 && aBatch.myNativeCommandBuffers == nullptr )
         || ( aBatch.mySignalCount > 0 && aBatch.mySignals == nullptr ) ) {
        return false;
    }
    const QueueImpl& impl = myStorage.Get< QueueImpl >();

    std::array< VkSemaphoreSubmitInfo, kInlineBatchCap >     waitInline;
    std::array< VkSemaphoreSubmitInfo, kInlineBatchCap >     signalInline;
    std::array< VkCommandBufferSubmitInfo, kInlineBatchCap > cmdInline;
    std::vector< VkSemaphoreSubmitInfo >                     waitHeap;
    std::vector< VkSemaphoreSubmitInfo >                     signalHeap;
    std::vector< VkCommandBufferSubmitInfo >                 cmdHeap;

    const size_t maxWaits   = static_cast< size_t >( aBatch.myWaitCount ) + ( aBatch.myNativeWaitBinarySemaphore != nullptr ? 1u : 0u );
    const size_t maxSignals = static_cast< size_t >( aBatch.mySignalCount ) + ( aBatch.myNativeSignalBinarySemaphore != nullptr ? 1u : 0u );

    VkSemaphoreSubmitInfo*     waits   = maxWaits > kInlineBatchCap ? ( waitHeap.resize( maxWaits ), waitHeap.data() ) : waitInline.data();
    VkSemaphoreSubmitInfo*     signals = maxSignals > kInlineBatchCap ? ( signalHeap.resize( maxSignals ), signalHeap.data() ) : signalInline.data();
    VkCommandBufferSubmitInfo* cmds    = aBatch.myCommandBufferCount > kInlineBatchCap ? ( cmdHeap.resize( aBatch.myCommandBufferCount ), cmdHeap.data() ) : cmdInline.data();

    uint32_t waitCount = 0;
    if ( aBatch.myNativeWaitBinarySemaphore != nullptr ) {
        waits[ waitCount++ ] = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
                                 nullptr,
                                 reinterpret_cast< VkSemaphore >( aBatch.myNativeWaitBinarySemaphore ),
                                 0,
                                 RhiVkFormatMap::ToVkStageFlags2( aBatch.myNativeWaitBinaryStage ),
                                 0 };
    }
    for ( uint32_t i = 0; i < aBatch.myWaitCount; ++i ) {
        const Rhi_FenceWait& w = aBatch.myWaits[ i ];
        if ( w.myFence != nullptr && w.myFence->IsValid() && w.myValue > 0 ) {
            waits[ waitCount++ ] = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,      nullptr, RhiVkBridge::GetVkSemaphore( *w.myFence ), w.myValue,
                                     RhiVkFormatMap::ToVkStageFlags2( w.myStage ), 0 };
        }
    }

    uint32_t cmdCount = 0;
    for ( uint32_t i = 0; i < aBatch.myCommandBufferCount; ++i ) {
        const VkCommandBuffer cb = reinterpret_cast< VkCommandBuffer >( aBatch.myNativeCommandBuffers[ i ] );
        if ( cb != VK_NULL_HANDLE ) {
            cmds[ cmdCount++ ] = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, nullptr, cb, 0 };
        }
    }

    uint32_t signalCount = 0;
    if ( aBatch.myNativeSignalBinarySemaphore != nullptr ) {
        signals[ signalCount++ ] = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, nullptr, reinterpret_cast< VkSemaphore >( aBatch.myNativeSignalBinarySemaphore ), 0,
                                     VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,    0 };
    }
    for ( uint32_t i = 0; i < aBatch.mySignalCount; ++i ) {
        const Rhi_FenceSignal& s = aBatch.mySignals[ i ];
        if ( s.myFence != nullptr && s.myFence->IsValid() && s.myValue > 0 ) {
            signals[ signalCount++ ] = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,      nullptr, RhiVkBridge::GetVkSemaphore( *s.myFence ), s.myValue,
                                         RhiVkFormatMap::ToVkStageFlags2( s.myStage ), 0 };
        }
    }

    VkSubmitInfo2 submitInfo{ VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
    submitInfo.waitSemaphoreInfoCount   = waitCount;
    submitInfo.pWaitSemaphoreInfos      = waitCount > 0 ? waits : nullptr;
    submitInfo.commandBufferInfoCount   = cmdCount;
    submitInfo.pCommandBufferInfos      = cmdCount > 0 ? cmds : nullptr;
    submitInfo.signalSemaphoreInfoCount = signalCount;
    submitInfo.pSignalSemaphoreInfos    = signalCount > 0 ? signals : nullptr;

    const VkResult res = vkQueueSubmit2( impl.myQueue, 1, &submitInfo, VK_NULL_HANDLE );
    if ( res != VK_SUCCESS ) {
        UtilLogger::Error( "RHI", "vkQueueSubmit2 failed (VkResult=" + std::to_string( static_cast< int >( res ) ) + ")." );
        return false;
    }

    for ( uint32_t i = 0; i < aBatch.mySignalCount; ++i ) {
        if ( aBatch.mySignals[ i ].myFence != nullptr && aBatch.mySignals[ i ].myValue > 0 ) {
            aBatch.mySignals[ i ].myFence->NotifySubmitted( aBatch.mySignals[ i ].myValue );
        }
    }
    return true;
}

bool Rhi_Queue::Signal( Rhi_TimelineFence& aFence, uint64_t aValue ) {
    Rhi_FenceSignal sig{ &aFence, aValue, Rhi_PipelineStage::AllCommands };
    Rhi_SubmitBatch batch{};
    batch.mySignals     = &sig;
    batch.mySignalCount = 1;
    return Submit( batch );
}

bool Rhi_Queue::WaitIdle() const {
    return myStorage.IsValid() && vkQueueWaitIdle( myStorage.Get< QueueImpl >().myQueue ) == VK_SUCCESS;
}

void Rhi_Queue::SetDebugName( const char* aName ) {
    if ( !myStorage.IsValid() ) {
        return;
    }
    const QueueImpl& impl = myStorage.Get< QueueImpl >();
    RhiVkInternal::SetObjectDebugName( impl.myDevice, impl.mySetDebugName, VK_OBJECT_TYPE_QUEUE, reinterpret_cast< uint64_t >( impl.myQueue ), aName );
}

// --- Internal / Bridge ---

namespace RhiVkInternal {

Rhi_TimelineFence CreateTimelineFenceFromVk( VkDevice aDevice, uint64_t aInitialValue, PFN_vkSetDebugUtilsObjectNameEXT aSetDebugName, const char* aDebugName ) {
    Rhi_TimelineFence fence;
    if ( aDevice == VK_NULL_HANDLE ) {
        return fence;
    }

    VkSemaphoreTypeCreateInfo typeInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, nullptr, VK_SEMAPHORE_TYPE_TIMELINE, aInitialValue };
    VkSemaphoreCreateInfo     createInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &typeInfo, 0 };
    VkSemaphore               sem = VK_NULL_HANDLE;
    if ( vkCreateSemaphore( aDevice, &createInfo, nullptr, &sem ) != VK_SUCCESS ) {
        UtilLogger::Error( "RHI", "Failed to create Vulkan 1.4 timeline semaphore." );
        return fence;
    }

    fence.Storage().Emplace< TimelineFenceImpl >( TimelineFenceImpl{ aDevice, sem, aSetDebugName, aInitialValue + 1, aInitialValue } );
    fence.SetDebugName( aDebugName );
    return fence;
}

void InitQueueImpl( Rhi_Queue& aOutQueue, const QueueImpl& aData ) {
    aOutQueue.Storage().Emplace< QueueImpl >( aData );
}

}  // namespace RhiVkInternal

namespace RhiVkBridge {

VkQueue GetVkQueue( const Rhi_Queue& aQueue ) noexcept {
    return aQueue.IsValid() ? aQueue.Storage().Get< QueueImpl >().myQueue : VK_NULL_HANDLE;
}

Rhi_TimelineFence CreateTimelineFence( VkDevice aDevice, uint64_t aInitialValue, const char* aDebugName ) {
    const auto setName =
        aDevice != VK_NULL_HANDLE ? reinterpret_cast< PFN_vkSetDebugUtilsObjectNameEXT >( vkGetDeviceProcAddr( aDevice, "vkSetDebugUtilsObjectNameEXT" ) ) : nullptr;
    return RhiVkInternal::CreateTimelineFenceFromVk( aDevice, aInitialValue, setName, aDebugName );
}

VkSemaphore GetVkSemaphore( const Rhi_TimelineFence& aFence ) noexcept {
    return aFence.IsValid() ? aFence.Storage().Get< TimelineFenceImpl >().mySemaphore : VK_NULL_HANDLE;
}

}  // namespace RhiVkBridge
