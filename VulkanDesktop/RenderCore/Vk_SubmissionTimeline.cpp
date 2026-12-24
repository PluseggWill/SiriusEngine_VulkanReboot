#include "Vk_SubmissionTimeline.h"

#include "../Rhi/Vulkan/Vk_NativeBridge.h"

#include <stdexcept>

void Vk_SubmissionTimeline::Init( const Rhi_Device& aDevice, const char* aDebugName ) {
    Shutdown();
    myFence = aDevice.CreateTimelineFence( 0, aDebugName );
    if ( !myFence.IsValid() ) {
        throw std::runtime_error( "Vk_SubmissionTimeline: failed to create Rhi_TimelineFence" );
    }
}

void Vk_SubmissionTimeline::Init( VkDevice aDevice, bool /*aTimelineSupported*/ ) {
    Shutdown();
    if ( aDevice == VK_NULL_HANDLE ) {
        return;
    }
    myFence = RhiVkBridge::CreateTimelineFence( aDevice, 0, "Timeline.Upload" );
    if ( !myFence.IsValid() ) {
        throw std::runtime_error( "Vk_SubmissionTimeline: failed to create Rhi_TimelineFence" );
    }
}

void Vk_SubmissionTimeline::Shutdown() {
    myRetired.Flush();
    myFence.Shutdown();
}

VkSemaphore Vk_SubmissionTimeline::Semaphore() const {
    return RhiVkBridge::GetVkSemaphore( myFence );
}
