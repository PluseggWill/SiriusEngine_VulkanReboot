#include "../Rhi_SwapChain.h"

#include "../../Util/Util_Logger.h"
#include "Vk_FormatMap.h"
#include "Vk_NativeBridge.h"

#include <algorithm>
#include <chrono>
#include <limits>
#include <string>
#include <vector>

namespace {

using RhiVkInternal::SwapChainImpl;

static_assert( sizeof( SwapChainImpl ) <= Rhi_SwapChain::kStorageSize, "SwapChainImpl exceeds Rhi_SwapChain inline storage." );
static_assert( alignof( SwapChainImpl ) <= Rhi_SwapChain::kStorageAlign, "SwapChainImpl exceeds Rhi_SwapChain inline alignment." );

Rhi_SwapChainStatus ClassifyVkSwapResult( VkResult aResult ) noexcept {
    switch ( aResult ) {
    case VK_SUCCESS:
        return Rhi_SwapChainStatus::Ok;
    case VK_SUBOPTIMAL_KHR:
        return Rhi_SwapChainStatus::Suboptimal;
    case VK_ERROR_OUT_OF_DATE_KHR:
        return Rhi_SwapChainStatus::OutOfDate;
    case VK_ERROR_SURFACE_LOST_KHR:
        return Rhi_SwapChainStatus::SurfaceLost;
    case VK_ERROR_DEVICE_LOST:
        return Rhi_SwapChainStatus::DeviceLost;
    default:
        return Rhi_SwapChainStatus::Error;
    }
}

VkSurfaceFormatKHR ChooseSurfaceFormat( const std::vector< VkSurfaceFormatKHR >& someFormats ) noexcept {
    for ( const VkSurfaceFormatKHR& fmt : someFormats ) {
        if ( fmt.format == VK_FORMAT_B8G8R8A8_SRGB && fmt.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR ) {
            return fmt;
        }
    }
    return someFormats[ 0 ];
}

VkPresentModeKHR ChoosePresentMode( const std::vector< VkPresentModeKHR >& someModes, Rhi_PresentMode aDesired ) noexcept {
    const auto hasMode = [ & ]( VkPresentModeKHR aMode ) { return std::find( someModes.begin(), someModes.end(), aMode ) != someModes.end(); };

    const VkPresentModeKHR requested = RhiVkFormatMap::ToVkPresentMode( aDesired );
    if ( hasMode( requested ) ) {
        return requested;
    }
    // Non-FIFO fallback preference when Mailbox requested but unsupported: Immediate -> Fifo.
    if ( aDesired == Rhi_PresentMode::Mailbox && hasMode( VK_PRESENT_MODE_IMMEDIATE_KHR ) ) {
        return VK_PRESENT_MODE_IMMEDIATE_KHR;
    }
    return VK_PRESENT_MODE_FIFO_KHR;
}

VkExtent2D ChooseExtent( const VkSurfaceCapabilitiesKHR& aCaps, uint32_t aWidth, uint32_t aHeight ) noexcept {
    if ( aCaps.currentExtent.width != std::numeric_limits< uint32_t >::max() ) {
        return aCaps.currentExtent;
    }
    VkExtent2D extent{ aWidth, aHeight };
    extent.width  = std::clamp( extent.width, aCaps.minImageExtent.width, aCaps.maxImageExtent.width );
    extent.height = std::clamp( extent.height, aCaps.minImageExtent.height, aCaps.maxImageExtent.height );
    return extent;
}

bool ChooseCompositeAlpha( const VkSurfaceCapabilitiesKHR& aCaps, VkCompositeAlphaFlagBitsKHR& aOut ) noexcept {
    static constexpr VkCompositeAlphaFlagBitsKHR kOrder[] = {
        VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
        VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
        VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
    };
    for ( const VkCompositeAlphaFlagBitsKHR mode : kOrder ) {
        if ( ( aCaps.supportedCompositeAlpha & mode ) != 0 ) {
            aOut = mode;
            return true;
        }
    }
    return false;
}

void DestroyImageViews( SwapChainImpl& aImpl ) {
    for ( VkImageView view : aImpl.myImageViews ) {
        if ( view != VK_NULL_HANDLE ) {
            vkDestroyImageView( aImpl.myDevice, view, nullptr );
        }
    }
    aImpl.myImageViews.clear();
    aImpl.myImages.clear();
}

void DestroyBinarySemaphores( SwapChainImpl& aImpl ) {
    for ( VkSemaphore sem : aImpl.myAcquireSemaphores ) {
        if ( sem != VK_NULL_HANDLE ) {
            vkDestroySemaphore( aImpl.myDevice, sem, nullptr );
        }
    }
    for ( VkSemaphore sem : aImpl.myRenderFinishedSemaphores ) {
        if ( sem != VK_NULL_HANDLE ) {
            vkDestroySemaphore( aImpl.myDevice, sem, nullptr );
        }
    }
    aImpl.myAcquireSemaphores.clear();
    aImpl.myRenderFinishedSemaphores.clear();
}

bool CreateBinarySemaphores( SwapChainImpl& aImpl ) {
    DestroyBinarySemaphores( aImpl );
    VkSemaphoreCreateInfo semInfo{};
    semInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    const uint32_t acquireCount = std::max( aImpl.myFramesInFlight, 2u );
    const uint32_t renderCount  = static_cast< uint32_t >( aImpl.myImages.size() );

    aImpl.myAcquireSemaphores.resize( acquireCount, VK_NULL_HANDLE );
    aImpl.myRenderFinishedSemaphores.resize( renderCount, VK_NULL_HANDLE );

    for ( uint32_t i = 0; i < acquireCount; ++i ) {
        if ( vkCreateSemaphore( aImpl.myDevice, &semInfo, nullptr, &aImpl.myAcquireSemaphores[ i ] ) != VK_SUCCESS ) {
            DestroyBinarySemaphores( aImpl );
            return false;
        }
    }
    for ( uint32_t i = 0; i < renderCount; ++i ) {
        if ( vkCreateSemaphore( aImpl.myDevice, &semInfo, nullptr, &aImpl.myRenderFinishedSemaphores[ i ] ) != VK_SUCCESS ) {
            DestroyBinarySemaphores( aImpl );
            return false;
        }
    }
    return true;
}

bool BuildSwapchainResources( SwapChainImpl& aImpl, uint32_t aWidth, uint32_t aHeight, Rhi_PresentMode aDesiredPresentMode, bool aAllowTransferSrc ) {
    if ( aImpl.myDevice == VK_NULL_HANDLE || aImpl.myPhysicalDevice == VK_NULL_HANDLE || aImpl.mySurface == VK_NULL_HANDLE ) {
        return false;
    }

    VkSurfaceCapabilitiesKHR caps{};
    if ( vkGetPhysicalDeviceSurfaceCapabilitiesKHR( aImpl.myPhysicalDevice, aImpl.mySurface, &caps ) != VK_SUCCESS ) {
        UtilLogger::Error( "RHI", "vkGetPhysicalDeviceSurfaceCapabilitiesKHR failed." );
        return false;
    }

    uint32_t formatCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR( aImpl.myPhysicalDevice, aImpl.mySurface, &formatCount, nullptr );
    if ( formatCount == 0 ) {
        UtilLogger::Error( "RHI", "Surface reports zero swapchain formats." );
        return false;
    }
    std::vector< VkSurfaceFormatKHR > formats( formatCount );
    vkGetPhysicalDeviceSurfaceFormatsKHR( aImpl.myPhysicalDevice, aImpl.mySurface, &formatCount, formats.data() );

    uint32_t modeCount = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR( aImpl.myPhysicalDevice, aImpl.mySurface, &modeCount, nullptr );
    if ( modeCount == 0 ) {
        UtilLogger::Error( "RHI", "Surface reports zero present modes." );
        return false;
    }
    std::vector< VkPresentModeKHR > presentModes( modeCount );
    vkGetPhysicalDeviceSurfacePresentModesKHR( aImpl.myPhysicalDevice, aImpl.mySurface, &modeCount, presentModes.data() );

    const VkSurfaceFormatKHR surfaceFormat = ChooseSurfaceFormat( formats );
    const VkPresentModeKHR   presentMode   = ChoosePresentMode( presentModes, aDesiredPresentMode );
    const VkExtent2D         extent        = ChooseExtent( caps, aWidth, aHeight );
    if ( extent.width == 0 || extent.height == 0 ) {
        return false;
    }

    VkCompositeAlphaFlagBitsKHR compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if ( !ChooseCompositeAlpha( caps, compositeAlpha ) ) {
        UtilLogger::Error( "RHI", "Surface exposes no supported composite alpha mode." );
        return false;
    }

    uint32_t imageCount = std::max( caps.minImageCount, std::max( aImpl.myPreferredImageCount, aImpl.myMinImageCountFloor ) );
    if ( caps.maxImageCount > 0 && imageCount > caps.maxImageCount ) {
        imageCount = caps.maxImageCount;
    }
    if ( imageCount < aImpl.myMinImageCountFloor ) {
        UtilLogger::Error( "RHI", "Swapchain image count below required floor." );
        return false;
    }

    VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if ( aAllowTransferSrc ) {
        if ( ( caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT ) == 0 ) {
            UtilLogger::Error( "RHI", "Surface does not support VK_IMAGE_USAGE_TRANSFER_SRC_BIT for readback capture." );
            return false;
        }
        usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    }

    const uint32_t           queueFamilyIndices[] = { aImpl.myGraphicsFamily, aImpl.myPresentFamily };
    const VkSwapchainKHR     oldSwapchain         = aImpl.mySwapchain;
    VkSwapchainCreateInfoKHR createInfo{};
    createInfo.sType            = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    createInfo.surface          = aImpl.mySurface;
    createInfo.minImageCount    = imageCount;
    createInfo.imageFormat      = surfaceFormat.format;
    createInfo.imageColorSpace  = surfaceFormat.colorSpace;
    createInfo.imageExtent      = extent;
    createInfo.imageArrayLayers = 1;
    createInfo.imageUsage       = usage;
    if ( aImpl.myGraphicsFamily != aImpl.myPresentFamily ) {
        createInfo.imageSharingMode      = VK_SHARING_MODE_CONCURRENT;
        createInfo.queueFamilyIndexCount = 2;
        createInfo.pQueueFamilyIndices   = queueFamilyIndices;
    }
    else {
        createInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    }
    createInfo.preTransform   = caps.currentTransform;
    createInfo.compositeAlpha = compositeAlpha;
    createInfo.presentMode    = presentMode;
    createInfo.clipped        = VK_TRUE;
    createInfo.oldSwapchain   = oldSwapchain;

    VkSwapchainKHR newSwapchain = VK_NULL_HANDLE;
    if ( vkCreateSwapchainKHR( aImpl.myDevice, &createInfo, nullptr, &newSwapchain ) != VK_SUCCESS ) {
        // Per Vulkan spec, passing oldSwapchain retires it even when vkCreateSwapchainKHR fails.
        if ( oldSwapchain != VK_NULL_HANDLE ) {
            DestroyImageViews( aImpl );
            vkDestroySwapchainKHR( aImpl.myDevice, oldSwapchain, nullptr );
            aImpl.mySwapchain = VK_NULL_HANDLE;
        }
        UtilLogger::Error( "RHI", "vkCreateSwapchainKHR failed." );
        return false;
    }

    DestroyImageViews( aImpl );
    if ( oldSwapchain != VK_NULL_HANDLE ) {
        vkDestroySwapchainKHR( aImpl.myDevice, oldSwapchain, nullptr );
    }

    aImpl.mySwapchain        = newSwapchain;
    aImpl.myFormat           = surfaceFormat.format;
    aImpl.myColorSpace       = surfaceFormat.colorSpace;
    aImpl.myExtent           = extent;
    aImpl.myPresentMode      = RhiVkFormatMap::FromVkPresentMode( presentMode );
    aImpl.myAllowTransferSrc = aAllowTransferSrc;

    uint32_t actualImageCount = 0;
    vkGetSwapchainImagesKHR( aImpl.myDevice, newSwapchain, &actualImageCount, nullptr );
    aImpl.myImages.resize( actualImageCount );
    vkGetSwapchainImagesKHR( aImpl.myDevice, newSwapchain, &actualImageCount, aImpl.myImages.data() );

    aImpl.myImageViews.resize( actualImageCount, VK_NULL_HANDLE );
    for ( uint32_t i = 0; i < actualImageCount; ++i ) {
        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType                           = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image                           = aImpl.myImages[ i ];
        viewInfo.viewType                        = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format                          = surfaceFormat.format;
        viewInfo.subresourceRange.aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT;
        viewInfo.subresourceRange.baseMipLevel   = 0;
        viewInfo.subresourceRange.levelCount     = 1;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount     = 1;
        if ( vkCreateImageView( aImpl.myDevice, &viewInfo, nullptr, &aImpl.myImageViews[ i ] ) != VK_SUCCESS ) {
            DestroyImageViews( aImpl );
            vkDestroySwapchainKHR( aImpl.myDevice, aImpl.mySwapchain, nullptr );
            aImpl.mySwapchain = VK_NULL_HANDLE;
            return false;
        }
    }

    if ( !CreateBinarySemaphores( aImpl ) ) {
        DestroyImageViews( aImpl );
        vkDestroySwapchainKHR( aImpl.myDevice, aImpl.mySwapchain, nullptr );
        aImpl.mySwapchain = VK_NULL_HANDLE;
        return false;
    }

    return true;
}

const std::vector< VkImage >     kEmptyImages;
const std::vector< VkImageView > kEmptyViews;

}  // namespace

