# Vulkan 与 RHI：从零开始读 Sirius 渲染底层

这篇文档只回答三个问题：一帧是怎样走到 GPU 的、RHI 与 Vulkan 各自负责什么、修改功能时应该去哪个文件。第一次接触 rendering 时，先读本文，再按末尾的源码顺序阅读。

## 1. 先记住一句话

**Gfx 决定“画什么”，RHI 描述“要 GPU 做什么”，RenderCore/Vulkan 决定“怎样在这台机器上完成”。**

```mermaid
flowchart LR
    App[App<br/>窗口、输入、场景生命周期]
    Gfx[Gfx<br/>剔除、排序、Pass 逻辑]
    Rhi[Rhi<br/>无 Vulkan 类型的 GPU API]
    Backend[Vk_RhiBackend<br/>句柄表、校验、命令翻译]
    Vulkan[Vulkan / VMA<br/>设备、显存、同步、WSI]
    GPU[GPU]

    App --> Gfx --> Rhi --> Backend --> Vulkan --> GPU
```

依赖只能沿箭头向右。`Gfx/` 可以包含 `Rhi/`，但不能包含 `vulkan.h` 或 `RenderCore/`。`Rhi/` 是公共接口，也不能出现 Vulkan 类型。只有 `RenderCore/` 知道 Vulkan。

## 2. 三层 GPU 接口不要混淆

| 层 | 入口 | 何时使用 | 是否出现 Vulkan 类型 |
|---|---|---|---|
| 公共 RHI | `Rhi_Device.h`、`Rhi_CommandList.h` | Gfx pass 创建资源、录制绘制/计算命令 | 否 |
| Vulkan RHI 后端 | `Vk_RhiBackend.cpp` | 把 RHI 句柄和命令翻译成 Vulkan | 是 |
| 原生 Vulkan 外壳 | `Vk_Renderer`、`Vk_SwapchainHost`、`Vk_ResourceContext` | 窗口交换链、帧同步、旧路径资源、渐进迁移桥接 | 是 |

当前工程仍处于渐进迁移期，所以存在两种资源路径：

- 新的 Gfx pass 使用 `Rhi::DeviceCreateTexture`、`Rhi::DeviceCreateBuffer`。
- 交换链和尚未迁移的 RenderCore 代码使用 `Vk_Renderer::Resources()`，它返回唯一的原生资源实现 `Vk_ResourceContext`。

不要再给 `Vk_Renderer` 添加 `CreateBuffer` 之类的转发函数。调用点应直接表明自己走 RHI 还是原生 Vulkan 路径。

## 3. 文件职责

### Rhi/：稳定、无后端知识的接口

- `Rhi.h`：完整 RHI 的便捷入口。
- `Rhi_Handles.h`：不透明句柄。
- `Rhi_Enums.h`：格式、usage、stage、access、layout 等跨后端枚举。
- `Rhi_Device.h`：资源、descriptor、pipeline、render pass 的创建与销毁。
- `Rhi_CommandList.h`：只负责命令录制，不分配资源。

### RenderCore/：Vulkan 实现和帧外壳

- `Vk_RhiBackend.cpp`：RHI 对象生命周期、句柄表、命令和资源实现。
- `Vk_RhiConversions.cpp`：纯 RHI→Vulkan 枚举/flag 映射；无设备状态、无资源所有权。
- `Vk_DeviceCapabilities.cpp`：协商 loader/instance/device 版本并形成可读的 capability tier。
- `Vk_GpuProfiler.cpp`：每帧独立 timestamp query pool；在 fence 完成后读取 frame/pass GPU 时间。
- `Vk_SubmissionTimeline.cpp`：graphics 完成值与延迟销毁队列；解决“旧资源什么时候才能释放”。
- `Vk_RhiDevice.cpp`：instance/device 状态和设备能力查询。
- `Vk_ResourceContext.cpp`：VMA 分配、上传、copy、image view 和一次性 command buffer。
- `Vk_RenderDevice.cpp`：按顺序创建 instance、surface、physical/logical device、queue、allocator。
- `Vk_SwapchainHost.cpp`：acquire、present、resize 和交换链相关资源。
- `Vk_Renderer.cpp`：高层生命周期与每帧 orchestration，不是资源工具箱。
- `Vk_FrameCmd.cpp`：把当前 `VkCommandBuffer` 临时绑定成 `Rhi_CommandList`。

