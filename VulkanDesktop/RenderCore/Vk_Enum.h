#pragma once

#include "Vk_DescriptorPolicy.h"

// Set indices - VkDescriptorPolicy::kSet*; VkPipelineLayout pSetLayouts order: 0 frame, 1 material, 2 object.
enum eDescriptorSet : uint32_t {
    eVk_SetFrame    = VkDescriptorPolicy::kSetFrame,
    eVk_SetMaterial = VkDescriptorPolicy::kSetMaterial,
    eVk_SetObject   = VkDescriptorPolicy::kSetObject,
};

// Set 0 (Frame) - TriangleVertex.vert set 0; TriangleFrag_Lit.frag env only (no albedo).
enum eDescriptorBinding {
    eVk_CameraBinding          = 0,  // VERTEX | FRAGMENT | Gpu_CameraData (view, proj; frag uses view for CSM forward)
    eVk_EnvBinding             = 1,  // FRAGMENT | Gpu_EnvironmentData (myFogDistance: xyz lighting, w debug view)
    eVk_LightingGlobalsBinding = 2,  // FRAGMENT | Gpu_LightingGlobals (CSM matrices + IBL/SSR flags)

    eVk_ShadowMapBinding     = 3,  // FRAGMENT | sampler2DArrayShadow (CSM layers; compare sampler)
    eVk_IrradianceMapBinding = 4,  // FRAGMENT | samplerCube irradiance
    eVk_PrefilterMapBinding  = 5,  // FRAGMENT | samplerCube prefiltered specular
    eVk_BrdfLutBinding       = 6,  // FRAGMENT | sampler2D BRDF LUT
    eVk_SkyMapBinding        = 7,  // FRAGMENT | samplerCube sky background
    eVk_AoMapBinding         = 8,  // FRAGMENT | sampler2D AO (forward path — 1×1 white fallback)

    eVk_FrameBindingCount = 9,
};

// Set 1 (Material) - TriangleFrag_Lit.frag set 1; bound once per material batch.
enum eVk_MaterialBinding : uint32_t {
    eVk_MaterialTextureBinding = 0,  // FRAGMENT | combined image sampler (albedo)
    eVk_MaterialAlphaBinding   = 1,  // FRAGMENT | Gpu_MaterialParams (alpha)
};

// Set 1 (Bindless) - TriangleFrag_Lit_Bindless.frag; one set per pass.
enum eVk_BindlessMaterialBinding : uint32_t {
    eVk_BindlessTextureArrayBinding  = 0,  // FRAGMENT | sampler2D[]
    eVk_BindlessMaterialTableBinding = 1,  // FRAGMENT | SSBO Gpu_MaterialTableEntry[]
};

// Set 2 (Object) - TriangleVertex.vert binding 0; UNIFORM_BUFFER_DYNAMIC + dynamicOffset per draw.
enum eVk_ObjectBinding : uint32_t {
    eVk_ObjectModelBinding = 0,  // VERTEX | Gpu_ObjectData
};