Rhi_SwapChain::~Rhi_SwapChain() {
    Shutdown();
}

Rhi_SwapChain::Rhi_SwapChain( Rhi_SwapChain&& aOther ) noexcept {
    myStorage.MoveFrom< SwapChainImpl >( aOther.myStorage );
}

Rhi_SwapChain& Rhi_SwapChain::operator=( Rhi_SwapChain&& aOther ) noexcept {
    if ( this != &aOther ) {
        Shutdown();
        myStorage.MoveFrom< SwapChainImpl >( aOther.myStorage );
    }
    return *this;
}

void Rhi_SwapChain::Shutdown() {
    if ( !myStorage.IsValid() ) {
        return;
    }
    SwapChainImpl& impl = myStorage.Get< SwapChainImpl >();
    if ( impl.myDevice != VK_NULL_HANDLE ) {
        DestroyBinarySemaphores( impl );
        DestroyImageViews( impl );
        if ( impl.mySwapchain != VK_NULL_HANDLE ) {
            vkDestroySwapchainKHR( impl.myDevice, impl.mySwapchain, nullptr );
            impl.mySwapchain = VK_NULL_HANDLE;
        }
    }
    myStorage.Destroy< SwapChainImpl >();
}

bool Rhi_SwapChain::Resize( uint32_t aWidth, uint32_t aHeight, Rhi_PresentMode aPresentMode, bool aAllowTransferSrc ) {
    if ( !myStorage.IsValid() ) {
        return false;
    }
    return BuildSwapchainResources( myStorage.Get< SwapChainImpl >(), aWidth, aHeight, aPresentMode, aAllowTransferSrc );
}

