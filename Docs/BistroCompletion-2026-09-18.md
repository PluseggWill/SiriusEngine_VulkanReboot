# Bistro 材质、时序、反射与提交开销验收

2026-09-18，本地标准 Bistro v5.2 Interior / Exterior。原始问题与旧数据保留在
[2026-09-16 审计](BistroAudit-2026-09-16.md)。本轮材质、TAA、SSR 和空间合批通过下述检查；
DDGI 的场景光照与可见性验收未通过，不能把当前 renderer 视为完整 GI renderer。

## 材质与资源

| 项目 | Interior | Exterior | 合计 |
|---|---:|---:|---:|
| 使用材质 | 70 | 132 | 202 |
| BaseColor / BC5 DirectX normal | 70 / 70 | 132 / 132 | 202 / 202 |
| 原始线性 ORM 绑定 | 69 | 131 | 200 |
| Emissive 贴图绑定 | 4 | 11 | 15 |
| 导入纹理条目 | 217 | 416 | 633 |
| 原始实体 | 2,062 | 1,591 | 3,653 |
| 8 m 空间合批后实体 | 429 | 1,028 | 1,457 |

所有绑定资源均存在，材质 id、FBX diffuse / emissive 因子、opacity、双面标志及贴图色彩空间
已逐项核对。TransparentGlass 原始 opacity 为 0.2，保留透明排序单元；MASK 与阴影使用同一 cutoff。
追加 `--require-batched` 验收核对合批前后的逐材质三角形数量与完整透明实体定义：
合并场景保留 3,878,729 个三角形，260 个透明实体不合批，所有生成资源路径均可解析。
BC5 重建法线 Z，按 DirectX 约定翻转 Y；导数切线框架支持镜像 UV。世界变换法线使用逆转置，
负行列式导入变换同步调整三角形绕序。

