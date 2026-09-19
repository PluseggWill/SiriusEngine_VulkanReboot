# DDGI 重构与验收 — 2026-09-19

本次将原先的屏幕空间环境色积分器替换为世界空间软件射线 DDGI。
它通过 compute shader 遍历三角形 BVH，不依赖硬件 ray tracing 扩展。
普通材质和 bindless 使用同一套 GI 材质缓存及求交路径。

## 已落地的行为

- LOD0 世界空间 BVH 包含所有不透明/MASK 实体，独立于相机、光栅剔除和当前 raster LOD。
- GPU 将真实 base color、ORM 金属度、HDR emissive 贴图/因子和 opacity 烘焙到材质 atlas；
  保留纹理视图的 sRGB 解码。MASK 按 cutoff 求交，双面规则参与法线和探针分类。
- 每次探针更新发射 64 条球面射线。命中辐亮度来自 emission、经过世界空间遮挡检查的
  太阳光，以及上一轮探针的漫反射反弹；miss 为零，不重复加入 ambient/IBL。
- 辐照度采用 6×6 八面体方向 texel、8×8 含边界 tile；距离一阶/二阶矩采用
  14×14 方向 texel、16×16 含边界 tile。距离归一化到体积对角线后存入 RG16F。
- 延迟着色执行八探针插值、距离矩可见性、表面偏移与法线权重，并应用
  Fresnel、albedo、非金属权重和 1/π。强度只在最终 gather 应用一次。
- 每帧先复制不可变历史 atlas，避免多个 compute workgroup 读写同一轮反馈。
  atlas copy、compute、fragment 访问使用明确同步，probe push constants 为 128 字节。
- 分帧预算从 reset 第一帧生效：未更新探针清零并标记无效，按预算逐步建立覆盖。
  静止/移动相机不会重建世界 BVH 或清空 GI；几何、材质 generation 或 probe counts
  改变会在帧 CPU 准备阶段等待安全点，重建并刷新 descriptor。
- resize 保留 compute pipeline、世界 BVH、材质和探针历史，只重建依赖 framebuffer 的延迟 graphics pipeline。
- `ddgiAutoFitVolume=false` 保留手动 volume；默认开启自动 fit。
  UI 支持切换，配置和 tuning 保存/加载均接通。探针数量限制 X/Y≤16、Z≤32。
- `--lock-camera` 让自动验收忽略真实飞行相机键鼠输入，并保留脚本相机平移。

## 验证

`Scripts/Verify-Ddgi.ps1` 创建隔离 scene/tuning/config，启用 Khronos 同步验证。
26 个运行 case 覆盖发光因子/贴图变色、完全遮挡、屏幕外光源、太阳光反弹、
零光源、零强度、金属、时序、严格预算/收敛、移动相机、Batch、空场景和网格上限。
遮挡 case 与无遮挡 case 使用同一几何边界、同一手动 volume；无遮挡墙使用 alpha=0
的 MASK，所以 blocker gate 不会因为体积变化而误判。接收区域为图像下方 35%，
不包含发光体或墙的直接着色。

16 个门槛全部通过，MAE 单位为 8-bit RGB：

| 项目 | 结果 |
|---|---:|
| 发光因子红/绿对接收面的响应 MAE | 55.85747 |
| 遮挡后响应 MAE / 未遮挡响应比例 | 0.01195 / 0.02140% |
| 发光贴图红/绿响应 MAE | 55.87811 |
| 屏幕外发光体 / 太阳光反弹响应 MAE | 8.65440 / 10.67575 |
| 相机移动时 GI 响应 MAE | 27.87930 |
| 零光源 / 零强度 MAE | 0 / 0 |
| 金属接收面的 GI MAE | 0.00251 |
| Batch 与 bindless MAE | 0 |
| 静止相邻帧 MAE | 0.19645 |
| 分帧预算 64、480 帧后对完整更新参考 MAE | 0.54685 |

严格预算日志为 `updated probes=1 total=640 rays=64`，首帧与完整更新图像有差异，
不会再用一次全量更新伪造分帧初始化等价。移动相机全程只有一次初始 reset。
`Verify-DdgiLifecycle.ps1` 对测试自己创建的 GLFW 窗口执行两次 resize，再按 R
重载红色到绿色场景；全程同步验证无 ERROR，最终绿色参考 MAE=0.96039。
resize 前后保持同一世界缓存，BVH 只在初始加载和场景重载构建，共两次。

