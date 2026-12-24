#pragma once

#include <cstdint>

// Material path policy: Bindless by default when capable; env overrides FORCE_MATERIAL_BATCH / BINDLESS_RENDERDOC_OK.

enum class Vk_RenderMaterialPath : uint8_t {
    Batch    = 0,
    Bindless = 1,
};

struct Vk_BindlessCapabilities {
    bool myDescriptorIndexingExtension = false;
    bool myRuntimeDescriptorArray      = false;
    bool myNonUniformIndexing          = false;
};

Vk_RenderMaterialPath Vk_SelectRenderMaterialPath( const Vk_BindlessCapabilities& aCaps );
const char*           Vk_RenderMaterialPathName( Vk_RenderMaterialPath aPath );
