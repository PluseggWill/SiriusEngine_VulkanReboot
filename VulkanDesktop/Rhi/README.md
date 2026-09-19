# RHI

这里是 Gfx 可见的、与图形后端无关的 GPU API。公共头文件中不允许出现 Vulkan 类型。

新手入口：[`../../Docs/VulkanRhiGuide.md`](../../Docs/VulkanRhiGuide.md)。完整接口可包含 `Rhi.h`；公共头文件若在意依赖规模，可只包含需要的 `Rhi_Handles.h`、`Rhi_Enums.h`、`Rhi_Device.h` 或 `Rhi_CommandList.h`。

实现位于 `../RenderCore/Vk_RhiBackend.cpp`，值映射位于 `../RenderCore/Vk_RhiConversions.cpp`。`Gfx/` 不应包含这些实现文件或任何 Vulkan 头文件。

