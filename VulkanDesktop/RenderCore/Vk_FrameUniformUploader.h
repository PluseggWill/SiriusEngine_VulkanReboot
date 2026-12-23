#pragma once

#include "../Gfx/Lighting/Gfx_LightingMath.h"

#include <cstdint>

class Vk_Renderer;
struct Vk_ActiveRenderView;

// Per-frame UBO upload (phase-2 #7): camera in PrepareFrameCpu, env in DrawFrameGpu.

class Vk_FrameUniformUploader {

public:
    static void UpdateForView( const Vk_Renderer& aCore, uint32_t aCurrentFrame, uint32_t aViewIndex, const Vk_ActiveRenderView& aView );

    static void UpdateEnvironment( const Vk_Renderer& aCore, uint32_t aCurrentFrame );

    static Gfx_LightingMath::Gfx_CsmParams BuildCsmParams( const Vk_Renderer& aCore );
    static void                            UpdateLightingGlobals( const Vk_Renderer& aCore, uint32_t aCurrentFrame, const Gfx_LightingMath::Gfx_CsmSetup& aCsmSetup );

    static void UpdateLightingGlobalsFromScene( const Vk_Renderer& aCore, uint32_t aCurrentFrame );
};
