#pragma once

// Convenience include for the complete backend-agnostic rendering API.
//
// New code normally starts here. The individual headers remain available when a
// public header needs a smaller dependency surface:
//   Rhi_Handles.h     opaque ids and move-only device/command-list wrappers
//   Rhi_Enums.h       backend-neutral formats, usage flags, stages, and layouts
//   Rhi_Device.h      resource creation, descriptors, pipelines, and destruction
//   Rhi_CommandList.h command recording only; it never allocates GPU resources

#include "Rhi_CommandList.h"
#include "Rhi_Device.h"
#include "Rhi_Enums.h"
#include "Rhi_Handles.h"
