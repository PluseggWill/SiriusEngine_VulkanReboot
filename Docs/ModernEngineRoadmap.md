# SiriusEngine 渲染现状与现代化路线图

本文基于对 `master` 代码库与 Shader 的全量静态审计整理，作为当前唯一的**渲染状态总览、缺陷清单与后续演进路线**（替代历史分散的 Sprint 计划与回顾文档）。

架构分层与红线见 [`EngineArchitecture.md`](EngineArchitecture.md)；Vulkan/RHI 实现导读见 [`VulkanRhiGuide.md`](VulkanRhiGuide.md)。

---

## 1. 已落地基线（Implemented）

| 领域 | 当前落地能力 |
|---|---|
| **架构与 RHI** | `App → Gfx（零 vulkan.h）→ Rhi（opaque handles）→ RenderCore（Vulkan 1.2 + VMA）` 硬分层；SoA 场景存储与 `(index, generation)` 句柄；主视图 + PiP 多视图 |
| **现代同步与观测** | 启动能力分级探测（`Vk_DeviceCapabilities`）；每 in-flight frame 独立 GPU timestamp profiler（不阻塞 CPU）；`VK_KHR_synchronization2` + Timeline Semaphore 延迟销毁（`Vk_SubmissionTimeline`） |
| **主渲染管线** | ForwardLit + HybridDeferred（G-Buffer 不透明 + 延迟着色 + 前向透明）；Cook-Torrance GGX 直接光、BaseColor / Normal（含 BC5 双通道与 Y 翻转）/ ORM / AO / Emissive、Alpha Mask；Bindless（`VK_EXT_descriptor_indexing`, 1024 槽）+ Batch 双路径 |
| **阴影与环境** | 1–4 级联方向光 CSM（`sampler2DArrayShadow`、Reverse-Z、3×3 PCF + receiver-plane depth gradient + 级联平滑过渡 + Alpha Mask 镂空）；Split-Sum IBL + Lagarde / Bent-Normal Cone Specular Occlusion |
| **屏幕空间与 GI** | SSAO / HBAO+ / GTAO（半分辨率 + 深度引导上采样 + 时域累积 + Contact Soft Shadow/AO 联合模糊）；软件光追世界空间 DDGI（无栈前序 BVH + 4×48 MiB 分页 + 64×64 材质烘焙图集 + 64 rays/probe + 八面体辐照度/距离矩切比雪夫可见性 + 分帧更新 + 历史快照多反弹） |
| **时域与后处理** | Halton Jitter + TAA（YCoCg 方差裁剪 + Karis 权重 + Catmull-Rom + 深度拒绝 + 运动自适应锐化）；软阈值 Bloom；Reinhard / ACES Tonemap（直出 sRGB swapchain） |
| **内容与验证** | 离线 `MeshImport`（OBJ/glTF/GLB → `.smesh` + 空间合批 + DDS BC1–BC7）；SPIR-V 反射与契约校漂；GPU 截帧与自动化回归脚本 |

---

## 2. 现状缺口与实证缺陷（Half-Done & Wrong）

### 2.1 做了一半（Half-Done）

