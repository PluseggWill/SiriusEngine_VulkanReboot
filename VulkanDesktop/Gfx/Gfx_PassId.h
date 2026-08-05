#pragma once

#include <cstdint>

// Logical pass ids for HybridDeferred frame planning / Gfx_RenderPipeline (no Vulkan).
// Ordinal values are consumed by RenderCore's hybrid frame executor.
enum class Gfx_PassId : uint8_t { Shadow = 0, GBuffer, ClusterBuild, DepthPyramid, SSR, SSAO, DdgiProbeUpdate, ShadowAoSoft, DeferredTransparent, Post, Count };
