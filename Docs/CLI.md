# VulkanDesktop — 命令行与配置参考

本文档列出 **CLI 参数**、**`Config/engine.json` 字段** 及其优先级。解析实现：`VulkanDesktop/Util/Util_EngineConfig.cpp`。

**优先级（高 → 低）：** 命令行参数 > `engine.json` > 内置默认值。

---

## 快速示例

```powershell
# 默认：读 Config/engine.json，场景 Data/Scenes/sponza.json；Bistro 通过 engine.bistro.json 显式选择。
.\VulkanDesktop.exe

# 指定场景与资源根（cwd 任意）
.\VulkanDesktop.exe --asset-root D:\Code\SiriusEngine_VulkanReboot --scene Data/Scenes/smoke.json

# 开发：关 validation、默认场景加载后主循环至少 6s 后正常退出（验证 UnloadScene）
.\VulkanDesktop.exe --no-validation --smoke-seconds 6

# 查看全部开关
.\VulkanDesktop.exe --help
```

运行时还可在 ImGui **「Scene」** 面板中切换 `Data/Scenes/*.json`（进程内 reload，无需重启），或点 **Reload materials**（仅重建纹理 + Set 1，网格 GPU buffer 不变）。

### MeshImport（离线，S10 / G3）

```powershell
# 构建工具
cmd /c VulkanDesktop\Tools\MeshImport\BuildMeshImport.bat

# OBJ / glTF → .smesh
.\VulkanDesktop\Tools\MeshImport\bin\MeshImport.exe --input mesh.obj --out-dir Data\Models\out --mesh-id demo
.\VulkanDesktop\Tools\MeshImport\bin\MeshImport.exe --batch-obj-dir Data\Models\sponza\parts --out-dir Data\Models\sponza\meshes
.\VulkanDesktop\Tools\MeshImport\bin\MeshImport.exe --verify Data\Models\sponza\meshes\sponza_arch.smesh
.\VulkanDesktop\Tools\MeshImport\bin\MeshImport.exe --input mesh.gltf --out-dir Data\Models\out --tex-max 1024
# DDS: copy as-is, or --tex-max resize via DirectXTex texconv (.tools/DirectXTex/texconv.exe, TEXCONV, or --texconv)

# Sponza blob 场景
powershell -File Scripts/Import-SponzaMeshes.ps1

# 首次机器（工具 + Sponza blobs；可选 Bistro）
powershell -File .\setup.ps1
powershell -File .\setup.ps1 -BistroSourceZip <path\to\Bistro_v5_2.zip>

# Bistro（需本机 ORCA zip；FBX2glTF / texconv 由 setup 拉到 .tools）
powershell -File Scripts/Fetch-BistroOrca.ps1 -SourceZip <path\to.zip>
powershell -File Scripts/Generate-BistroScene.ps1
# Dogfood: --config Config/engine.bistro.json （不进 Verify-Smoke；场景 JSON 本地生成 / gitignore）
```


---

## 命令行参数

