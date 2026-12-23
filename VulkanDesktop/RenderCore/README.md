# RenderCore / Vulkan backend

RenderCore 是 Vulkan 实现和帧/窗口外壳，不是渲染算法层。先读 [`../../Docs/VulkanRhiGuide.md`](../../Docs/VulkanRhiGuide.md)。

最重要的边界：

- `Vk_Renderer`：生命周期和每帧 orchestration。
- `Vk_RhiDevice`：instance/device 状态与能力查询。
- `Vk_ResourceContext`：唯一的原生 Vulkan/VMA 资源分配、上传和 copy 实现。
- `Vk_RhiBackend`：公共 RHI 的 Vulkan 实现、句柄表和 fail-closed 校验。
- `Vk_RhiConversions`：无状态的 RHI→Vulkan 值映射。
- `Vk_SwapchainHost`：WSI、acquire、present、resize。

新增 GPU pass 优先写在 `Gfx/` 并通过 RHI 实现。只有 WSI、设备创建或迁移期桥接必须留在 RenderCore。

