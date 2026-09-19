#include "Vk_FrameCmd.h"

#include "Vk_Renderer.h"
#include "Vk_RhiBackend.h"

namespace Vk_FrameCmd {

Scope::Scope( Vk_Renderer& aCore, VkCommandBuffer aCommandBuffer ) {
    if ( !aCore.myGfxRhiDevice || aCommandBuffer == VK_NULL_HANDLE ) {
        return;
    }
    myCmd = Rhi::DeviceCreateCommandList( aCore.myGfxRhiDevice );
    RhiVulkan::CommandListBindVk( myCmd, aCommandBuffer );
}

Scope::~Scope() {
    if ( myCmd ) {
        Rhi::CommandListDestroy( myCmd );
    }
}

Scope::Scope( Scope&& aOther ) noexcept : myCmd( std::move( aOther.myCmd ) ) {}

Scope& Scope::operator=( Scope&& aOther ) noexcept {
    if ( this != &aOther ) {
        if ( myCmd ) {
            Rhi::CommandListDestroy( myCmd );
        }
        myCmd = std::move( aOther.myCmd );
    }
    return *this;
}

}  // namespace Vk_FrameCmd
