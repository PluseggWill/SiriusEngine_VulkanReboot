#pragma once

#include "../Rhi/Rhi_Device.h"
#include "../Rhi/Rhi_Handles.h"

#include <vulkan/vulkan.h>

// Module: Vk_RhiBackend — Vulkan implementation of Rhi_* (RenderCore-only).
// Do not include this header from Gfx/.

class Vk_RhiDevice;

namespace RhiVulkan {

// Non-owning wrap of an existing Vk_RhiDevice (e.g. Vk_Renderer::myRhi). Caller must
// DeviceDestroy the Rhi_Device handle before destroying the underlying Vk_RhiDevice,
// or destroy all command lists first (refcount keeps the shell alive until then).
[[nodiscard]] Rhi_Device DeviceWrap( Vk_RhiDevice& aDevice );

[[nodiscard]] Vk_RhiDevice* DeviceGetVk( const Rhi_Device& aDevice );

void DeviceSetDebugUtils( const Rhi_Device& aDevice, PFN_vkCmdBeginDebugUtilsLabelEXT aBegin, PFN_vkCmdEndDebugUtilsLabelEXT aEnd );

void CommandListBindVk( Rhi_CommandList& aList, VkCommandBuffer aCommandBuffer );

[[nodiscard]] VkCommandBuffer CommandListGetVk( const Rhi_CommandList& aList );

// Non-owning adopt helpers for gradual pass migration (Gfx still uses Rhi types).
// CONTRACT: adopt registers the native handle in aDevice's tables as non-owned, so every
// resolve is a table lookup (never a pointer reinterpret). Destroy the returned handle with
// the matching Rhi::DeviceDestroy* (Rhi::DeviceDestroyDescriptorSet for sets) once the last
// Rhi use is done — adopted entries are only erased from the tables, never vkDestroy'd.
// Double-adopting the same native handle returns distinct ids (no dedupe).
[[nodiscard]] Rhi_Pipeline            PipelineAdopt( const Rhi_Device& aDevice, VkPipeline aPipeline );
[[nodiscard]] Rhi_PipelineLayout      PipelineLayoutAdopt( const Rhi_Device& aDevice, VkPipelineLayout aLayout );
[[nodiscard]] Rhi_DescriptorSet       DescriptorSetAdopt( const Rhi_Device& aDevice, VkDescriptorSet aSet );
[[nodiscard]] Rhi_DescriptorSetLayout DescriptorSetLayoutAdopt( const Rhi_Device& aDevice, VkDescriptorSetLayout aLayout );
[[nodiscard]] Rhi_Sampler             SamplerAdopt( const Rhi_Device& aDevice, VkSampler aSampler );
[[nodiscard]] Rhi_RenderPass          RenderPassAdopt( const Rhi_Device& aDevice, VkRenderPass aRenderPass );
[[nodiscard]] Rhi_Framebuffer         FramebufferAdopt( const Rhi_Device& aDevice, VkFramebuffer aFramebuffer );
// Registers a non-owned image/view on aDevice so barriers / TextureGetVk* work.
[[nodiscard]] Rhi_Texture TextureAdopt( const Rhi_Device& aDevice, VkImage aImage, VkImageView aView, VkFormat aFormat, uint32_t aMipLevels );
[[nodiscard]] Rhi_Buffer  BufferAdopt( const Rhi_Device& aDevice, VkBuffer aBuffer );

[[nodiscard]] VkPipeline            PipelineGetVk( const Rhi_Device& aDevice, Rhi_Pipeline aPipeline );
[[nodiscard]] VkPipelineLayout      PipelineLayoutGetVk( const Rhi_Device& aDevice, Rhi_PipelineLayout aLayout );
[[nodiscard]] VkDescriptorSet       DescriptorSetGetVk( const Rhi_Device& aDevice, Rhi_DescriptorSet aSet );
[[nodiscard]] VkRenderPass          RenderPassGetVk( const Rhi_Device& aDevice, Rhi_RenderPass aRenderPass );
[[nodiscard]] VkFramebuffer         FramebufferGetVk( const Rhi_Device& aDevice, Rhi_Framebuffer aFramebuffer );
[[nodiscard]] VkBuffer              BufferGetVk( const Rhi_Device& aDevice, Rhi_Buffer aBuffer );
[[nodiscard]] VkImage               TextureGetVkImage( const Rhi_Device& aDevice, Rhi_Texture aTexture );
[[nodiscard]] VkImageView           TextureGetVkView( const Rhi_Device& aDevice, Rhi_Texture aTexture );
[[nodiscard]] VkImageLayout         TextureGetVkLayout( const Rhi_Device& aDevice, Rhi_Texture aTexture );
void                                TextureNoteVkLayout( const Rhi_Device& aDevice, Rhi_Texture aTexture, VkImageLayout aLayout );
[[nodiscard]] VkSampler             SamplerGetVk( const Rhi_Device& aDevice, Rhi_Sampler aSampler );
[[nodiscard]] VkDescriptorSetLayout DescriptorSetLayoutGetVk( const Rhi_Device& aDevice, Rhi_DescriptorSetLayout aLayout );
[[nodiscard]] VkDescriptorPool      DescriptorPoolGetVk( const Rhi_Device& aDevice, Rhi_DescriptorPool aPool );

}  // namespace RhiVulkan