| 参数 | 取值 | 作用 |
|------|------|------|
| `--help` / `-h` / `/?` | — | 打印用法到 stderr 并**立即退出**（不创建窗口、不初始化 Vulkan）。 |
| `--config` `<file>` | 路径 | 指定 JSON 配置文件；默认 `<repo>/Config/engine.json`。文件不存在且显式传入 `--config` 时报错。 |
| `--asset-root` `<dir>` | 目录 | **资源根目录**（含 `Data/`、`VulkanDesktop/`）。未指定时：config 里 `assetRoot` 非空则用其值，否则自动向上查找含 `VulkanDesktop.sln` 的目录。 |
| `--scene` `<path>` | 仓库相对路径 | 启动时加载的场景 JSON，默认 `Data/Scenes/sponza.json`（`Config/engine.json` 可覆盖）。仅影响**首次** `LoadSceneResources`；运行中改场景用 ImGui Scene 面板。 |
| `--width` `<n>` | 正整数 | 窗口宽度（像素），覆盖 config。 |
| `--height` `<n>` | 正整数 | 窗口高度（像素），覆盖 config。 |
| `--vsync` | — | 交换链优先 FIFO（垂直同步）。 |
| `--no-vsync` | — | 交换链优先 MAILBOX（更低延迟，可能撕裂）。 |
| `--log-level` `<level>` | `debug` \| `info` \| `warn` \| `error` | 运行时日志最低级别；输出见 `Logs/engine_runtime_log.txt`（或 config 的 `logFile`）。 |
| `--validation` / `--enable-validation` | — | 强制启用 Vulkan 校验层（需已安装，见 [`validation-layers.md`](validation-layers.md)）。 |
| `--no-validation` / `--disable-validation` | — | 强制关闭校验层。 |
| `--demo-rotate` | — | 开启 demo 实体绕 Z 轴旋转（`Gfx_TickDemoSceneTransforms`）。 |
| `--no-demo-rotate` | — | 关闭 demo 旋转（与 `features.demoRotate: false` 默认一致）。 |
| `--lod-enabled` | — | 开启 CPU mesh LOD（draw stream；ImGui **CPU LOD** 为会话覆盖）。 |
| `--no-lod-enabled` | — | 关闭 CPU mesh LOD（与 `features.lodEnabled: false` 默认一致）。 |
| `--smoke-frames` `<n>` | 正整数 | 渲染 **n** 帧后（与 `--smoke-seconds` 同时设置时需**同时**满足）请求关闭，走完整 `UnloadScene` → `Shutdown`。 |
| `--smoke-seconds` `<s>` | 正数 | 场景 `LoadSceneResources` 完成、进入主循环后至少运行 **s** 秒再请求关闭（任务收尾冒烟**推荐**）。 |
| `--perf-log` `<path>` | 文件路径 | 下一帧开始时导出上一完成帧的 JSONL（`schemaVersion` 2：`frameIndex`, `frameMs`, `drawCalls`, `visibleDraws`, `activeViews`, `materialPath`, `workMs`, `presentWaitMs`, `gpuFenceWaitMs`, `shadowDrawCalls`, `shadowRecordMs`）。最后一个无后继帧的样本不导出。时间为 CPU 观察值，不是 GPU timestamp；drawCalls 为计入统计的绘制命令数，GPU cull 的零实例命令也计入。路径相对 asset root；配合 `engine.benchmark.json`（`vsync: false`）。汇总：`Scripts/Perf-JsonlSummary.ps1`。 |
| `--descriptor-layout-mismatch-test` | — | 开发用：在 `InitDeviceLayouts` 后对 Set 2 做一次故意的 `vkUpdateDescriptorSets` 类型不匹配，供 validation 报错（**必须**配合 `--validation`）。 |
| `--renderdoc` | — | 启用 RenderDoc 运行时接入（启动门控）。仅在该参数存在时被动探测已注入进程的 `renderdoc.dll`（`GetModuleHandle`），并启用 draw/pass debug label 输出路径。推荐从 RenderDoc UI 启动程序。 |
| `--gpu-cull` / `--no-gpu-cull` | — | 启用 compute frustum cull → per-entity-slot `VkDrawIndexedIndirectCommand`（`EntityCull.comp`）；默认 **off**。`Verify-Smoke.ps1` 第二遍自动加 `--gpu-cull`（M2 dogfood）；可用 `-SkipGpuCull` 跳过。 |
| `--legacy-direct-draw` | — | 调试用：每 draw `vkCmdDrawIndexed`（非 indirect）；与 `--gpu-cull` 互斥于验收路径。 |

**说明：**

- 未知参数会抛错并退出（`Unknown argument: …`）。
- `--help` 在 `UtilEngineConfig::TryEarlyExitFromCli` 中处理，早于 logger 初始化。
- Debug 构建默认倾向开启 validation；Release 默认关闭，均可被 CLI/config 覆盖。

---

## `Config/engine.json`

路径默认：仓库根下 `Config/engine.json`。所有路径字段通常为**仓库相对路径**，经 `UtilLoader::ResolvePath` 解析。

