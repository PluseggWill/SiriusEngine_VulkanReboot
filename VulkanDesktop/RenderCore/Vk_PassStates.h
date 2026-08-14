#pragma once

#include "Vk_AoPass.h"
#include "Vk_ClusterBuildPass.h"
#include "Vk_DeferredLightingPass.h"
#include "Vk_DepthPyramidPass.h"
#include "Vk_GBufferPass.h"
#include "Vk_GpuCull.h"
#include "Vk_IblResources.h"
#include "Vk_PostProcessPass.h"
#include "Vk_ShadowAoSoftPass.h"
#include "Vk_ShadowMapPass.h"
#include "Vk_SsrPass.h"

struct Vk_PassStates {
    Vk_GBufferState          myGBufferState{};
    Vk_ClusterBuildState     myClusterBuildState{};
    Vk_DeferredLightingState myDeferredLightingState{};
    Vk_DepthPyramidState     myDepthPyramidState{};
    Vk_AoState               myAoState{};
    Vk_SsrState              mySsrState{};
    Vk_ShadowAoSoftState     myShadowAoSoftState{};
    Vk_PostProcessState      myPostProcessState{};
    Vk_IblResourcesState     myIblResourcesState{};
    Vk_ShadowMapState        myShadowMapState{};
    Vk_GpuCullState          myGpuCullState{};
};
