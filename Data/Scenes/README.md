# Data/Scenes

Scene files for VulkanDesktop (JSON v1). Authoring reference: [`Docs/SceneJSON.md`](../../Docs/SceneJSON.md).

| File | Purpose |
|------|---------|
| [`sponza.json`](sponza.json) | **Default vendored scene** — McGuire Sponza indoor benchmark (used by `Config/engine.json`, `GfxTests`, and `Verify-Smoke.ps1`) |
| `bistro.json` (local, optional) | Large-scene ORCA Bistro import via `setup.ps1 -BistroSourceZip <zip>` · [`Config/engine.bistro.json`](../../Config/engine.bistro.json) |

```powershell
.\x64\Debug\VulkanDesktop.exe --asset-root .
.\x64\Debug\VulkanDesktop.exe --asset-root . --config Config/engine.bistro.json
```