| 模块 | 当前状态 | 缺失部分 |
|---|---|---|
| **Clustered Deferred** | `Shader/ClusterBuild.comp` 仍是 stub：将全部灯光（上限 8 盏）盲写入每个 cluster；`DeferredLighting.frag` 用常量 `pc.grid.w` 索引深度层 | 真实对数 Z 切片、Cluster AABB 光源剔除；**完全缺少 Point / Spot / Area Light**（仅平行光） |
| **GPU-Driven / Indirect** | `EntityCull.comp` 仅视锥剔除并写 `instanceCount = 0`；`Gfx_SceneDrawRecord.cpp` 仍由 CPU 逐 draw 绑 VB/IB + Set 2 动态 UBO + `drawCount = 1` indirect draw | 全局合并 Mega VB/IB、GPU Stream Compaction、`vkCmdDrawIndexedIndirectCount`（MDI）、Hi-Z 遮挡剔除、GPU LOD |
| **Hi-Z Depth Pyramid** | 每帧完整执行 `DepthPyramid.comp` 构建多级 min-depth 金字塔 | `SsrCommon.glsl::Ssr_TraceHiZ` **未使用 `hiZMaxMip` 与 mip > 0**，仅 `texelFetch(..., 0)` 线性步进 + 二分；遮挡剔除未接入 |
| **Render Graph** | `Gfx_RenderPipeline.cpp` 仅对固定 10 个 Pass 拓扑排序；`Vk_FgBarrierCompiler.cpp` 仅为 3 个手写 legacy barrier 函数 | 声明式资源读写依赖、自动 Synchronization2 barrier 推导/合并、Transient 显存池 Aliasing |
| **异步资源流送** | `Util_WorkerPool`（4 线程解码）+ `Vk_StagingRing`（32 MiB 分块提交）已就位 | `Vk_ResourceTables` 仍在场景加载期同步 `future.get()` 全部 drain，未接入每帧预算队列与边渲染边替换 |
| **DDGI** | CPU 静态平坦三角形 BVH 可用 | 无硬件 RT（TLAS/BLAS 实例化）、动态物体/材质改动需全量重建 CPU BVH、无 Probe Relocation、无解析光源、材质被压至 64×64 |
| **LOD** | CPU 按相机距离 + 滞回切换 mesh ID（`Gfx_Lod.cpp`） | 无屏幕像素误差度量、无 Dither/Crossfade 过渡、无离线自动减面 |

### 2.2 做错的实现与性能反模式（Bugs & Anti-Patterns）

1. **主相机裁剪空间错误（OpenGL `[-1, 1]` 跑在 Vulkan `[0, 1]`）**
   - `Gfx/Gfx_RenderCamera.cpp:69` 调用 `glm::perspective` 且全工程未定义 `GLM_FORCE_DEPTH_ZERO_TO_ONE`，NDC $z \in [-1, 0)$ 被硬件近平面静默裁掉（实际近平面约退至 `~2 * myNear`）。
   - `Gfx/Culling/Gfx_DrawCullSort.cpp:40` 与 `Shader/EntityCull.comp:88` 按 OpenGL 约定提取近平面（`m[3] + m[2]`），与 Vulkan 硬件裁剪面不一致；且主相机使用标准 Z，远景精度浪费（阴影已用 Reverse-Z）。
2. **Instance Slab 上界漏算越界 + 热路径 `unordered_map`**
   - `RenderCore/Vk_FrameDrawPrep.cpp:61` 计算 `slabUpperBound` 时漏加 `myOpaquePass.myDraws.size()`（只加了 Shadow + Transparent），当不透明物体未进入阴影 Pass 时可越界写入。
   - 同文件第 78 行每帧热路径构造/销毁 `std::unordered_map<uint32_t, uint32_t>`。
3. **动态物体 Motion Vector 错误**
   - `Shader/GBuffer.vert:42-43` 缺少 `prevModel` 矩阵，使用 `prevViewProj * currWorldPos` 计算 `outPrevClip`；`Shader/TaaResolve.comp:127-137` 同样用 `currWorldPos` 反投影并拿固定非线性深度阈值 `0.0025` 拒绝历史。移动物体在 TAA / 时域 AO 中必然拖影或误拒。
4. **光学与 PBR 能量错误**
   - `Shader/DeferredLighting.frag:190` 将 **Specular IBL 乘以 `sunShadow`**，阴影区光滑金属反射被错误抹黑。
   - `Shader/DeferredLighting.frag:201` `localProbe` 分支漏乘 `(F * brdf.x + brdf.y)`（且复用全局 `prefilterMap`）。
   - `RenderCore/Vk_IblResources.cpp:17-19` 所有 IBL 贴图（Sky / Irradiance / Prefilter / BRDF LUT）为 **8-bit LDR `R8G8B8A8`**，缺失 HDR 动态范围且 BRDF LUT 精度不足。
   - `Shader/SsrTrace.comp:66,103` 按 `metallic`（并叠乘命中点 `hitMetallic`）压制反射，光滑电介质几乎无法获得 SSR。