void Rhi_SwapChain::SetNativeSurface( void* aNativeSurface ) {
    if ( !myStorage.IsValid() ) {
        return;
    }
    SwapChainImpl& impl = myStorage.Get< SwapChainImpl >();
    // Old swapchain belonged to the lost surface and cannot be reused as oldSwapchain on a new surface.
    if ( impl.myDevice != VK_NULL_HANDLE ) {
        DestroyImageViews( impl );
        if ( impl.mySwapchain != VK_NULL_HANDLE ) {
            vkDestroySwapchainKHR( impl.myDevice, impl.mySwapchain, nullptr );
            impl.mySwapchain = VK_NULL_HANDLE;
        }
    }
    impl.mySurface = reinterpret_cast< VkSurfaceKHR >( aNativeSurface );
}

Rhi_SwapChainAcquireResult Rhi_SwapChain::AcquireNextImage( uint32_t aFrameSlot, uint64_t aTimeoutNs ) {
    Rhi_SwapChainAcquireResult out{};
    if ( !myStorage.IsValid() ) {
        return out;
    }
    SwapChainImpl& impl = myStorage.Get< SwapChainImpl >();
    if ( impl.mySwapchain == VK_NULL_HANDLE || impl.myAcquireSemaphores.empty() ) {
        return out;
    }
    const VkSemaphore acquireSem = impl.myAcquireSemaphores[ aFrameSlot % impl.myAcquireSemaphores.size() ];
    const VkResult    res        = vkAcquireNextImageKHR( impl.myDevice, impl.mySwapchain, aTimeoutNs, acquireSem, VK_NULL_HANDLE, &out.myImageIndex );
    out.myStatus                 = ClassifyVkSwapResult( res );
    return out;
}

