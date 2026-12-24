#pragma once

// Convenience include for the complete backend-agnostic rendering API.
//
// New code normally starts here. The individual headers remain available when a
// public header needs a smaller dependency surface:
//   Rhi_Storage.h     Fast-PImpl fixed inline storage template
//   Rhi_Types.h       RHI v2 enums, bitmasks, subresource ranges, and value types
//   Rhi_Instance.h    GPU API instance and adapter discovery
//   Rhi_Device.h      Fast-PImpl logical device + transitional legacy factories
//   Rhi_Queue.h       multi-queue submission and unified timeline fence
//   Rhi_SwapChain.h   WSI swapchain and internal binary semaphores
//   Rhi_Query.h       timestamp / pipeline-statistics query pools
//   Rhi_Handles.h     transitional legacy opaque ids (retired in Phase E)
//   Rhi_Enums.h       backend-neutral formats, usage flags, stages, and layouts
//   Rhi_CommandList.h transitional command recording (replaced in Phase C)

#include "Rhi_CommandList.h"
#include "Rhi_Device.h"
#include "Rhi_Enums.h"
#include "Rhi_Handles.h"
#include "Rhi_Instance.h"
#include "Rhi_Query.h"
#include "Rhi_Queue.h"
#include "Rhi_Storage.h"
#include "Rhi_SwapChain.h"
#include "Rhi_Types.h"