5. **关键性能反模式**
   - **全局禁用 Early-Z**：`Gfx/Lighting/Gfx_GBufferPass.cpp:76` 设为 `CullMode::None`，`Shader/GBuffer.frag:50` 用 `if (!gl_FrontFacing && ...) discard;` 模拟背面剔除，且不透明与 Alpha Mask 共用同一含 `discard` 的 PSO。
   - **36 B/px 臃肿 G-Buffer + 冗余深度拷贝**：5 张 Color RT + D32；`WorldPosition (RGBA16F)` 在 `DeferredLighting.frag` 已因 FP16 量化弃用改为深度重建，却仍在写入并拷贝给 SSR 历史；每帧还通过 `vkCmdCopyImage` 将 G-Buffer Depth 全屏拷贝到 Swapchain Depth。
   - **每帧全量 RHI Handle 抖动**：`RenderCore/Vk_ScenePasses.cpp::BuildAdoptedDrawScope` 每帧每个 Pass 堆分配 `vector` 并把全场景 Mesh/Material 临时 Adopt 进 RHI 句柄表，Pass 结束立刻销毁。
   - **Bloom 非对称偏移**：`Shader/BloomBlur.comp:23-27` 在单级半分辨率做 `(-1, 0, +1, +2)` 4-tap 非对称盒滤波，每次 Pass 向右下偏移且半径过小。
   - **显存堆与 Sharing Mode 误用**：`RenderCore/Vk_GpuCull.cpp:70-73` 将 GPU 读写 Indirect/Counter buffer 建在 `CPU_TO_GPU`；`RenderCore/Vk_ResourceContext.cpp:159` 纹理使用 `VK_SHARING_MODE_CONCURRENT`（禁用 GPU DCC 压缩）。
   - **Hi-Z 奇数分辨率不保守**：`Shader/DepthPyramid.comp` 仅做 2×2 `min`，未处理 NPOT 奇数边界，且无 `max` 通道。
6. **Vulkan 规范与契约隐患**
   - **Push Constant 超过 128B 最低保证**：`SsrTrace`（256B）、`ClassicAo`（224B）、`DeferredLighting`（192B）、`HalfResAo`（176B）均未校验 `maxPushConstantsSize` 或回退 UBO。
   - **UBO 字段错位**：`CameraData` 的 `currViewProj` 与 `prevViewProj` 在 `GBuffer.vert` 与 `TriangleFrag_Lit_Bindless.frag` 声明顺序相反。
   - **同步遗留**：`Vk_FgBarrierCompiler.cpp` 仍用旧 `vkCmdPipelineBarrier` 并在 `DepthPyramid`/`SSR` 重复 barrier G-Buffer；Swapchain/Pass 重建仍残留 `vkDeviceWaitIdle`。

---

## 3. 迈向现代实时渲染引擎的演进路线

原则：**先修错止血，再建现代底座，最后扩画质与规模**。每个阶段必须通过自动化验证门槛后才进入下一阶段。

### Phase 0 — 正确性与性能止血（P0，立即执行）