Rhi_SwapChainStatus Rhi_SwapChain::Present( uint32_t aImageIndex, float* aOutPresentWaitMs ) {
    if ( aOutPresentWaitMs != nullptr ) {
        *aOutPresentWaitMs = 0.0f;
    }
    if ( !myStorage.IsValid() ) {
        return Rhi_SwapChainStatus::Error;
    }
    const SwapChainImpl& impl = myStorage.Get< SwapChainImpl >();
    if ( impl.mySwapchain == VK_NULL_HANDLE || impl.myPresentQueue == VK_NULL_HANDLE || aImageIndex >= impl.myRenderFinishedSemaphores.size() ) {
        return Rhi_SwapChainStatus::Error;
    }

    const VkSemaphore waitSem = impl.myRenderFinishedSemaphores[ aImageIndex ];
    VkPresentInfoKHR  presentInfo{};
    presentInfo.sType              = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    presentInfo.waitSemaphoreCount = 1;
    presentInfo.pWaitSemaphores    = &waitSem;
    presentInfo.swapchainCount     = 1;
    presentInfo.pSwapchains        = &impl.mySwapchain;
    presentInfo.pImageIndices      = &aImageIndex;

    const auto     start = std::chrono::high_resolution_clock::now();
    const VkResult res   = vkQueuePresentKHR( impl.myPresentQueue, &presentInfo );
    if ( aOutPresentWaitMs != nullptr ) {
        *aOutPresentWaitMs = std::chrono::duration< float, std::milli >( std::chrono::high_resolution_clock::now() - start ).count();
    }
    return ClassifyVkSwapResult( res );
}