### Gfx/：渲染算法与 pass

这里放阴影、GBuffer、AO、SSR、后处理和剔除等逻辑。Pass 可以创建 RHI 资源并录制 RHI 命令，但不应知道 `VkImage`、`VkPipeline` 或 queue family。

## 4. 启动流程

```mermaid
sequenceDiagram
    participant App as Application
    participant RD as Vk_RenderDevice
    participant Vk as Vulkan
    participant SC as Vk_SwapchainHost
    participant RHI as Rhi backend

    App->>RD: Init
    RD->>Vk: CreateInstance + Surface
    RD->>Vk: PickPhysicalDevice
    RD->>Vk: CreateLogicalDevice + Queues
    RD->>Vk: CreateCommandPool + VMA allocator
    App->>RHI: DeviceWrap(Vk_RhiDevice)
    App->>SC: Create swapchain resources
    App->>RHI: Gfx passes create RHI resources
```

关键顺序不可随意交换：allocator 依赖 instance、physical device 和 logical device；交换链依赖 surface 和 present queue；Gfx pass 的资源创建依赖完整 logical device。

## 5. 每帧流程

```mermaid
flowchart LR
    Prep[PrepareFrameCpu<br/>提取、剔除、排序、上传 CPU 数据]
    Acquire[Acquire<br/>取得 swapchain image]
    Record[Record<br/>VkCommandBuffer ↔ Rhi_CommandList]
    Passes[Passes<br/>Shadow → GBuffer → Lighting → Post]
    Submit[Queue Submit<br/>semaphore + fence]
    Present[Present]

    Prep --> Acquire --> Record --> Passes --> Submit --> Present
```

帧同步中三类对象的角色：

- acquire semaphore：交换链图像可以开始使用。
- render semaphore：GPU 渲染完成，可以 present。
- render fence：CPU 可以再次使用这一帧槽位里的 command buffer 和上传内存。
- graphics timeline：用单调递增数值表示“此前所有 graphics submit 已完成到哪里”，用于跨帧资源回收。

`MAX_FRAMES_IN_FLIGHT` 是 CPU/GPU 并行的帧槽数量，不等于 swapchain image 数量，但必须小于等于后者。

fence 和 timeline 不重复：fence 绑定一个 frame slot，适合回答“这个槽能否重录”；timeline
横跨所有提交，适合回答“仍被旧帧引用的 texture/pipeline 能否销毁”。材质热重载先让新资源
成为 live state，再把旧 descriptor、buffer、texture 交给 timeline retirement queue。这样不需要
为了换一张纹理暂停整个 device。

### 5.1 资源为什么分成 CPU 与 GPU 两段

```mermaid
flowchart LR
    Request[资源请求] --> Worker[Worker<br/>文件读取 + 解码]
    Worker --> Package[CPU 资产包<br/>bytes + metadata]
    Package --> Render[Render thread<br/>创建 GPU resource]
    Render --> Ring[Persistent staging ring]
    Ring --> Batch[32 MiB upload batch]
    Batch --> Value[Upload completion value]
    Value --> Reclaim[回收 ring 区间]
```

worker 只能生成 `Vk_TextureCpuData` 或 `Gfx_MeshCpu` 这样的普通内存对象，不能调用 Vulkan/VMA。渲染线程消费这些包，保证 Vulkan 对象所有权仍然单一、可推理。

staging ring 可以理解为“循环使用的搬运卡车”：CPU 把数据写进一段已映射内存，command buffer 从该 offset 搬到 device-local 资源；只有 completion value 到达后，那段空间才允许装下一批货。`Vk_StagingRingAllocator` 只处理 head/tail 和完成值，`Vk_StagingRing` 才持有 Vulkan buffer，因此环绕算法可以独立单测。

