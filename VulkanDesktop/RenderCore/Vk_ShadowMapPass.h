#pragma once

#include "../Gfx/Lighting/Gfx_LightingMath.h"
#include "../Gfx/Shadow/Gfx_ShadowMapPass.h"

#include "Vk_Types.h"

#include <glm/glm.hpp>

class Vk_Renderer;
struct Gfx_PassDrawPacket;

struct Vk_ShadowMapState {
    Gfx_ShadowMapPass::PassState myGfx{};
    bool                         myInitialized = false;

    glm::mat4                                 myLightViewProj{ 1.0f };
    float                                     myDepthBiasConstant = 0.0f;
    float                                     myDepthBiasSlope    = 0.0f;
    Gfx_LightingMath::Gfx_CascadedShadowSetup myCascadeSetup{};
};

namespace Vk_ShadowMapPass {

void Init( Vk_Renderer& aCore );
void Destroy( Vk_Renderer& aCore );

// Ensures shadow depth is shader-readable before DeferredLighting (separate render pass from hybrid resolve).
void CmdBarrierForDeferredRead( Vk_Renderer& aCore, VkCommandBuffer aCommandBuffer );

void RecordDraw( Vk_Renderer& aCore, VkCommandBuffer aCommandBuffer, const Gfx_PassDrawPacket& aCasterPass, bool aEmitDebugLabels );

}  // namespace Vk_ShadowMapPass