Rhi_Extent2D Rhi_SwapChain::GetExtent() const {
    if ( !myStorage.IsValid() ) {
        return {};
    }
    const VkExtent2D e = myStorage.Get< SwapChainImpl >().myExtent;
    return { e.width, e.height };
}

Rhi_Format Rhi_SwapChain::GetFormat() const {
    return myStorage.IsValid() ? RhiVkFormatMap::FromVkFormat( myStorage.Get< SwapChainImpl >().myFormat ) : Rhi_Format::Undefined;
}

uint32_t Rhi_SwapChain::GetImageCount() const {
    return myStorage.IsValid() ? static_cast< uint32_t >( myStorage.Get< SwapChainImpl >().myImages.size() ) : 0;
}

Rhi_PresentMode Rhi_SwapChain::GetPresentMode() const {
    return myStorage.IsValid() ? myStorage.Get< SwapChainImpl >().myPresentMode : Rhi_PresentMode::Fifo;
}

void Rhi_SwapChain::SetDebugName( const char* aName ) {
    if ( !myStorage.IsValid() ) {
        return;
    }
    const SwapChainImpl& impl = myStorage.Get< SwapChainImpl >();
    RhiVkInternal::SetObjectDebugName( impl.myDevice, impl.mySetDebugName, VK_OBJECT_TYPE_SWAPCHAIN_KHR, reinterpret_cast< uint64_t >( impl.mySwapchain ), aName );
}