scene 上传期间，texture layout、copy、mipmap 和 mesh copy 都录进同一个 graphics upload batch。达到 32 MiB 就结束当前 chunk 并提交，避免一个无限增长的 command buffer。没有 timeline semaphore 的设备仍用“只等待本次提交”的 fence 兼容路径。

texture/mesh 的 `Vk_ResourceResidency` 不等同于“句柄是否为空”：`Failed` 资源仍持有醒目的 fallback GPU 对象。这让 descriptor 和 draw 代码无需散布空句柄判断，也让缺失资产在画面中可见。

## 6. RHI 句柄与所有权

RHI 有两类句柄，语义不同：

| 类型 | C++ 语义 | 释放方式 |
|---|---|---|
| `Rhi_Device`、`Rhi_CommandList` | move-only，内部是后端对象指针 | `DeviceDestroy`、`CommandListDestroy` |
| `Rhi_Buffer`、`Rhi_Texture` 等资源 | 可复制的 64-bit id，不是 RAII owner | 对拥有资源的 id 调用对应 `DeviceDestroy*` 一次 |

资源 id 会进入 `Vk_RhiBackend` 的设备级表。销毁后，复制出来的旧 id 会变成 stale handle；后端会记录一次错误并忽略操作，不会把 id 当成原生指针。

`RhiVulkan::*Adopt` 用于迁移期：它给已有 Vulkan 对象注册一个**非拥有**的 RHI id。销毁这个 RHI id 只删表项，不会调用 `vkDestroy*`；原生对象仍由 RenderCore 的原 owner 释放。

## 7. 最小资源示例

```cpp
Rhi::BufferDesc desc{};
desc.mySizeBytes = sizeof( MyGpuData );
desc.myUsage     = Rhi_BufferUsage::Storage;
desc.myMemory    = Rhi_MemoryUsage::CpuToGpu;

Rhi_Buffer buffer = Rhi::DeviceCreateBuffer( device, desc );
if ( !buffer ) {
    return false;
}

void* mapped = Rhi::DeviceMapBuffer( device, buffer );
std::memcpy( mapped, &data, sizeof( data ) );
Rhi::DeviceUnmapBuffer( device, buffer );

// 在 owning state 的 Destroy 函数中成对释放。
Rhi::DeviceDestroyBuffer( device, buffer );
```

推荐让每个 pass 的 `PassState` 保存自己拥有的 RHI 句柄，并提供 `Create...` / `Destroy...` 对称函数。失败路径也调用同一个 `Destroy...`，避免半初始化资源泄漏。

## 8. 最小命令录制示例

```cpp
void Record( Rhi_CommandList& cmd, const PassState& pass ) {
    if ( !Rhi::CommandListIsRecordingReady( cmd ) ) {
        return;
    }

    Rhi::CommandListBindPipeline( cmd, Rhi_PipelineBindPoint::Compute, pass.myPipeline );
    Rhi::CommandListBindDescriptorSet(
        cmd, Rhi_PipelineBindPoint::Compute, pass.myLayout, 0, pass.mySet );
    Rhi::CommandListDispatch( cmd, pass.myGroupCountX, pass.myGroupCountY, 1 );
}
```

Gfx 的 `Record` 不创建 Vulkan command buffer。RenderCore 先创建/开始录制 `VkCommandBuffer`，再由 `Vk_FrameCmd::Scope` 暂时绑定成 `Rhi_CommandList`。

## 9. Layout 与 barrier

Image layout 同时表达图像的用途和访问约束。最常见的状态：

- `Undefined`：旧内容不需要保留。
- `ColorAttachment` / `DepthStencilAttachment`：作为渲染目标。
- `ShaderReadOnly` / `DepthStencilReadOnly`：shader 只读采样。
- `General`：storage image 读写。
- `TransferSrc` / `TransferDst`：copy。
- `Present`：交给交换链显示。

