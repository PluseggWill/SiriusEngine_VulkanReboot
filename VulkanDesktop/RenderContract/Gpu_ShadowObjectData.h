#pragma once

#include <glm/glm.hpp>

struct Gpu_ShadowObjectData {
    alignas( 16 ) glm::mat4 myModel{ 1.0f };
};

static_assert( sizeof( Gpu_ShadowObjectData ) == 64, "Gpu_ShadowObjectData must be std430-compatible (64 bytes)" );