namespace RhiVkInternal {

Rhi_SwapChain CreateSwapChainFromVk( const DeviceImpl& aDevice, const Rhi_SwapChainDesc& aDesc ) {
    Rhi_SwapChain swapChain;
    if ( aDevice.myDevice == VK_NULL_HANDLE || aDevice.myPhysicalDevice == VK_NULL_HANDLE || aDesc.myNativeSurface == nullptr ) {
        return swapChain;
    }

    SwapChainImpl& impl        = swapChain.Storage().Emplace< SwapChainImpl >();
    impl.myDevice              = aDevice.myDevice;
    impl.myPhysicalDevice      = aDevice.myPhysicalDevice;
    impl.mySurface             = reinterpret_cast< VkSurfaceKHR >( aDesc.myNativeSurface );
    impl.myPresentQueue        = aDevice.myPresentQueue != VK_NULL_HANDLE ? aDevice.myPresentQueue : RhiVkBridge::GetVkQueue( aDevice.myQueues[ 0 ] );
    impl.mySetDebugName        = aDevice.mySetDebugName;
    impl.myGraphicsFamily      = aDevice.myQueues[ static_cast< size_t >( Rhi_QueueType::Graphics ) ].GetFamilyIndex();
    impl.myPresentFamily       = aDevice.myPresentFamily;
    impl.myPreferredImageCount = std::max( aDesc.myPreferredImageCount, 2u );
    impl.myMinImageCountFloor  = std::max( aDesc.myMinImageCountFloor, 1u );
    impl.myFramesInFlight      = std::max( aDesc.myFramesInFlight, 1u );

    if ( !BuildSwapchainResources( impl, aDesc.myWidth, aDesc.myHeight, aDesc.myPresentMode, aDesc.myAllowTransferSrc ) ) {
        swapChain.Shutdown();
        return swapChain;
    }

    if ( aDesc.myDebugName != nullptr ) {
        swapChain.SetDebugName( aDesc.myDebugName );
    }
    return swapChain;
}

}  // namespace RhiVkInternal

namespace RhiVkBridge {

VkSwapchainKHR GetVkSwapchain( const Rhi_SwapChain& aSwapChain ) noexcept {
    return aSwapChain.IsValid() ? aSwapChain.Storage().Get< SwapChainImpl >().mySwapchain : VK_NULL_HANDLE;
}

const std::vector< VkImage >& GetSwapchainImages( const Rhi_SwapChain& aSwapChain ) noexcept {
    return aSwapChain.IsValid() ? aSwapChain.Storage().Get< SwapChainImpl >().myImages : kEmptyImages;
}

const std::vector< VkImageView >& GetSwapchainImageViews( const Rhi_SwapChain& aSwapChain ) noexcept {
    return aSwapChain.IsValid() ? aSwapChain.Storage().Get< SwapChainImpl >().myImageViews : kEmptyViews;
}

VkFormat GetSwapchainVkFormat( const Rhi_SwapChain& aSwapChain ) noexcept {
    return aSwapChain.IsValid() ? aSwapChain.Storage().Get< SwapChainImpl >().myFormat : VK_FORMAT_UNDEFINED;
}

VkExtent2D GetSwapchainVkExtent( const Rhi_SwapChain& aSwapChain ) noexcept {
    return aSwapChain.IsValid() ? aSwapChain.Storage().Get< SwapChainImpl >().myExtent : VkExtent2D{ 0, 0 };
}

VkSemaphore GetAcquireSemaphore( const Rhi_SwapChain& aSwapChain, uint32_t aFrameSlot ) noexcept {
    if ( !aSwapChain.IsValid() ) {
        return VK_NULL_HANDLE;
    }
    const auto& sems = aSwapChain.Storage().Get< SwapChainImpl >().myAcquireSemaphores;
    return sems.empty() ? VK_NULL_HANDLE : sems[ aFrameSlot % sems.size() ];
}

VkSemaphore GetRenderFinishedSemaphore( const Rhi_SwapChain& aSwapChain, uint32_t aImageIndex ) noexcept {
    if ( !aSwapChain.IsValid() ) {
        return VK_NULL_HANDLE;
    }
    const auto& sems = aSwapChain.Storage().Get< SwapChainImpl >().myRenderFinishedSemaphores;
    return aImageIndex < sems.size() ? sems[ aImageIndex ] : VK_NULL_HANDLE;
}

}  // namespace RhiVkBridge
