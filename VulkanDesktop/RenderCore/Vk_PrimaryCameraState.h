#pragma once

#include <glm/glm.hpp>

// Primary-view matrices consumed by RenderCore passes (App owns Gfx_RenderCamera; sync each frame).
// Lens fields (near/far/fov/aspect) are the CSM split source of truth — prefer these over
// Gfx_ExtractPerspectiveLensFromProj (easy to swap OpenGL near/far formulas; caused empty cascades).
struct Vk_PrimaryCameraState {
    glm::mat4 myView{ 1.0f };
    glm::mat4 myProj{ 1.0f };
    glm::vec3 myEye{ 0.0f };
    float     myNear   = 0.1f;
    float     myFar    = 256.0f;
    float     myFov    = 70.0f;  // degrees
    float     myAspect = 16.0f / 9.0f;
};
