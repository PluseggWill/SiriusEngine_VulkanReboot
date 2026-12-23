# Bistro 本地资源、视觉与性能验收

日期：2026-09-16。结论：资源已补齐，内景、外景、合并场景均可运行；当前硬件的 1080p 性能充裕，但视觉质量验收**未通过**。主要缺陷是材质/灯光导入不完整、TAA 静止抖动，以及被默认粗糙度门限掩盖的 SSR 错误反射。

## 资源与运行

从 [NVIDIA ORCA 官方入口](https://developer.nvidia.com/orca/amazon-lumberyard-bistro) 下载 `Bistro_v5_2.zip`，894,377,473 字节，CC-BY 4.0；许可证与署名保留在本地源包及 `Data/Models/bistro/CREDITS.md`。

SHA-256：`0D50E3C724C6C5DA19F8EB99AD3F53E36FEC37FFA2DF9621F9CCF0603F3934E1`。

| 场景 | 网格/实体 | 材质/运行时纹理 | 三角形 |
|---|---:|---:|---:|
| 内景 | 2,062 | 70 / 70 | 1,046,609 |
| 外景 | 1,591 | 132 / 132 | 2,832,120 |
| 合并 | 3,653 | 202 / 202 | 3,878,729 |

三角形总数与官方说明一致。FBX、原始 DDS、glTF、`.smesh`、DDS 缩至最长边 1024 的运行时资源及三个场景 JSON 均已落地；原始文件保留。目录共约 5.82 GiB，继续遵循已有 Git 忽略规则。Wine 扩展保留源文件，当前导入使用标准 Interior 与 Exterior。

原内景出生点位于建筑外、外景出生点被告示牌遮挡；生成器和本地场景已更新为本次实际检查过的机位。修复了导入脚本把 MeshImport 标准输出混入返回场景对象的问题。

```powershell
# 默认进入合并场景的室内机位；使用独立的验收调参，保留个人设置
.\x64\Release\VulkanDesktop.exe --config Config/engine.bistro.json --tuning-file Logs/BistroAudit/interior-baseline.tuning.json

# 重新生成资源（本地转换结果仍在）
powershell -File Scripts/Generate-BistroScene.ps1
```

## 实际截图

截图来自 GPU readback，1280×720，帧 120，启用 Vulkan validation，不含 ImGui。采用固定机位和独立调参：CSM 2×1024、IBL、GTAO/contact soft、TAA、Bloom、ACES；SSR/DDGI 在基线中关闭，分别与联合开启测试。太阳方向为 `(-0.4,-0.7,1)`，颜色强度 4，曝光 1.2，IBL 强度 1。

外景/合并场景：

![Bistro 合并场景](../Logs/BistroAudit/combined-baseline-capture-1.png)

室内开启 SSR/DDGI 后仍偏暗，玻璃与灯具尚未忠实还原：

![Bistro 室内](../Logs/BistroAudit/interior-all-capture-1.png)

SSR 诊断：只把最大粗糙度从 0.28 放宽到 0.8，墙面、花盆及窗框出现错误条带和重复反射。该设置只写入诊断 profile，没有改变引擎默认值：

![SSR 诊断缺陷](../Logs/BistroAudit/exterior-ssr-wide-gate-capture-1.png)

## 功能结果

完成 46 次脚本化 validation 截图运行，另有机位探查及默认 Bistro 启动检查。全部正常退出，无日志级别 ERROR；这不等价于视觉无误。下面的 MAE 是最终 PNG 的 RGB 平均绝对差，范围 0–255；差异仅证明效果改变了图像。

| 功能 | 观察与证据 | 判定 |
|---|---|---|
| CSM / 遮挡 | 关闭阴影：外景 MAE 40.24，内景 92.61；切换四级后外景 MAE 4.08，阴影正常出现 | 固定机位基础功能通过；移动相机、级联过渡仍未验收 |
| MASK 植被 | 外景 8 个、内景 1 个 MASK 材质；叶片及花朵不是整块矩形，阴影与 CPU/GPU 材质路径一致 | 当前机位通过；名称推断 alpha 模式仍是内容债务 |
| IBL | 开关显著改变漫反射与高光；关闭后会进入环境色回退，亮度不一定降低 | 功能生效；当前照明和材质不适合做物理准确性结论 |
| GTAO / SSAO / HBAO+ | 桌椅、花盆、窗框接触处有可见变化；外景关闭 AO MAE 2.87，改 SSAO/HBAO+ 相对基线 MAE 2.44/2.52 | 功能生效；算法之间的能量/强度尚未标定一致 |
| Contact soft | 外景开关 MAE 0.99，阴影边缘发生变化 | 功能生效，运动和边缘漏光未穷尽 |
| TAA | 明显减少锯齿，但画面变软；外景帧 120→121 MAE 4.1455，20.54% 像素最大通道差 >6；内景 MAE 1.2767，5.03% 像素 >6 | **静止稳定性失败** |
| SSR | 外景默认开关 PNG 完全一致；内景只影响少量低粗糙度物体（MAE 0.0489）；放宽门限后出现明显错误反射 | **未通过**，默认门限隐藏了外景问题 |
| DDGI | 无先前的大面积洗白；外景/内景 MAE 0.1895/0.4899，没有像素最大通道差超过 6 | 运行与初始化通过，不能认定为成熟 GI；当前探针更新仍主要采样屏幕几何并累积环境色 |
| Bloom | 默认阈值下外景变化极弱，内景无变化；阈值降至 0.1 后明确发光，外景 MAE 5.11 | 功能生效；场景缺少正确的发光材质/灯光，不能用默认截图宣称灯具效果合格 |
| GPU cull | 内、外、合并场景与 CPU 路径 PNG 完全一致 | 当前视角正确性通过；性能没有获益 |
| Batch / bindless | 三个场景的最终 PNG 均完全一致 | 当前资源集合与固定机位通过 |
| CSM tint | 单独设置 tint 没有改变正常着色；代码仅在 ShadowMap 调试视图中应用该参数 | 本次没有激活该调试视图，不计为验收通过或渲染错误 |

TAA 对照进一步排除了随机运行差异：重复运行同一个第 120 帧，PNG SHA-256 完全相同；关闭 TAA 时，第 120/121 帧的 PNG 也完全相同。检查的是固定机位，尚未覆盖快速移动、遮挡显露、resize 或切换场景。

完整指标见 [image-metrics.json](../Logs/BistroAudit/image-metrics.json)，原图及逐次日志在 `Logs/BistroAudit/`。相邻帧也来自独立、确定性启动运行，没有用单张图片推断运动拖影。

## 材质与灯光缺口

源包 [README](../Data/Models/bistro/source/Bistro_v5_2/README.txt) 明确约定：`Specular` DDS 的 RGB 分别为 occlusion / roughness / metalness，Normal 使用 DirectX 约定，并提供 Emissive 和场景灯光。当前运行时场景只接入 base color 和标量参数：

- 外景 132 个材质全部变成 roughness≈0.301511、metallic≈0.4；内景也全部 metallic≈0.4，大部分 roughness≈0.301511。转换 glTF 标记 `isTruePBR:false`，这些不是原始 ORM 纹理值。
- SSR 默认 `maxRoughness=0.28`，因此外景全部在粗糙度筛选处退出。提升门限只能用于定位问题，不能替代正确材质。
- 原始法线、ORM、发光贴图和场景灯光未完整进入运行时材质/光照数据。室内缺少应有的灯具照明，玻璃仍为 opaque；不能以“资源文件存在”代替材质还原通过。
- 当前 DDGI 计算主要累积环境色，缺少真实入射辐射/遮挡的完整求解。此次证实未洗白，未证实正确的多次反弹光照。

## 性能

硬件：AMD Ryzen 7 7800X3D、RTX 4090 24 GB，驱动 610.47。Release x64，1920×1080，单视图，关闭 validation、VSync 和截图。`frameMs` 是 CPU 观察到的帧起点间隔；Present 使用无 VSync 配置，FPS 是渲染循环吞吐，不是显示器实际刷新率。

完成 40 次性能运行、34,760 个去除预热后的有效帧样本。功能对照每次 720 帧、丢弃前 120 帧；长测每次 1,800 帧、丢弃前 300 帧，重复三次。

| 场景 / 配置 | 三轮 P50 范围 | 三轮 P95 范围 | 平均 FPS 范围 |
|---|---:|---:|---:|
| 外景基线 | 2.15–2.22 ms | 2.66–3.09 ms | 428–447 |
| 内景基线 | 2.69–2.71 ms | 3.20–3.77 ms | 349–358 |
| 合并基线 | 5.52–5.77 ms | 6.31–7.34 ms | 169–177 |
| 合并 + SSR + DDGI | 5.46–5.57 ms | 6.04–6.19 ms | 176–179 |

这些小差值处于运行波动范围，不能据此断言 SSR/DDGI 加速渲染。尤其外景默认 SSR 已被材质门限筛掉，不能将其耗时当作活跃反射射线追踪的成本。

功能对照中的主要成本（单轮 P50）：

| 配置 | 外景 | 合并 |
|---|---:|---:|
| 基线 | 2.17 ms | 5.51 ms |
| 关闭阴影 | 1.16 ms | 3.29 ms |
| 四级阴影 | 2.94 ms | 7.20 ms |
| GPU cull | 2.40 ms | 5.75 ms |
| 强制 batch | 2.53 ms | 6.28 ms |

当前没有达到 60 FPS 的性能压力，但存在明显的扩展性问题：合并场景每帧约 9,873 条计入统计的 draw 命令、约 2,605 个主视图可见对象；阴影重复提交占比很高。CPU 工作时间接近整帧时间，三轮长测 fence 等待接近零，GPU 利用率采样峰值 57%，说明当前更像 CPU 提交受限。GPU cull 仍保留逐实体 indirect 提交，未完成可见列表压缩/多绘制合并，因此这里没有带来加速。

整个采样窗口的显卡总占用 3,371–4,550 MiB、温度 42–56°C；包含桌面和其他应用，不是引擎专属显存统计。未实现每个 pass 的 GPU timestamp，以上差分不能作为精确 GPU pass 耗时。只覆盖本机固定机位，不代表其它显卡或整场景漫游性能。

证据：[外景对照](../Logs/BistroAudit/perf-exterior-summary.json)、[内景对照](../Logs/BistroAudit/perf-interior-summary.json)、[合并对照](../Logs/BistroAudit/perf-combined-summary.json)、[三轮基线](../Logs/BistroAudit/repeat1080/perf-exterior-interior-combined-summary.json)、[三轮联合功能](../Logs/BistroAudit/repeat1080/perf-combined-summary.json)、[GPU 采样](../Logs/BistroAudit/repeat1080/gpu.csv)。

## 复现与后续

```powershell
powershell -File Scripts/Verify-Bistro.ps1 -Mode Capture
powershell -File Scripts/Compare-BistroCaptures.ps1
powershell -File Scripts/Verify-Bistro.ps1 -Mode Perf -Width 1920 -Height 1080
```

本次修正了性能日志的记录时机：在下一帧开始、计数器清零前导出上一帧数据，修复 drawCalls 恒为 0；新增 CPU work / present / fence 分解，并取消每帧强制磁盘 flush。JSONL 升级为 schema 2；结束进程前最后一个没有后继帧的样本不导出。

Debug/Release 构建、格式检查、GfxTests 与工作区着色器一致性检查均已通过；最终日志为
[bistro_final_ci.txt](../Logs/bistro_final_ci.txt)。构建前另补齐 Windows `ReplaceFile` 错误 1175
的有限重试，并通过文件占用回归。报告链接、46 个截图产物及全部运行日志的 ERROR 扫描已检查。

优先级：

1. 修复 ORM/normal/emissive/灯光/透明材质导入，恢复 Bistro 的材质语义。
2. 为 TAA 建立连续帧与运动回归，修复静止抖动；SSR 验证真实低粗糙度材质、命中和历史拒绝。
3. 减少 CSM 提交开销，为 GPU cull 加可见列表压缩/批量绘制，增加 per-pass GPU timestamp。
4. 再验收 DDGI 的真实间接光效果，并扩展分辨率、漫游、resize、多显卡覆盖。

本轮没有将上述视觉缺陷隐藏为“通过”，也没有为了让截图变化而修改引擎 SSR/Bloom 默认参数。