| 任务 | 核心改动 | 验收标准 |
|---|---|---|
| **P0.1 统一 Vulkan ZO + Reverse-Z 相机** | 启用 `GLM_FORCE_DEPTH_ZERO_TO_ONE`，主相机切换 Infinite Reverse-Z；同步修正 `Gfx_DrawCullSort` / `EntityCull.comp` 视锥平面、`TaaResolve` 线性深度比较、`SsrCommon` 深度还原与所有深度清除/比较操作 | 近裁剪面精确等于 `myNear`；CPU/GPU 剔除像素差 0；远景无 Z-fighting；`Verify-RendererQuality` 通过 |
| **P0.2 修复热路径越界与句柄抖动** | 修正 `Vk_FrameDrawPrep::FillInstanceSlab` 上界公式并改用帧复用数组替换 `unordered_map`；持久化场景 Mesh/Material 的 RHI handle，删除 `BuildAdoptedDrawScope` 每帧 Adopt/Destroy | 无越界可能；每帧 Scene Record 零堆分配、零 RHI 句柄表增删 |
| **P0.3 恢复硬件 Early-Z 与 G-Buffer 瘦身** | 拆分 Opaque / AlphaMask 与 SingleSided / DoubleSided PSO，恢复硬件 `CullMode::Back` 并移除不透明 Shader 的 `discard`；删除 `WorldPosition` RT（SSR/AO/TAA 统一由 D32 重建）与深度全屏 `vkCmdCopyImage` | G-Buffer 带宽下降 ≥35%；不透明 Pass 无 `discard`；Sponza GPU Frame Time 显著下降且视觉回归通过 |
| **P0.4 修复光学/动态 MV/规范缺陷** | `ObjectData` 增加 `prevModel` 输出正确动态 MV；移除 `DeferredLighting` 中 `specularEnv * sunShadow` 并补齐 `localProbe` BRDF；SSR 改为按 Fresnel/Roughness 加权并接入真正的 Hi-Z mip 遍历；Push Constant 超 128B 改用 UBO；统一 `CameraData` 声明；GPU Cull buffer 迁回 `GPU_ONLY` | 移动物体 TAA 无拖影；阴影区金属反射正常；光滑电介质 SSR 生效；Validation（含 Sync Validation）零 ERROR |

### Phase 1 — 现代 GPU 底座与真正 GPU-Driven（P1）

| 任务 | 核心改动 | 验收标准 |
|---|---|---|
| **P1.1 Vulkan 1.3 + Dynamic Rendering** | 升级 Vulkan Headers/Device 至 1.3，移除 `VkRenderPass` / `VkFramebuffer` 样板，全面使用 `Synchronization2` | `Vk_FgBarrierCompiler` 彻底退役，无 legacy `vkCmdPipelineBarrier` |
| **P1.2 声明式 Render Graph + Transient Pool** | 按 Pass 声明资源读写与用途，自动推导/合并 Barrier、计算资源生命周期并实现 VMA Transient Aliasing；引入 **Async Compute 队列**重叠 AO/SSR/DDGI/Post | 显存峰值统计可观测且较静态分配下降 ≥30%；Sync Validation 零错误 |
| **P1.3 真正的 GPU-Driven Geometry Pipeline** | 全局 Mega Vertex/Index Buffer + 统一 Per-Draw SSBO（淘汰 Set 2 Dynamic UBO）+ 保守 NPOT Hi-Z（Two-Pass Occlusion Cull）+ GPU Stream Compaction + `vkCmdDrawIndexedIndirectCount`（MDI） | 整场不透明绘制合并为极少 MDI 调用；大场景（Sponza/Bistro）CPU 录制时间 < 0.3 ms，无误剔除 |
| **P1.4 完成帧预算异步流送与多线程录制** | M0.3 闭环：decode/upload 进入渲染帧预算队列 + `UPDATE_AFTER_BIND` Bindless 增量替换；多线程 Frame Prep 与每线程 Command Pool 并行录制 | 场景切换/加载无主线程长卡顿；多线程与单线程输出逐像素一致 |

### Phase 2 — 完整光照、HDR 色彩与材质系统（P2）

