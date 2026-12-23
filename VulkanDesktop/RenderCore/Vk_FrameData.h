#pragma once
#include <array>

#include "../Gfx/Gfx_RenderView.h"
#include "Vk_DataStruct.h"
#include "Vk_Types.h"

// Per in-flight frame (MAX_FRAMES_IN_FLIGHT): sync objects, command buffer, camera UBO, descriptor set.
struct Vk_FrameData {
    VkSemaphore myPresentSemaphore;  // signaled when swapchain image is ready
    VkSemaphore myRenderSemaphore;   // signaled when GPU finishes this frame's cmd buffer
    VkFence     myRenderFence;

    // Value signaled on the graphics timeline by this frame submission.
    // Zero means the compatibility path is active or the slot has not submitted.
    uint64_t myGraphicsSubmitValue = 0;

    Vk_DeletionQueue myFrameDeletionQueue;

    VkCommandBuffer myCommandBuffer;

    Vk_AllocatedBuffer                                myCameraBuffer;         // sizeof(Gpu_CameraData) * kGfxMaxRenderViews, one slab per frame
    std::array< VkDescriptorSet, kGfxMaxRenderViews > myGlobalDescriptors{};  // set 0 (Frame): camera + env + lighting/IBL/shadow

    // Per-frame instance ring UBO (Gpu_ObjectData slices); persistently CPU-mapped for FillInstanceSlab.
    Vk_AllocatedBuffer myObjectBuffer;
    void*              myInstanceSlabMapped = nullptr;
    VkDescriptorSet    myObjectDescriptor;  // set 2 | UNIFORM_BUFFER_DYNAMIC | instance slab

    // SIG-P1: dense shadow object table SSBO, indexed by firstInstance/gl_InstanceIndex.
    Vk_AllocatedBuffer myShadowObjectBuffer;
    void*              myShadowObjectMapped = nullptr;

    // SIG-P3: CPU-built shadow indexed-indirect commands, grouped by mesh buffers.
    Vk_AllocatedBuffer myShadowIndirectBuffer;
    void*              myShadowIndirectMapped = nullptr;

    // M2 prep §A: CPU-filled VkDrawIndexedIndirectCommand[] + Gpu_DrawTemplate[] (GPU cull will consume same layout).
    // Partitioned per view via myDrawBufferBaseIndex in Gfx_FrameRenderPacket (see Vk_FrameDrawPrep).
    Vk_AllocatedBuffer myDrawIndirectBuffer;
    void*              myDrawIndirectMapped = nullptr;
    Vk_AllocatedBuffer myDrawTemplateBuffer;
    void*              myDrawTemplateMapped = nullptr;

    // P3: per SoA slot Gpu_EntityRecord[] (scene-wide; filled before multi-view draw prep).
    Vk_AllocatedBuffer myEntityRecordBuffer;
    void*              myEntityRecordMapped = nullptr;

    // P3: compute cull output — slot-indexed indirect + visible counter (partitioned per view).
    Vk_AllocatedBuffer myGpuCullIndirectBuffer;
    void*              myGpuCullIndirectMapped = nullptr;
    Vk_AllocatedBuffer myGpuCullVisibleCountBuffer;  // GPU-only atomic visible count (reset via vkCmdFillBuffer)
};
