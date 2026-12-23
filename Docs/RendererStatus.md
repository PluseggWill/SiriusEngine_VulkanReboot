# Renderer 状态与下一阶段

更新：2026-09-20。DDGI 最新验收见 [DdgiRefactor-2026-09-19.md](DdgiRefactor-2026-09-19.md)；此前验收见 [BistroCompletion-2026-09-18.md](BistroCompletion-2026-09-18.md)；
旧缺陷和旧数据见 [BistroAudit-2026-09-16.md](BistroAudit-2026-09-16.md)。

当前已有混合延迟 PBR、透明前向、CSM、SSAO/HBAO/GTAO、SSR、DDGI、TAA、Bloom、
IBL、bindless 材质和 GPU frustum culling。它已经是功能较丰富的 renderer 原型；
此前代码合并错误、视觉测试缺口和内容管线欠账使它尚不能被视为成熟产品。

现代化基础阶段 M0.1 已完成：启动时会协商并记录 loader/instance/device Vulkan 版本、
engine capability tier、timestamp/timeline/bindless/transfer queue 能力；每个 in-flight frame
使用独立 timestamp query pool，Performance 面板显示最近完成 GPU frame 与各 HybridDeferred
pass 的 GPU 时间。查询结果只在对应 frame fence 完成后读取，不会用 WAIT 阻塞 CPU。

现代化基础阶段 M0.2 已完成：graphics submit 与 RHI barrier 在支持设备上使用
Synchronization2，每次提交同时推进 timeline semaphore。材质热重载的旧 descriptor、buffer
和 texture 会按最后一次提交值延迟销毁；场景批量卸载只等待 graphics timeline。一次性上传
从 `vkQueueWaitIdle` 改为独立 fence，因此不会等待同 queue 的无关未来工作。旧 Vulkan 路径
保留 capability fallback；WSI 重建、最终关机与截图读回仍保留必要的全局等待。

本轮恢复了可构建基线，并实际复现、修复了 CSM 阴影消失：非对称正交投影的 Y
平移翻转遗漏、相机旋转方向错误、延迟通道级联方向重建错误。阴影现在支持与
主画面一致的纹理 alpha 镂空，级联数量可在 1–4 间调整并保存。

Bloom 新增柔和阈值；修正曝光一致性，并从 TAA 结果提取，避免把未经 TAA 的
闪烁高光加回最终画面。GPU 剔除的 buffer usage、访问掩码和多视图计数器同步也已修复。

新增 GPU PNG 捕获、独立 tuning profile 和图像回归脚本。默认场景恢复为可用的
Sponza。Bistro 本地源包、转换资源、内外景与合并场景现已补齐。
标准 Bistro 的 202 个材质已接入 BaseColor / BC5 DirectX normal / ORM / emission / alpha / 双面参数，
并逐项对照源 FBX/DDS 验证。静止 TAA 外景相邻帧 MAE 从 4.1455 降至 0.07590；
SSR 的受控镜面、哑光与移动相机检查通过。8 m 空间合批保持当前测试视角图像一致，
最新构建合并场景 1080p P50 从 6.38–6.69 ms 降至 2.19–2.77 ms，统计 drawcall 减少约 66%，
CSM CPU 录制均值从 2.337 ms 降至 0.757 ms。三轮范围与背景负载监测见验收报告。

DDGI 已重构为世界空间 BVH 射线积分，接入真实发光材质、太阳光遮挡/反弹、
方向性辐照度和距离矩可见性。26 个受控 case / 16 个门槛通过，包含屏幕外光源、
发光贴图变色、遮挡、分帧收敛、相机移动和 Batch 路径。resize 保留世界缓存与历史，
场景重载替换旧光照，Vulkan 同步验证无 ERROR。
本版为软件射线实现，尚无硬件 RT、probe relocation、透明传输或原始 analytic lights；
大场景运动/材质编辑仍会重建 BVH。详细成本与边界见 DDGI 验收报告。

## 验证入口

```powershell
powershell -File Scripts/Verify-CI.ps1 -ShaderDriftWorkingTree
powershell -File Scripts/Verify-Smoke.ps1
powershell -File Scripts/Verify-RendererQuality.ps1
powershell -File Scripts/Verify-Ddgi.ps1
powershell -File Scripts/Verify-DdgiLifecycle.ps1
```

本轮受控图像回归：MASK 阴影 10,966 像素，不透明阴影 21,945 像素；普通材质与
bindless、CPU 与 GPU 剔除的平均绝对像素差均为 0。CSM 1/2/4、TAA/Bloom 和
零曝光检查通过，10 个用例启用 Vulkan validation 且没有 ERROR。
这些是当前机器与受控场景的结果，不代表所有硬件、相机运动和美术内容都已经验收。

Sponza 已检查实际输出截图，validation 运行正常退出且没有 ERROR。Stress 场景开启
IBL/AO/SSR/DDGI/TAA/Bloom 与 GPU 剔除后也正常退出且没有 ERROR，但现有相机取景
不足以验收场景效果，因此这里只记为运行验证。

## 下一阶段优先级

2026-09-18 已修复标准 Bistro 材质、静止 TAA、SSR 命中与历史，并通过空间合批减少
绘制和 CSM 提交开销。下一阶段优先补齐真正的场景光照与 GI，再扩大动态与硬件覆盖。

| 优先级 | 工作 | 验收标准 |
|---|---|---|
| P0 | DDGI 硬件 RT/动态 BVH refit、probe relocation，以及原始 analytic lights 导入 | 发光体颜色变化影响接收面；遮挡隔绝光泄漏；光源变化与初始化/分帧更新回归 |
| P0 | S10-H 更广材质覆盖：glTF 标准材质球、切线接缝、扩展 UV 与 transmission | 标准材质参考一致；镜像 UV、负缩放、不同法线编码与透明路径的独立回归 |
| P0 | TAA/SSR/DDGI 动态稳定性 | 相机平移旋转、遮挡显露、快速物体、场景切换和分辨率变化的连续帧回归 |
| P1 | CSM 稳定性、跨级联过渡、质量档和大场景性能 | 近景细节、远景覆盖、低角度光照和旋转相机下无明显跳变；记录 GPU 时间 |
| P1 | 常见环境/VFX：雾、软粒子、水面反射与折射 | 同时验证透明排序、深度交互、HDR/TAA 集成和功能关闭回退 |
| P2 | Decal、clearcoat、传输材质、自动曝光和更多后处理 | 独立材质/效果测试场景，能量和色彩空间约定明确 |
| P2 | 大规模 GPU 驱动与平台稳健性 | 遮挡剔除/compaction 性能数据、resize/device-loss 压测、不同 GPU 的资源限制 |

推进顺序以修复可复现问题、建立验收、再扩展功能为准。详细队列继续维护在
[Active-Plan.md](Active-Plan.md)；本轮记录见
[renderer-quality_Progress.md](Archived/plans/renderer-quality_Progress.md)。
