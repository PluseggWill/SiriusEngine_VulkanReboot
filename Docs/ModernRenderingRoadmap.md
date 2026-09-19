# Modern Rendering 落地顺序

这条路线只管理渲染底层现代化；内容功能仍以 `Active-Plan.md` / `Wishlist.md` 为准。
原则是先建立可观测、可同步、可扩展的 GPU 基础，再扩大场景规模和画质。

| 顺序 | 阶段 | 状态 | 完成门槛 |
|---|---|---|---|
| 1 | M0.1 GPU timestamp + capability tier | 已完成 | 版本/能力日志；frame/pass GPU 时间；CI 与双 smoke |
| 2 | M0.2 Synchronization2 + timeline + deferred destruction | 下一项 | 上传和资源退休不依赖 queue/device idle；validation clean |
| 3 | M0.3 异步资源流送与 staging ring | 未开始 | render thread 无文件 IO；上传有批次、预算和完成值 |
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

## 下一项：M0.2

先把同步语义建模到提交与资源退休层，再删除等待：

1. 在 capability 支持时启用 timeline semaphore，并保留兼容回退。
2. 用单调递增 submission value 表达 graphics/transfer 完成点。
3. 建立按完成值退休的资源销毁队列。
4. 把 upload 和安全的 recreate/destroy 路径从 `vkQueueWaitIdle` / `vkDeviceWaitIdle` 迁走。
5. 最后引入 Synchronization2；在 vendored headers 升级前不复制新结构定义。