| 字段 | 类型 | 默认 / 说明 |
|------|------|-------------|
| `assetRoot` | string | 空 = 自动探测仓库根；非空则作为资源根（可为绝对或相对 cwd 的路径）。 |
| `scene` | string | 启动场景，默认 `Data/Scenes/sponza.json`。 |
| `window.width` / `window.height` | number | 窗口尺寸，默认 1600×1200。 |
| `vsync` | bool | 默认 `false`（MAILBOX）；`true` = FIFO 垂直同步。 |
| `logLevel` | string | `debug` \| `info` \| `warn` \| `error`。 |
| `logFile` | string | 可选；空则 `Logs/engine_runtime_log.txt`（相对资源根或仓库）。 |
| `assetVerify` | string | `strict`（缺文件则启动失败）或 `warn`（缺文件 `[STARTUP] WARN` 后继续）。 |
| `enableValidationLayers` | bool | 是否启用 Vulkan validation；可被 CLI 覆盖。 |
| `features.demoRotate` | bool | 默认 `false`；与 `--demo-rotate` / `--no-demo-rotate` 对应（`Gfx_TickDemoSceneTransforms`）。 |
| `features.lodEnabled` | bool | 默认 `false`；CPU draw stream 是否做 mesh LOD；与 `--lod-enabled` / `--no-lod-enabled` 对应；ImGui **Render Debug → CPU LOD** 为会话覆盖。 |
| `features.runtimeMipmap` | bool | 运行时生成 mipmap（纹理加载路径）；默认 `false`。 |
| `renderPreset` | string | 默认 `HybridDeferred`（G-buffer + clustered deferred + transparent forward）。`ForwardLit` / `ForwardLitAlphaClip` 为 Stage 1 回退。CLI `--render-preset` 可覆盖。 |
| `shaderPermutation` | string | 可选；显式 registry 名（如 `lit`）时优先于 `renderPreset`。 |

示例见仓库 [`Config/engine.json`](../Config/engine.json)。

**基准捕获配置（Stage 1 golden / perf）：** [`Config/engine.benchmark.json`](../Config/engine.benchmark.json) — 见 [`forward-stage1.md`](forward-stage1.md) §1。

**可选大型场景（Bistro）：** [`Data/Scenes/bistro.json`](../Data/Scenes/bistro.json) — 本地 ORCA（`setup.ps1 -BistroSourceZip` / Fetch+Generate）；[`Config/engine.bistro.json`](../Config/engine.bistro.json)。缺资产时用 Sponza。

**Sponza（CI / 无 Bistro 时）：** [`Data/Scenes/sponza.json`](../Data/Scenes/sponza.json) — McGuire Crytek Sponza（~25 子网格）；`powershell -File Scripts/Fetch-SponzaMcGuire.ps1`。可选 [`Config/engine.sponza.json`](../Config/engine.sponza.json)。

**压力场景（可选）：** [`Config/engine.stress.json`](../Config/engine.stress.json) + [`Data/Scenes/stress.json`](../Data/Scenes/stress.json) — 河谷聚落，~108 实体、`lodEnabled: true`。**G0-smoke**（`Verify-Smoke.ps1`）仍强制 `sponza.json`（两遍：CPU indirect + `--gpu-cull`），**不依赖** Bistro。最小加载仍可用 [`smoke.json`](../Data/Scenes/smoke.json)。

**HybridDeferred（默认）：** `renderPreset` 为 `HybridDeferred`；bindless + batch 双路径（见 slice 5）。回退 forward：`--render-preset ForwardLit`。batch-only 验证时设 `FORCE_MATERIAL_BATCH=1`（见 [`Platform.md`](Platform.md)）。

```powershell
.\VulkanDesktop.exe --asset-root <repo> --config <repo>\Config\engine.benchmark.json --no-validation
.\VulkanDesktop.exe --asset-root <repo> --config <repo>\Config\engine.stress.json --no-validation --perf-log Logs/perf_stress.jsonl
```

---

## 启动顺序（与参数的关系）