| 任务 | 核心改动 | 验收标准 |
|---|---|---|
| **P2.1 完整 Clustered / Forward+ 多光源与局部阴影** | 实现真实对数 Z 切片 + Cluster AABB 剔除；支持 Point / Spot / Area Light 及 Shadow Atlas（后续可演进至 Virtual Shadow Maps） | 支持 ≥256 动态局部光稳定运行；Cluster overflow 可观测 |
| **P2.2 HDR 色彩与现代后处理** | IBL（Sky/Irradiance/Prefilter/BRDF LUT）升级至 `FP16/BC6H`；直方图 Auto-Exposure；多级 Jimenez 13-tap Downsample + Tent Upsample Bloom；AgX / PBR Neutral Tonemap + HDR10/scRGB 输出支持 | 宽半径无偏移 Bloom；HDR 环境高光能量守恒 |
| **P2.3 现代 PBR 与材质扩展** | 离线 MikkTSpace 顶点切线（替代片元导数切线）；多重散射 GGX 能量补偿；扩展 Clearcoat / Sheen / Anisotropy / SSS / Transmission / Decals；PSO 预热与磁盘缓存 | 对齐 glTF 2.0 标准材质球参考；首次加载无明显 PSO hitch |

### Phase 3 — 硬件光追、Visibility Buffer 与 Mesh Shader（P3）

| 任务 | 核心改动 | 验收标准 |
|---|---|---|
| **P3.1 Meshlet + Task/Mesh Shader + Visibility Buffer** | 离线 Meshlet 切分（`meshoptimizer`）；`VK_EXT_mesh_shader` 剔除与光栅化 + Visibility Buffer 替代胖 G-Buffer（保留 MDI 回退） | 与光栅基线像素一致；高面数场景吞吐显著提升 |
| **P3.2 硬件光追与时空去噪** | `VK_KHR_acceleration_structure` + `VK_KHR_ray_query`（BLAS/TLAS 支持动态实例化）替代 CPU 静态 BVH；DDGI Probe Relocation 或 ReSTIR DI/GI；随机粗糙度 RT/SSR 反射 + SVGF/NRD 级时空去噪 | 动态物体/光源实时参与 GI 与反射；Validation Clean |

### Phase 4 — 超分、体积效果与动态世界（P4）

- **超分辨率与动态分辨率**：TAAU / FSR 2–3 / DLSS / XeSS 集成与动态渲染比例缩放。
- **大气、体积与后处理**：体积雾（Froxel）、物理天空与大气散射、景深（DoF）、相机/物体 Motion Blur。
- **动态世界子系统**：骨骼蒙皮动画 / Morph Target（接入 `prevModel`/蒙皮前帧位置驱动 MV）、GPU 粒子、水体反射/折射、CDLOD 地形、高质量透明（OIT/WBOIT）。

---

## 4. 精简综合验证体系

仓库仅保留以下精简且覆盖完整的四层自动化验证入口：

| 层级 | 命令 | 覆盖范围 |
|---|---|---|
| **G0 构建与单测（CI）** | `powershell -File Scripts/Verify-CI.ps1` | `clang-format`、Shader I/O、MSBuild、SPIR-V 漂移、`GfxTests.exe`（含默认场景资产校验、CPU/GPU 剔除一致性、Timeline/StagingRing/Cluster/CSM/RHI 单测） |
| **G1 运行时冒烟（CI）** | `powershell -File Scripts/Verify-Smoke.ps1` | 默认场景 `Data/Scenes/sponza.json` 的 CPU Indirect 与 `--gpu-cull` 双路径完整运行与日志断言 |
| **G2 光栅画质与校验回归** | `powershell -File Scripts/Verify-RendererQuality.ps1` | Vulkan Validation 下验证 Alpha Mask/Opaque 阴影、CSM 1/2/4、Bindless vs Batch 一致性、CPU vs GPU Cull 一致性、TAA/Bloom 与零曝光 |
| **G3 DDGI 物理与同步回归** | `powershell -File Scripts/Verify-Ddgi.ps1` | Sync Validation 下验证 DDGI 发光/变色/遮挡/屏幕外光源/太阳反弹/分帧更新/相机移动/Batch 等物理行为 |

默认场景唯一保留 `Data/Scenes/sponza.json`（`Config/engine.json`）；大场景压测按需使用本地导入的 ORCA Bistro（`Config/engine.bistro.json`）。