原始 201 个 Specular 文件的 R 通道全部为零。保留 G/B 粗糙度与金属度，同时将未填充 AO
强度设为 0，避免把全部室内间接光消除。不是对所有 AO 取反。
[Falcor 原始材质格式](https://github.com/NVIDIAGameWorks/Falcor/blob/master/docs/usage/scene-formats.md)
也注明 Specular.R 的 occlusion 不受支持。标准 glTF MR 没有声明 occlusion 绑定时同样不使用 R。
缺少源 Specular 的 Table_Cloth 和 LiquorBottle_Labels 使用 roughness=1、metallic=0 的中性回退。
发光强度恢复源 FBX 的 0.5 RGB，未把贴图材质统一设为 1。

BaseColor / Emissive 显式 sRGB，Normal / ORM / AO 显式线性；离线 DDS 缩放和 GPU 上传
遵循同一约定，修正此前颜色转换和压缩格式推断导致的偏亮。普通材质与 bindless 参数一致，
G-buffer 新增 emission/AO 附件，透明前向支持相同材质通道。

这次导入覆盖标准 Interior / Exterior，不包含 Wine 变体的体积吸收、IOR、折射和透射。
原始 analytic lights 尚未进入场景导入管线；室内发光物体会显示发光，但当前 DDGI 无法
把它们转换成实际间接照明。室内图像因此仍比有完整灯光/GI 的参考渲染暗。

## 图像和 TAA

60 组 1280×720 validation 捕获正常退出，没有 ERROR。图像指标为 8-bit RGB 的平均绝对差
（MAE，范围 0–255）；Changed% 为任一通道变化超过 6 的像素比例。

| 检查 | Interior MAE | Exterior / Combined MAE |
|---|---:|---:|
| 静止 TAA，帧 120→121 | 0.01812 | 0.07590 |
| 普通材质与 bindless | 0 | 0 |
| CPU 与 GPU cull | 0 | 0 |
| 原始网格与空间合批 | 0 | 0 |
| 合批 CPU 与 GPU cull | 0 | 0 |
| 禁用 normal | 0.2267 | 2.8798 |
| 禁用 ORM | 3.1016 | 4.5435 |
| 禁用 emission | 0.4852 | 0.4707 |
| 禁用未填充材质 AO | 0 | 0 |

旧外景静止 TAA MAE=4.1455、Changed=20.54%；现在 MAE=0.07590、Changed≈0.12%。
修正投影抖动方向与 CPU 像素偏移的符号关系，当前图像重建到固定像素网格，历史重投影
扣除 jitter delta。AO/SSR/deferred 使用和 G-buffer 一致的抖动相机。

确定性 X 平移 0.003 m/frame 的连续帧 MAE：室内 0.5303，外景/合并 0.8261。
这包含实际相机运动，不能按静止帧门限判断失败；截图已检查。
本轮没有据此宣称快速运动物体、旋转、所有遮挡显露和任意 resize 都已通过。

重新生成合批资源后，另完成九组同步 validation 捕获：三个场景的原始/合批 MAE 都为 0；
仅将 BLEND 玻璃切换为不透明的室内对照 MAE=0.5279、Changed=2.77%。外景测试视角没有该
玻璃材质，差值为 0。该对照不更改 MASK 材质。推荐配置从仓库外目录启动，严格资源校验、
四个 spawn camera 加载和 PNG 捕获均通过，正常退出，无 ERROR / SYNC-HAZARD。

![外景完整材质](../Logs/BistroCompletion/material-corrected/exterior-baseline-capture-1.png)
![室内完整材质](../Logs/BistroCompletion/material-corrected/interior-baseline-capture-1.png)

## SSR 与 DDGI

SSR 修正了视空间深度比较和射线接受条件：粗层级命中必须由基础深度确认，
对交叉段二分细化，拒绝自命中与屏幕外数据。历史 HDR 与 world position 配对，
移动相机验证上一帧表面；没有历史时不伪造 albedo 反射。最终反射通过材质 BRDF 合成。
默认 roughness 上限为 0.6、最大步数为 96，Bistro 的多数粗糙表面不应出现镜面 SSR。
受控镜面红/绿发光板、roughness=1 哑光面、移动相机均有独立 on/off 捕获。

DDGI 当前更新器只积分 ambient tint 和屏幕空间位置/法线，不读取真实场景辐亮度，
也没有射线可见性、方向性距离矩。红/绿发光板的间接贡献不随颜色改变；
这属于算法能力缺失。初始化/分帧更新稳定性不能替代光照和遮挡验收。
本轮修复 reset 前预算计算顺序、重新启用历史重置以及 intensity 被乘两次的问题。
严格验收脚本可用 `-RequireDdgi` 将未通过验收转为失败退出。

独立 800×600 fixture 的 21 组捕获全部启用同步 validation，没有 ERROR，正常退出。
SSR 红板 on/off MAE=3.11067、绿板=3.04270、移动相机=3.11016；roughness=1 哑光面
MAE=0。接收区域（图像下方 35%，排除直接可见发光板）的反射红/绿增量差 MAE=16.02271。
DDGI 同一区域的红/绿间接增量差 MAE=0，加入遮挡板后仍为 0。
首次全量与 budget=1 分帧初始化 MAE=0；稳态普通更新相邻帧 MAE=0.01457。
严格验收命令退出 1，明确对应 DDGI radiance/visibility 未通过；SSR gate 为 passed。

![真实 HDR 发光体的 SSR](../Logs/BistroCompletion/reflection-final/ssr.png)

## 性能

Release x64，RTX 4090 / Ryzen 7800X3D，1920×1080，关闭 vsync/validation/capture。
每个配置三轮，每轮 1,800 帧，排除前 300 帧，实际每轮 1,499 个完成帧样本。
同时保留 normal / ORM / emission / IBL / GTAO / TAA / Bloom。
下面均是 CPU 观察帧时间；shadowRecordMs 是 CSM CPU 命令录制时间，不是 GPU timestamp。
最终确认使用包含共享深度/UI 同步修复的最新 Release 构建，基线/合批各三轮，合计
8,994 个完成帧样本。七组 GPU Engine 监测样本保留有效实例，外部进程 3D 利用率合计
最高 8.26%；此时用户游戏已结束。两者平均 fence wait 均约 0.002 ms。

| 最新构建，合并场景 | 三轮 P50 范围 ms | 三轮 P95 范围 ms | 平均统计 drawcall | 阴影 drawcall | CSM CPU 录制均值 ms |
|---|---:|---:|---:|---:|---:|
| 原始，2 cascades | 6.384–6.687 | 9.072–9.451 | 9,353 | 6,748 | 2.337 |
| 空间合批，2 cascades | 2.192–2.772 | 2.760–3.681 | 3,196 | 2,356 | 0.757 |

当前视角统计 drawcall 减少约 66%，CSM CPU 录制时间减少约 68%。三轮帧时间存在波动，
报告保留全部范围；不能用某次较快结果推导精确 GPU 加速比例。
最终确认脚本退出 0，证据：`perf-confirmed-final/measurement-status.json`、
`perf-summary.json`、`verification.stdout.txt`、`gpu-engine-monitor.jsonl`。

同构建另有 27 组补充性能运行、40,473 个样本，所有渲染运行正常退出。其旧监控包装脚本
因 `Get-Counter -ErrorAction Stop` 把含失效实例的整组样本丢弃，退出 1：18 组有效监测、
8 组采样失败，有效样本中外部 3D 利用率合计最高 6.89%。该组标为
`completed-with-monitor-gaps`，只作为 CPU 帧时间补充，不能代替上述最终背景负载确认。
监控改为逐实例过滤 Status 后完成上述六组确认，不改 renderer 或丢弃性能轮次。

| 最新构建补测 | 三轮 P50 范围 ms | 三轮 P95 范围 ms | CSM CPU 录制均值 ms |
|---|---:|---:|---:|
| 原始，4 cascades | 7.612–7.724 | 10.993–11.121 | 3.648 |
| 空间合批，4 cascades | 2.561–2.772 | 3.195–4.093 | 1.135 |
| 空间合批 + SSR | 2.214–2.563 | 2.808–3.506 | 0.747 |
| 空间合批 + 当前 DDGI | 2.207–2.646 | 2.839–3.484 | 0.764 |
| 空间合批 + SSR + 当前 DDGI | 2.155–2.840 | 2.691–3.583 | 0.810 |

SSR/DDGI 当前测量波动大于效果开关带来的差异，没有证据用这些 CPU 数据声称精确 GPU
开销。当前 DDGI 的低开销也不代表真实 GI 已实现。补测证据：`perf-uncontended-final/`
的 `measurement-status.json`、`aggregate-metrics.json` 和全部原始帧日志。

以下保留较早的成套数据，采集于最终两处同步依赖修复之前、外部游戏启动之前；
包括合并场景 18 轮和内外景 12 轮，作为历史交叉验证：

| 合并场景 | 三轮 P50 范围 ms | 平均统计 drawcall | 阴影 drawcall | CSM CPU 录制均值 ms |
|---|---:|---:|---:|---:|
| 原始，2 cascades | 6.118–6.351 | 9,353 | 6,748 | 2.063 |
| 空间合批，2 cascades | 2.135–2.187 | 3,196 | 2,356 | 0.692 |
| 原始，关闭阴影 | 4.165–4.205 | 2,605 | 0 | 0 |
| 空间合批，关闭阴影 | 1.487–1.569 | 840 | 0 | 0 |
| 原始，4 cascades | 7.390–7.553 | 15,985 | 13,380 | 3.343 |
| 空间合批，4 cascades | 2.451–2.681 | 5,443 | 4,603 | 1.082 |

该组历史数据中，合批减少约 66% 的 drawcall 与 CSM CPU 录制时间，P50 帧时间下降约 66%。
室内三轮 P50 从 3.044–3.063 ms 降至 0.773–0.775 ms，统计 drawcall 3,282→480；
外景从 2.098–2.278 ms 降至 1.372–1.427 ms，统计 drawcall 3,765→2,458。
四级联优化没有以减少级联数量换取速度：相同级联数、原始/合批输出一致。
方案为按材质/空间单元合并静态网格，并复用阴影材质绑定；没有宣称已经实现 multiDrawIndirect。
透明、非 identity transform、多 LOD、层/属性不兼容的实体保留原单元。
网格合并会放大部分剔除包围盒，当前数据表明收益明显；动态场景和 GPU 时间仍需单独评估。

游戏占用时的一组性能复测不纳入上述表格：OnimushaWotS 于本地 17:49:31 启动，18:06 的
Windows GPU Engine 计数器显示其 3D 利用率 81.91%，NVIDIA-SMI 显示整卡 99%。
复测帧时间 27–31 ms 且主要增加在 fence wait，属于与外部游戏竞争的测量，无法据此
确认或否定 renderer 回归。已关闭本任务启动的测量窗口，保留原始数据并标记 excluded。
没有终止用户游戏。证据：`Logs/BistroCompletion/perf-final/measurement-status.json`。
游戏退出后已完成上述最新构建确认；之前的 30 轮完整材质性能数据采集结束早于游戏启动。

## 重现

```powershell
powershell -File Scripts/Generate-BistroScene.ps1
powershell -File Scripts/Batch-BistroScene.ps1 -CellSize 8
python Scripts/Verify-BistroMaterials.py --require-batched
x64/Release/VulkanDesktop.exe --asset-root D:/Codes/Github/SiriusEngine_VulkanReboot --config Config/engine.bistro.batched.json

& ./Scripts/Verify-Bistro.ps1 -Mode Capture
& ./Scripts/Verify-Bistro.ps1 -Mode Perf -Parts combined -Cases baseline,static-batch,csm4,static-batch-csm4 -Width 1920 -Height 1080 -Frames 1800 -WarmupFrames 300 -Repetitions 3
powershell -File Scripts/Verify-ReflectionAcceptance.ps1 -RequireDdgi
```

证据：`Logs/BistroCompletion/material-corrected/`、`portable-final/`、`perf/`、`perf-parts/`、
`perf-uncontended-final/`、`perf-confirmed-final/`。
严格 DDGI 命令预期失败；不得把 SSR 通过和 DDGI 通过合并为一个成功状态。
最终 CI 与运行检查：

- Debug / Release `Verify-CI.ps1 -ShaderDriftWorkingTree` 退出 0：clang-format、shader IO、
  MSBuild、reflection、working-tree shader drift、GfxTests 通过。
- Debug / Release `Verify-Smoke.ps1` 的 Sponza CPU indirect / GPU cull 均通过。
  修正了 PS 5.1 重定向 native INFO stderr 被误判为终止错误的问题，退出码和日志错误检查保留。
- `Verify-RendererQuality.ps1` 通过：MASK 阴影 10,966 / opaque 21,945 像素，
  batch 与 GPU cull MAE=0，CSM 1/2/4、TAA/Bloom、零曝光回归通过。
- 修复同步 validation 实际发现的共享深度 WAW、UI LOAD 的 RAW 依赖缺失；
  `sync-corrected/` 的原始 all、static-batch all、static-batch GPU cull、batch 四组均无 SYNC-HAZARD。
- 从仓库外目录运行 `Batch-BistroScene.ps1 -Parts Combined -SkipBuild` 通过，
  随后 `-Parts Both` 重新生成三个场景也通过。修正保留透明网格相对路径依赖 caller cwd
  的问题，写场景前检查所有网格/纹理文件。生成 blob/meta、逐材质三角形与透明排序单元
  均完成校验；推荐配置已实际启动和截图，证据在 `portable-final/`。

日志：`Logs/bistro-completion-debug-ci.txt`、`bistro-completion-sync-release-ci.txt`、
`bistro-completion-debug-smoke.txt`、`bistro-completion-release-smoke.txt`、
`bistro-completion-renderer-quality.txt`、`bistro-completion-sync-corrected.txt`、
`bistro-completion-reflection-final.txt`。DDGI 失败数值位于
`Logs/BistroCompletion/reflection-final/acceptance-metrics.json`。
资源与推荐配置证据：`Logs/bistro-batch-portable-final.txt`、
`bistro-material-batch-acceptance-final.txt`、`bistro-portable-final-captures.txt`、
`bistro-portable-final-image-metrics.txt`、`bistro-recommended-config-final.txt`。