```text
main
  TryEarlyExitFromCli (--help)
  Application::Run
    UtilEngineConfig::Initialize(argc, argv)   ← CLI + engine.json
    UtilLogger::Init
    Gfx_LoadSceneDesc(--scene / config.scene)
    Util_VerifyManifest(..., assetVerify policy)
    InitWindow / InitRenderDevice
    LoadSceneResources(scene)
    loop → Render (+ ImGui Scene 面板可触发 reload)
    UnloadScene → Shutdown
```

---

## 工作目录与 `--asset-root`

| 场景 | 规则 |
|------|------|
| **本地开发**（`x64\Debug`） | 未指定时仍可通过 `VulkanDesktop.sln` 向上探测仓库根（S0 行为；P0 起文档标为 deprecated，建议显式 `--asset-root`）。 |
| **CI / Agent / `Verify-Bootstrap`** | **必须** `--asset-root <repo根>`；见 [`Archived/plans/ci-verification_Plan.md`](Archived/plans/ci-verification_Plan.md) Phase 2–3。 |
| **未来可选** | 环境变量 `SIRIUS_STRICT_ASSET_ROOT=1` 时无 CLI/config 则启动失败（计划项，未实现前勿依赖）。 |

- 日志中 `[CONFIG] assetRoot=…` 可确认解析结果。

---

## Agent / CI 测试

**Canonical:** [`.cursor/rules/vulkan-smoke-test.mdc`](../.cursor/rules/vulkan-smoke-test.mdc) — `Verify-CI.ps1` / `Verify-Smoke.ps1` / G0-validation。

```powershell
powershell -File Scripts/Verify-CI.ps1
powershell -File Scripts/Verify-Smoke.ps1
```

可选 WSI 缩放：`powershell -File Scripts/Verify-ResizeSmoke.ps1`。安装层：[`validation-layers.md`](validation-layers.md)。

---

## 相关文档

| 文档 | 内容 |
|------|------|
| [`.cursor/rules/vulkan-smoke-test.mdc`](../.cursor/rules/vulkan-smoke-test.mdc) | G0 / G0-smoke / G0-validation |
| [`bootstrap.md`](bootstrap.md) | 新机构建 |
| [`SceneJSON.md`](SceneJSON.md) | 场景 JSON |
| [`validation-layers.md`](validation-layers.md) | Validation 安装与开关 |
| [`Archived/plans/ci-verification_Plan.md`](Archived/plans/ci-verification_Plan.md) | CI 设计日志 |

## 可重复截图与视觉回归（2026-09）

- `--capture Logs/frame.png`：从 GPU 读取最终场景颜色、在 ImGui 绘制前保存 PNG；路径相对 asset root。
- `--capture-frame 60`：选择从 1 开始计数的捕获帧，默认 60。配合 `--smoke-frames 62` 保证该帧被执行。
- `--lock-camera`：自动截图/性能验收时忽略真实键鼠的飞行相机输入；仍执行 `--camera-pan-per-frame` 的确定性平移。
- `--camera-pan-per-frame 0.003`：每帧沿世界 X 平移相机 0.003 米，用于可复现的 TAA/SSR 相机运动检查；默认 `0`，范围为 ±0.1 米。
- `--tuning-file <json>`：隔离调参文件，默认为 `Config/user-tuning.json`；读取、保存、重置均使用所选文件。
- 捕获仅支持 RGBA8/BGRA8 交换链，并要求 surface 支持 transfer-source；不支持时明确报错。捕获会等待 GPU，不适合性能测量。
- Post-process 新增 `Bloom soft knee`（0–1），保存在 tuning 的 `post.bloomSoftKnee`；Bloom 从 TAA 输出提取，在曝光之前合成。
- CSM 的 `cascadeCount`、`cascadeSplitLambda`、`cascadeDebugTint` 现在可保存到 tuning 的 `lighting`。

```powershell
powershell -File Scripts/Verify-CI.ps1 -ShaderDriftWorkingTree
powershell -File Scripts/Verify-RendererQuality.ps1
```

工作区模式比较重编译前后产物哈希，适合修改尚未提交时的本地验证；默认 CI 仍对照 Git 版本。
视觉回归默认启用 validation，结果与每个用例的日志保存在 `Logs/RendererQuality/`。
