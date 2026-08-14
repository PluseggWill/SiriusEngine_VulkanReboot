#pragma once

#include "../Gfx/Shadow/Gfx_ShadowMapPass.h"

#include "../Gfx/Lighting/Gfx_LightingMath.h"

#include "Vk_Types.h"

#include <glm/glm.hpp>

class Vk_Renderer;
struct Gfx_PassDrawPacket;

struct Vk_ShadowMapState {
    Gfx_ShadowMapPass::PassState myGfx{};
    bool                         myInitialized = false;

    Gfx_LightingMath::Gfx_CsmSetup myCsmSetup{};
    uint32_t                       myMapSizeActual = Gfx_ShadowMapPass::kMapSizePreferred;

    // Tracked for explicit barriers (render pass initialLayout is ATTACHMENT_OPTIMAL).
    VkImageLayout myDepthLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    glm::mat4 myLightViewProj{ 1.0f };
    float     myDepthBiasConstant = 0.0f;
    float     myDepthBiasSlope    = 0.0f;
};

namespace Vk_ShadowMapPass {

void Init( Vk_Renderer& aCore );
void Destroy( Vk_Renderer& aCore );

// Ensures shadow depth is shader-readable before DeferredLighting (separate render pass from hybrid resolve).
void CmdBarrierForDeferredRead( Vk_Renderer& aCore, VkCommandBuffer aCommandBuffer );

void RecordDraw( Vk_Renderer& aCore, VkCommandBuffer aCommandBuffer, const Gfx_PassDrawPacket& aCasterPass, bool aEmitDebugLabels );

}  // namespace Vk_ShadowMapPass
