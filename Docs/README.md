# Docs — SiriusEngine / VulkanDesktop

精简后的常青文档索引：

| 文档 | 用途 |
|---|---|
| [`ModernEngineRoadmap.md`](ModernEngineRoadmap.md) | **主文档**：渲染现状审计、实证缺陷清单、现代化分阶段路线图（Phase 0–4）与验证体系 |
| [`EngineArchitecture.md`](EngineArchitecture.md) | 模块分层边界、帧循环数据流与锁定不变量 |
| [`VulkanRhiGuide.md`](VulkanRhiGuide.md) | Vulkan / RHI 抽象层、资源所有权与扩展导读 |
| [`bootstrap.md`](bootstrap.md) | Windows 工具链、构建、Shader 编译与日志排查 |
| [`CLI.md`](CLI.md) | 命令行参数、截帧与独立 tuning 配置参考 |
| [`SceneJSON.md`](SceneJSON.md) | Scene JSON v1 格式规范 |
| [`Platform.md`](Platform.md) | 支持平台约束（Windows x64 / MSVC / MSBuild） |
| [`validation-layers.md`](validation-layers.md) | Khronos Vulkan Validation Layers 配置与排障 |

内部链接校验：`python Docs/tools/check_doc_links.py`
