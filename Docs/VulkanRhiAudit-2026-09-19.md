# Vulkan / RHI 代码审核（2026-09-19）

## 结论

当前分层方向是正确的：`Gfx → Rhi → RenderCore/Vulkan` 已有硬边界，Gfx/Rhi 公共代码没有 Vulkan include 或 `vk*` 调用。主要可读性问题不是“缺少抽象”，而是迁移过程中遗留了重复转发、重复映射和没有写清楚的 handle/上传契约。

本轮目标是减少层数和事实来源，而不是再增加一套框架。

## 已处理

### 1. 删除三层资源转发

原调用链经常是：

`Vk_Renderer::CreateBuffer → Vk_RhiDevice::CreateBuffer → Vk_ResourceContext::CreateBuffer`

前两层不增加校验、状态或所有权，只隐藏真正实现。现在：

- 原生 Vulkan 路径直接使用 `Vk_Renderer::Resources()`。
- Gfx/跨后端路径继续使用 `Rhi::DeviceCreate*`。
- `Vk_RhiDevice` 只保留 instance/device 状态、shader module 创建和设备能力查询。
- `Vk_Renderer` 删除无调用的 memory/resource helper，并把路径加载明确命名为 `LoadShaderModule`。

### 2. 统一 RHI→Vulkan 值映射

格式、usage、stage、access、layout、descriptor 和 pipeline state 映射已移到 `Vk_RhiConversions.{h,cpp}`。`Vk_FrameCmd` 中另一套 image-layout switch 已删除；它原本还缺少 `Present` 映射。

新增 headless contract tests 覆盖组合 flag、format 和上传 texel size。

### 3. 收紧 texture upload 契约

`DeviceUploadTexture2D` 原先不校验目标尺寸、格式字节数、mip/layer 数、TransferDst usage 或当前 layout，错误输入可能造成越界读取或无效 copy。

现在该 API 明确定义为“新建 texture 的一次性、紧密排列 mip0 上传”，并拒绝：

- 尺寸或 byte count 不匹配；
- 多 mip / array texture；
- depth format；
- 缺少 TransferDst usage；
- 非 `Undefined` 的已使用 texture。

这不是 texture streaming API；未来 streaming 应有独立的 region/mip/layer 参数与同步策略。

### 4. 完整 image barrier 范围

`Rhi::ImageBarrier` 新增 base array layer 和 layer count，后端会校验 mip/layer 范围。整张纹理的立即切换也会覆盖全部 array layers。旧实现固定只 barrier layer 0，对 array texture 的接口表达不完整。

### 5. 说明 handle 所有权

公共注释现在明确区分：

- move-only 的 device/command-list backend object；
- 可复制但非 RAII 的 resource id；
- 迁移期 `RhiVulkan::*Adopt` 的非拥有表项。

新增 `Rhi/Rhi.h` 总入口和面向新手的 [`VulkanRhiGuide.md`](VulkanRhiGuide.md)。

## 审核后保留的设计债

| 优先级 | 项目 | 为什么本轮不直接删除 |
|---|---|---|
| P1 | `Vk_RhiBackend.cpp` 仍约 2300 行 | 内部句柄表和资源记录是共享状态。继续按命令/资源拆 TU 前，应先形成私有 internal header 或 backend class；仓促拆分只会把耦合藏到更多文件。纯转换代码已先安全拆出。 |
| P1 | swapchain recreate 仍有 `vkDeviceWaitIdle` | 正确性基线清楚，但 resize 会 stall。需要 present fence/history 或 maintenance1 后才能安全移除，不能把同步代码当“冗余”直接删掉。 |
| P1 | 多个 pass 的 recreate/destroy 使用 `vkDeviceWaitIdle` | 目前多数发生在 resize/卸载而非每帧。后续应统一到 deferred destruction/fence retirement，而不是逐文件盲删。 |
| P2 | forward/WSI 仍有原生 Vulkan 资源 | 这是迁移边界，不是重复实现。交换链必须留在 Vulkan 外壳；forward pass 可在功能测试覆盖足够后继续迁移。 |
| P2 | resource id 不是 RAII | 当前显式 Destroy 对 C 风格 RHI 很直观，并支持 adopted handle。可在 Gfx 内另加 scoped owner，但不应改变公共 ABI 后让 ownership 更隐蔽。 |

## 不应做的“精简”

- 不删除 fence/semaphore/barrier：它们是 Vulkan 正确性，不是样板噪音。
- 不把 Vulkan 类型泄漏到 RHI，哪怕能少写几个转换函数。
- 不把所有 pass 塞回 `Vk_Renderer`，哪怕单文件跳转更少。
- 不把 adopted 和 owned handle 自动混为一类；两者的销毁语义不同。
- 不在没有 validation + smoke 的情况下移除 `vkDeviceWaitIdle`。

## 验证门槛

- `Scripts/Verify-CI.ps1`：格式、MSBuild、shader drift、GfxTests。
- `Scripts/Verify-Smoke.ps1`：默认路径与 GPU cull 路径。
- 修改 WSI/同步时增加 resize soak，并检查 validation 日志。
