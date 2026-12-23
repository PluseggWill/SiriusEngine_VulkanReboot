# Modern Rendering 落地顺序

这条路线只管理渲染底层现代化；内容功能仍以 `Active-Plan.md` / `Wishlist.md` 为准。
原则是先建立可观测、可同步、可扩展的 GPU 基础，再扩大场景规模和画质。

| 顺序 | 阶段 | 状态 | 完成门槛 |
|---|---|---|---|
| 1 | M0.1 GPU timestamp + capability tier | 已完成 | 版本/能力日志；frame/pass GPU 时间；CI 与双 smoke |
| 2 | M0.2 Synchronization2 + timeline + deferred destruction | 已完成 | 上传和资源退休不依赖 queue/device idle；validation clean |
| 3 | M0.3 异步资源流送与 staging ring | 进行中 | render thread 无文件 IO；上传有批次、预算和完成值 |
| 4 | M0.4 Render Graph transient resource pool | 未开始 | first/last use、复用/alias、自动 barrier、内存统计 |
| 5 | M1.1 完整 clustered lights | 未开始 | point/spot lights、真实 Z slices、overflow 可观测 |
| 6 | M1.2 Hi-Z occlusion + compaction + LOD | 未开始 | 无错误剔除；indirect count；固定场景性能对比 |
| 7 | M1.3 多线程 frame prep / command recording | 未开始 | job 分区、线程私有 command pool、确定性回归 |
| 8 | M2 TAAU、HDR、完整材质 | 未开始 | 动态分辨率、HDR 输出、材质参考与连续帧回归 |
| 9 | M3 hardware RT、meshlet / mesh shader | 未开始 | capability fallback；raster parity；独立性能数据 |
| 10 | M4 particles、water、terrain、hair | 未开始 | 各功能接入 FG、TAA/HDR、质量与关闭回退 |

## M0.1 已落地

- `Vk_DeviceCapabilities` 在创建 instance 前查询 loader 版本，并把请求版本限制在当前 vendored Vulkan 1.2 headers 能表达的范围。
- 设备选择后记录真实 device API、timestamp period/valid bits、timeline semaphore、descriptor indexing 和 dedicated transfer queue 能力。
- `Vk_GpuProfiler` 为每个 in-flight frame 创建独立 query pool。frame slot fence 完成后才读取结果，不使用 `VK_QUERY_RESULT_WAIT_BIT`。
- HybridDeferred executor 在实际 pass 调度点写 timestamp，避免维护第二份 pass 顺序。
- Performance overlay 区分 CPU frame、GPU frame 和各 pass GPU 时间。

## M0.2 已落地

- logical device 在能力支持时启用 timeline semaphore 与 `VK_KHR_synchronization2`；不支持时保留原 submit/barrier 路径。
- 每次 graphics submit 递增一个 timeline value。frame fence 只负责复用帧槽，timeline value 负责跨帧资源生命周期。
- `Vk_SubmissionTimeline` 按完成值回收旧资源；材质热重载会先切换到新 descriptor/texture，再延迟销毁旧对象。
- RHI 的 image、buffer 和全局 memory barrier 使用 Synchronization2；graphics submit 使用 `vkQueueSubmit2KHR`。
- 一次性上传用只等待该次提交的 fence，删除 `vkQueueWaitIdle`。场景整体卸载只等待最后一个 graphics timeline value。
- 最终 device shutdown、WSI 重建和截图读回仍保留显式全局等待，因为它们是设备/呈现生命周期边界，不属于普通资源退休。
- GfxTests 覆盖完成值排序与 shutdown flush；CPU/GPU cull smoke 和 validation smoke 均通过。

## M0.3 已落地：基础设施

第一批改动已经把资源加载拆成两条职责明确的流水线：

1. `Util_WorkerPool` 在最多 4 个有界 worker 上读取、解码 texture/mesh；worker 产物只有普通 CPU 内存，不接触 Vulkan。
2. `Vk_TextureCpuData` 把纹理解码与 GPU image 创建分开；mesh 也先生成 `Gfx_MeshCpu`，再交给渲染线程上传。
3. `Vk_StagingRing` 持有一块 persistent-mapped VMA buffer；绝对 head/tail 计数处理环绕，区间按 upload timeline 完成值回收。
4. scene texture、mesh、RHI texture upload 和默认纹理共用 staging ring，不再为每份资源反复 create/map/destroy staging buffer。
5. scene upload 把 layout、copy、mipmap 与 mesh copy 合并到 graphics upload batch；每 32 MiB 切一个 chunk。Sponza 147.6 MB 上传从 76 次 submit 降为 5 次。
6. texture/mesh 显式记录 `Loading → Resident / Failed`；解码失败时分别使用 1×1 洋红纹理与洋红三角形，句柄表不会出现半初始化对象。
7. `[STREAM]` 日志记录 worker 数、排队/上传字节、decode 时间、submit 数、CPU wait、带宽、staging 峰值和 device-local VMA budget。
8. GfxTests 覆盖 ring 环绕/按完成值回收、超大分配拒绝，以及 worker 结果与异常回传。

当前 scene activation 仍会在创建 descriptor 前把 CPU future 和 GPU batch 全部 drain 完成；这保证现有调用方行为不变，但还不是“边渲染边替换资源”。

## M0.3 下一切片

1. 把 decode future 与待上传包提升为 renderer-owned streaming queue，不在 `LoadFromManifest` 内等待全部 future。
2. 每帧只 pump 一个 upload chunk，并限制 submit 次数；未完成资源持续使用 fallback。
3. 完成值到达后原子替换 texture/mesh 表项，刷新受影响 descriptor，再通过 graphics timeline 退休旧资源。
4. 将材质热重载接入同一队列，记录 fixed-scene 长帧 P95/P99，完成 M0.3 验收后再进入 M0.4。
