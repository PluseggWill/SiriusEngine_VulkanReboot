# VulkanDesktop (SiriusEngine)

Vulkan 实时渲染引擎。

- 渲染现状、缺陷审计与现代化路线图：[`Docs/ModernEngineRoadmap.md`](Docs/ModernEngineRoadmap.md)
- Vulkan / RHI 导读：[`Docs/VulkanRhiGuide.md`](Docs/VulkanRhiGuide.md)
- 架构分层与红线：[`Docs/EngineArchitecture.md`](Docs/EngineArchitecture.md)

## 快速开始（Windows x64）

依赖 **Visual Studio 2022**（C++ 桌面开发 / v143）与本地 **Vulkan SDK**（版本固定在 `Config/vulkan-sdk-version.txt`，运行 `setup.ps1` 或 `Scripts/Ensure-VulkanSdk.ps1` 自动安装/对齐）；仓库自带 GLFW、GLM、VMA、ImGui 等第三方库。详见 [`Docs/bootstrap.md`](Docs/bootstrap.md) 与 [`Docs/CLI.md`](Docs/CLI.md)。

```powershell
# 1. 可选：拉取离线工具与默认资产（可选传入 -BistroSourceZip 导入 ORCA Bistro）
powershell -ExecutionPolicy Bypass -File .\setup.ps1

# 2. 编译并运行 G0 CI 校验（clang-format + MSBuild + shader drift + GfxTests）
powershell -File Scripts/Verify-CI.ps1

# 3. 运行默认场景（Data/Scenes/sponza.json）
.\x64\Debug\VulkanDesktop.exe --asset-root .
```

## 综合验证套件

| 脚本 | 覆盖范围 |
|---|---|
| `Scripts/Verify-CI.ps1` | 格式、Shader I/O、MSBuild、SPIR-V 漂移、`GfxTests.exe` |
| `Scripts/Verify-Smoke.ps1` | 默认场景 `sponza.json` 的 CPU Indirect 与 `--gpu-cull` 运行时冒烟 |
| `Scripts/Verify-RendererQuality.ps1` | Validation 下验证 MASK/Opaque 阴影、CSM 1/2/4、Bindless/Batch 一致性、GPU Cull 一致性、TAA/Bloom 与曝光 |
| `Scripts/Verify-Ddgi.ps1` | Sync Validation 下验证 DDGI 发光/变色/遮挡/太阳反弹/分帧更新/相机移动等物理回归 |

## 调试相机

`W/S/A/D` 水平移动 · `Q/E` 垂直升降 · 按住 **右键** 拖动视角。Validation 层配置见 [`Docs/validation-layers.md`](Docs/validation-layers.md)。
