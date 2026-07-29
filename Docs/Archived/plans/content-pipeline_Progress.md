# Progress: content-pipeline (S10)

**Plan:** [`content-pipeline_Plan.md`](content-pipeline_Plan.md)  
**Started:** 2026-07-24

## 2026-07-24 — kickoff
- **Files:** Plan status → In progress; README Active now WIP pointer
- **Verification:** N/A (docs only)

## 2026-07-24 — §A MeshImport + §B hot reload + §C scripts
- **Files:** `Gfx_MeshBlob.*`, `Gfx_MeshCpu` `.smesh` path, `Tools/MeshImport`, `Util_AssetManifest` hash/bounds verify, material descriptor pool + `ReloadMaterialGpuResources`, Scene panel button, `Import-SponzaMeshes.ps1`, `Fetch-BistroOrca.ps1`, `Generate-BistroScene.ps1`, `Config/engine.bistro.json`, `Data/Models/bistro/CREDITS.md`, `Data/Scenes/sponza_imported.json` + meshes
- **Verification:** `Verify-CI.ps1` exit 0; `Verify-Smoke.ps1` exit 0; `sponza_imported.json` smoke exit 0 — `RESOURCE-TABLE meshes=25 materials=25` (parity vs OBJ Sponza); smesh hash/bounds OK in startup log

## Closeout — 2026-07-24
- **Outcome:** S10 / **G3** MeshImport v0 landed (`.smesh` + offline CLI + manifest hash/bounds). Material hot reload rebuilds Set 1 / textures without mesh teardown. Sponza blob scene dogfoods import path. Bistro ORCA pack is scripted (Fetch + Generate + CREDITS + `engine.bistro.json`); interior JSON is produced locally after `-SourceZip` (NVIDIA portal has no stable anonymous URL) — not in CI.
- **Verification:** `powershell -File Scripts/Verify-CI.ps1` exit 0; `powershell -File Scripts/Verify-Smoke.ps1` exit 0; manual `--scene Data/Scenes/sponza_imported.json --smoke-frames 60` exit 0; log: `OK smesh hash/bounds` ×25, `LoadSceneGpuResources completed`, `Engine exited run loop normally`
- **Deviations:** (superseded 2026-07-29) Bistro interior+exterior DDS import + combined `bistro.json` smoke completed locally; first-machine path is root `setup.ps1`. CI smoke unchanged (`stress.json`).

## Follow-up — 2026-07-29
- **Files:** `setup.ps1` / `setup.cmd`; Fetch/Generate Bistro Both + DDS; bindless 256 / entity slab 8192; transactional material hot reload; gitignore generated Bistro scenes
- **Verification:** combined Bistro smoke `--config Config/engine.bistro.json --smoke-frames 60` exit 0 — `meshes=3653 materials=202 textures=202`, `LoadSceneGpuResources completed`