Release/Debug CI（含 shader regeneration 一致性和 CPU GfxTests）均通过。
Debug smoke 的 CPU/GPU cull 两条路径均通过；21 个 SSR/旧 DDGI 受控 case 的 SSR
门槛仍通过，MASK/不透明阴影、Batch/GPU cull parity、CSM 1/2/4、TAA/Bloom/零曝光
图像回归通过。Bistro interior/combined 的 baseline、DDGI、全特效共六张同步验证
截图无 ERROR，图像检查显示天花板间接光增加，未见旧版整屏泛白/纯色块。
相对 baseline，室内 DDGI MAE=3.0002，combined MAE=0.4870。

完整数字和截图保存在 `Logs/DdgiRefactor/fixture/acceptance-metrics.json`。
BVH CPU 测试覆盖空场景、最近交点、非均匀/镜像变换、平行射线、距离上限，
并以 160 条斜射线与独立暴力求交交叉验证。

```powershell
powershell -File Scripts/Verify-CI.ps1 -Configuration Release -ShaderDriftWorkingTree
powershell -File Scripts/Verify-CI.ps1 -Configuration Debug -ShaderDriftWorkingTree
powershell -File Scripts/Verify-Smoke.ps1 -Configuration Debug
powershell -File Scripts/Verify-Ddgi.ps1
powershell -File Scripts/Verify-DdgiLifecycle.ps1
powershell -File Scripts/Verify-ReflectionAcceptance.ps1
```

## Bistro 与性能

combined Bistro 的 GI BVH 为 3,747,876 个三角形、1,048,575 个节点、202 个材质；
BLEND 几何不参与本版 GI 求交。BVH 创建和 GPU 上传约 3.8 秒，仅在场景缓存改变时执行。
BVH、材质、探针 atlas 的额外 GPU 分配约 235 MiB，不含原 renderer 资源。
默认更新 64 探针/帧，即 4,096 条 primary rays，另有命中太阳光表面时的遮挡射线。

RTX 4090 / Release / combined 8 m spatial batch / 1920×1080 / no VSync / no validation。
每 profile 三轮，每轮 1,800 帧，剔除前 300 帧；共 13,491 个完成样本。
相机输入锁开启，所有保留样本 shadow draws=2,356，total draws=3,195/3,196。

| Profile | 三轮 P50 (ms) | 三轮 P95 (ms) |
|---|---|---|
| static-batch | 2.203 / 2.117 / 2.181 | 2.850 / 2.529 / 2.749 |
| static-batch-ddgi | 3.385 / 3.559 / 3.250 | 4.544 / 4.591 / 4.289 |
| static-batch-all | 3.570 / 3.312 / 3.301 | 4.558 / 4.403 / 4.397 |

默认 DDGI 的整帧 P50 增量约 1.1–1.4 ms；这是对照整帧时间，未使用 GPU pass timestamp。
后台 GPU 计数器采样 9 次，外部 3D 聚合峰值 19.84%，未达到 20% 排除阈值。
原始样本/运行日志与状态记录保存在 `Logs/DdgiRefactor/perf-locked/`。
先前 `perf-final` 前两次 baseline 因真实输入造成相机/绘制数量变化而排除，
最终结论只使用 `perf-locked` 数据；初测数据不混入最终结果。

截图、同步日志在 `Logs/DdgiRefactor/bistro-sync/`，例如
`interior-static-batch-ddgi-capture-1.png`。CI/smoke/图像回归日志为
`Logs/ddgi-refactor-{release,debug}-ci.txt`、`ddgi-smoke.txt`、
`ddgi-physical-acceptance.txt`、`ddgi-lifecycle.txt`、`ddgi-ssr-regression.txt`、
`ddgi-renderer-quality.txt`，全部成功。

## 当前边界

这是实际漫反射光传播的首个已验收版本。软件 BVH 支持最多 4,194,304 个三角形、
512 个材质，需要每 stage 7 个 storage buffer binding；硬件 RT 不是当前实现。
GI 材质纹理缩减为 64×64，求交使用几何法线；未接入法线贴图细节、透明折射/传输、
原始 analytic lights 或天空的间接反弹，IBL 保持已有路径。
背面命中比例过高的探针被禁用，尚无 probe relocation。
材质热更新和运动几何目前触发完整 BVH 重建，大场景频繁编辑会有停顿；
后续应拆开材质缓存失效与几何更新，并增加 BVH refit/TLAS。
默认大场景网格较稀，室内建议单独设置 volume，提高有效探针密度。