`Rhi_ImageLayout::Auto` 表示使用后端记录的当前 layout。不要用 `Undefined` 代替“不知道旧 layout”；`Undefined` 的含义是允许丢弃旧内容。

`Rhi::ImageBarrier` 必须给出 stage、access、mip 范围和 array-layer 范围。后端会拒绝越界范围。所有 RHI↔Vulkan layout 映射统一在 `Vk_RhiConversions.cpp`，不要再复制 switch。

支持设备上，RHI barrier 会翻译为 `Vk*MemoryBarrier2KHR` 并由
`vkCmdPipelineBarrier2KHR` 提交；graphics frame 使用 `vkQueueSubmit2KHR`。兼容设备仍走旧
`vkCmdPipelineBarrier` / `vkQueueSubmit`，Gfx pass 不需要写两套逻辑。Synchronization2 的价值
不是函数名更新，而是把每个 barrier 的 stage/access 放在同一个结构中，减少跨数组配错。

## 10. 怎样添加一个新 pass

1. 在 `Gfx/<领域>/Gfx_*Pass.h` 定义纯 RHI 的 `PassState`、创建参数和录制参数。
2. 用 `Rhi::DeviceCreate*` 创建资源；任何一步失败都走统一 `Destroy`。
3. 在 `Record` 中只调用 `Rhi::CommandList*`。
4. 在 RenderCore 的薄适配层加载 SPIR-V、传入现有跨 pass 资源，并接入帧顺序。
5. 把 state 放进 `Vk_PassStates`，不要继续把 `Vk_Renderer` 扩成 pass 字段集合。
6. 添加 CPU/headless contract test，再跑 `Scripts/Verify-CI.ps1` 和 smoke。

## 11. 常见错误

- 在 `Gfx/` include `vulkan.h`：破坏后端隔离。
- 给 `Vk_Renderer` 增加资源转发函数：隐藏真正 owner，并重新制造重复 API。
- 把 `Rhi_Buffer` 当 RAII：它只是 id，复制不会增加资源引用计数。
- 用 `Undefined` 作为未知旧 layout：这会声明旧内容可以丢弃。
- 在 record 热路径创建 pipeline、descriptor pool 或做文件 I/O。
- 忘记 `Create` / `Destroy` 对称，或销毁 adopted id 时直接 `vkDestroy*`。
- 在另一处复制 RHI→Vulkan enum switch：统一改 `Vk_RhiConversions`。

## 12. 推荐源码阅读顺序

1. `Rhi/Rhi.h`
2. `Rhi/Rhi_Handles.h`
3. `Rhi/Rhi_Device.h`
4. `Rhi/Rhi_CommandList.h`
5. 一个短 pass，例如 `Gfx/Culling/Gfx_DepthPyramidPass.cpp`
6. `RenderCore/Vk_FrameCmd.cpp`
7. `RenderCore/Vk_RhiConversions.cpp`
8. `RenderCore/Vk_RhiBackend.cpp`
9. `RenderCore/Vk_RenderDevice.cpp`
10. `RenderCore/Vk_SwapchainHost.cpp`
11. `RenderCore/Vk_Renderer.cpp`

## 13. 验证

```powershell
powershell -ExecutionPolicy Bypass -File Scripts/Verify-CI.ps1
powershell -ExecutionPolicy Bypass -File Scripts/Verify-Smoke.ps1
```

修改 swapchain、同步、layout 或 descriptor 后，Debug smoke 应开启 validation layers，并检查日志中没有 `[VULKAN-VALIDATION]` error 和 `[RHI] Unknown ... id`。

Performance 面板中的 `Frame ms` 是 CPU/平台帧时间，`GPU frame ms` 才是 GPU timestamp
测得的 command buffer 时间。各 pass 可能在流水线上重叠，因此 pass 数值不保证严格相加等于
GPU frame；它们适合比较同一机器、固定场景和固定配置下的前后变化。
