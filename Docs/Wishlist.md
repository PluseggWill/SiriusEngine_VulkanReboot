# Wishlist — staged backlog (render-first)

**Not the execution queue.** Open `[ ]` only. Queue order: `[Active-Plan.md](Active-Plan.md)`.  
**Doc map:** `.cursor/rules/docs-roadmap-arch-sync.mdc`

**Shipped:** S0–S8, G4, RHI-E4 → `[Archived-Plan.md](Archived-Plan.md)`

**Principle:** **S10 / G3 ✓** → **S10-H clear all content debt** → VFX/env (particles → water → terrain → hair); then scale/geometry. Sim / slice stay **parallel**.

---

## Index
| Sprint              | Theme                        | Deps                               | Status                                  |
| ------------------- | ---------------------------- | ---------------------------------- | --------------------------------------- |
| **S9**              | Temporal (MV + TAA)          | —                                  | **Done → G5** ✓                         |
| **S10**             | **Content pipeline**         | —                                  | **Closed → G3 ✓**                       |
| **S10-H**           | **Clear all content debt**   | S10 / G3 ✓                         | **Next (blocks S11)**                   |
| **S11**             | **GPU particles**            | Depth + FG ✓; **S10-H**            | Open                                    |
| **S12**             | **Water**                    | Transparent + SSR ✓; S9 preferred  | Open                                    |
| **S13**             | Cascaded shadows             | S5 ✓                               | Open                                    |
| **S14**             | **Terrain**                  | S13 CSM preferred                  | Open                                    |
| **S15**             | **Hair / fur**               | G-buffer ✓; S9 preferred           | Open                                    |
| **S16**             | Occlusion + compaction       | S6 / S3 ✓                          | Open                                    |
| **S17**             | Meshlets                     | **G3**; **S10-H**                  | After S10-H                             |
| **S18**             | Mesh shader + GPU mesh       | S17                                | Deferred                                |
| **S19**             | Materials + decals           | G-buffer ✓                         | Open                                    |
| **S20**             | Volumetrics + cinematic post | S7 ✓, **G5**                       | Open                                    |
| **S21**             | Render lab + RHI             | Parallel (not S10 debt)            | Parallel lab / WSI                      |
| **P-Sim / P-Slice** | Simulation / slice           | **G2** ✓                           | Parallel                                |
| **Backlog**         | Unscheduled                  | —                                  | Parking                                 |
---
## S9 — Temporal foundation

*AAA need: shared MV + TAA. **Gate G5** — closed 2026-07-14.* Plan: [`Archived/plans/temporal_Plan.md`](Archived/plans/temporal_Plan.md).

- [x] `temporal_Plan.md`: Halton jitter, history lifetime, disocclusion.
- [x] G-buffer **motion vectors**; consumers: TAA, AO temporal; SSR keeps hit-world × shared prev VP.
- [x] TAA v0.5 + ImGui/preset toggle; MV debug viz (history-weight view optional/deferred).
- [x] Unify temporal AO / SSR history onto shared lifetime (+ AO on shared MV).

**Acceptance (G5):** [x] Camera motion: aliasing ↓ (TAA); stress smoke green; validation layer N/A on close machine.

---



## S10 — Content pipeline *(closed 2026-07-24 → G3 ✓)*

**Plan:** [`Archived/plans/content-pipeline_Plan.md`](Archived/plans/content-pipeline_Plan.md) · DDS: [`Archived/plans/dds-texture-support_Plan.md`](Archived/plans/dds-texture-support_Plan.md)

Shipped: MeshImport `.smesh`, material hot reload, `sponza_imported.json`, root `setup.ps1`. Bistro interior+exterior: local ORCA via `setup.ps1 -BistroSourceZip` (DDS; not in git / not Verify-Smoke).

### S10 follow-up debt → **all in S10-H**

| Priority | Debt | Lands in | Notes |
|----------|------|----------|-------|
| High | DDS reject cubemap/volume/bad headers + bound mip counts | **S10-H** | `Util_DdsDecode` |
| High | BC1 1-bit alpha → `BC1_RGBA_*` (DXT2/4 reject or document) | **S10-H** | After decode harden |
| High | MeshImport normals (inv-transpose) + neg-scale winding | **S10-H** | Reimport if output changes |
| Medium | MeshImport unique ID allocator | **S10-H** | With MeshImport pass |
| Medium | `.smesh` count/index trust + packed LE schema v2 | **S10-H** | May force reimport; unlocks S17/S18 |
| Medium | texconv `CreateProcessW` + unique scratch dir | **S10-H** | MeshImport tooling |
| Medium | Hot-reload refresh sampler `maxLod` | **S10-H** | Runtime / Set 1 path |
| Medium | Bistro Generate unique `%TEMP%` fragment | **S10-H** | Scripts |
| Medium | Sponza Import verify **all** `.smesh` | **S10-H** | Scripts / G0-friendly |
| Low | Tighten `.gitignore` (IDE/build leftovers) | **S10-H** | Repo hygiene |
| Low | Cubemap DDS runtime load | **Backlog** | Feature non-goal of DDS v0 (not a bug debt) |
| — | Bistro scene JSON not in git | **Accepted** | Process: `setup.ps1 -BistroSourceZip` |

---



## S10-H — Clear all content debt *(before S11)*

*Queue #1 on [`Active-Plan.md`](Active-Plan.md). Finish this sprint before S11+ feature work so debt does not compound.*

**Deps:** S10 / **G3** ✓. **Blocks** starting S11 (policy: close S10-H first).

**Ordered steps (suggested):**

1. **DDS decode harden**
   - [ ] `Util_DdsDecode`: reject cubemap / volume / array / `arraySize=0` / bad DX10 dimension; clamp mip count to `1+floor(log2(max(w,h)))`; bound payload vs file size.
   - [ ] BC1 with 1-bit alpha → `VK_FORMAT_BC1_RGBA_*` (`Util_DdsDecode` + `Vk_TextureLoader`); reject or document DXT2/DXT4 premultiplied.
2. **MeshImport + `.smesh`**
   - [ ] MeshImport glTF: inverse-transpose normals; flip winding on negative determinant.
   - [ ] MeshImport collision-free texture/material/mesh ID allocator (sanitized-name clashes).
   - [ ] `.smesh` load: reject oversized counts; validate index range / triangle multiples.
   - [ ] `.smesh` v2 packed little-endian disk structs (`static_assert` sizes; explicit field IO); reimport Sponza (+ local Bistro) after format bump.
   - [ ] MeshImport texconv via `CreateProcessW` + unique scratch dir (no fixed `.texconv_tmp` race).
3. **Runtime + scripts**
   - [ ] After material hot reload, recreate/update shared sampler so `maxLod` matches new mip counts.
   - [ ] `Generate-BistroScene.ps1` unique `%TEMP%` fragment path; clean on exit.
   - [ ] `Import-SponzaMeshes.ps1` verify every `.smesh` (not first-3 sample).
   - [ ] Tighten `.gitignore` for residual IDE/build artifacts if still leaking.

**Acceptance:** [ ] All High+Medium+gitignore checkboxes above done; Verify-CI + Verify-Smoke green; `sponza_imported` (and local Bistro if present) smoke OK after any reimport.

---



## S11 — GPU particles

*AAA need: GPU emitters. Dogfood on S10 rich scene **after S10-H**.*

**Deps:** Depth + FG ✓. **S10-H** (close first).

- [ ] `particles_Plan.md`: SoA buffer, emit/simulate compute, billboard VS/FS.
- [ ] Soft particles vs depth; lit/unlit; additive or sorted v0.
- [ ] Scene JSON emitter; FG after opaque; ImGui debug.
- [ ] Optional: depth collide kill/bounce v0.

**Acceptance:** [ ] ≥1 emitter in rich scene (or Sponza fallback); soft edges; preset on/off; G0-validation clean.

---



## S12 — Water

**Deps:** Transparent + SSR ✓. **S9 preferred**. S10 rich outdoor/courtyard preferred.

- [ ] `water_Plan.md`: plane/mesh; Gerstner or normal scroll v0.
- [ ] Refraction (scene color + depth); absorption; soft shoreline.
- [ ] Reflection: SSR → prefilter; foam v0; sun specular; shadow receive.
- [ ] Scene JSON water flags.

**Acceptance:** [ ] Readable refraction + reflection in dogfood scene; no validation spam.

---



## S13 — Cascaded shadow maps

**Deps:** S5 ✓. **Preferred before S14.** (S10-H BC1 alpha expected already landed.)

- [ ] `csm_Plan.md`: 3–4 cascades, splits, matrix upload.
- [ ] Cascade select + PCF/PCSS v0; debug tint; bias controls.

**Acceptance:** [ ] Near + distant coverage on exterior path; cost documented.

---



## S14 — Terrain

**Deps:** **S13 CSM preferred**. Heightmap PNG/RAW OK without MeshImport; S10 helps props on terrain.

- [ ] `terrain_Plan.md`: heightmap; chunk/clipmap LOD; skirts.
- [ ] Splatmap 2–4 layers; receive CSM + IBL/AO.
- [ ] Scene JSON terrain; debug LOD tint; frustum cull chunks (*Hi-Z later S16*).

**Acceptance:** [ ] Outdoor patch + stable cascades; draw cost in notes.

---



## S15 — Hair / fur *(does not wait for S19)*

**Deps:** G-buffer ✓. **S9 preferred**. S10 helps character mesh import.

- [ ] `hair_Plan.md`: **hair cards** v0; denser strands → Backlog.
- [ ] Kajiya-Kay / Marschner-approx; alpha clip / A2C; shadow receive.
- [ ] Demo prop/character in scene JSON; document G-buffer aniso packing for S19.

**Acceptance:** [ ] Readable aniso highlight; stable under TAA; no validation Errors.

---



## S16 — Visibility (Hi-Z occlusion + compaction)

**Deps:** S6 Hi-Z ✓, S3 GPU cull ✓. Benefits from S10 dense scenes.

- [ ] Hi-Z occlusion for instance AABBs; optional GPU compaction.
- [ ] Stats + on/off preset; debug parity vs CPU.

**Acceptance:** [ ] Cull win on rich/stress scene; no false pop-in on agreed paths.

---



## S17 — Meshlets (M3)

**Deps:** **G3** (S10). **S10-H** (MeshImport / `.smesh` debt cleared).

- [ ] Meshlet builder + asset format + upload + bounds debug.
- [ ] Optional meshlet LOD — *deps: S1 LOD chains*.

**M3 acceptance:** [ ] ≥1 production mesh correct segmentation.

---



## S18 — Mesh shader + GPU mesh tasks (M4–M5)

**Deps:** S17. Task shader → Backlog.

- [ ] Mesh shader probe + G-buffer/deferred parity vs VS.
- [ ] Meshlet frustum → `vkCmdDrawMeshTasksIndirectEXT`.
- [ ] Preset matrix: `Traditional` / `GpuIndirect` / `MeshShader` / `FullGpuMesh`.

**Acceptance:** [ ] Multi-object GPU-driven primary path; CPU record cost stable.

---



## S19 — Advanced materials + deferred decals

**Deps:** G-buffer ✓. Share aniso with S15; do not duplicate.

- [ ] Clearcoat; transmission / glass; emissive → bloom notes.
- [ ] Finish general-material aniso if S15 was hair-only.
- [ ] Deferred decal volumes; depth clip; debug bounds.

**Acceptance:** [ ] Clearcoat + decal + shared aniso; base PBR unchanged when off.

---



## S20 — Volumetrics + cinematic post

**Deps:** S7 ✓; **G5** for MB; S13 helps shafts.

- [ ] Height/exp fog + sun inscatter; optional volumetric shafts.
- [ ] DOF + motion blur (MV); color grading / auto-exposure v0.

**Acceptance:** [ ] Preset toggles; mood pass without validation spam.

---



## S21 — Render lab + RHI WSI *(parallel)*

**Plan:** [`vulkan-rhi-hardening-epic_Plan.md`](vulkan-rhi-hardening-epic_Plan.md) · Records: [`gfx-rhi-pass-migration_Plan.md`](Archived/plans/gfx-rhi-pass-migration_Plan.md) · Ownership: [`gfx-rhi-ownership-completion_Plan.md`](Archived/plans/gfx-rhi-ownership-completion_Plan.md) *(closed 2026-07-24)*

- [x] GPU timestamp query pools、capability tier、frame/pass 性能面板（modernization M0.1）。
- [x] Synchronization2、graphics timeline、按完成值延迟销毁与 upload fence（modernization M0.2）。
- [ ] Presets; benchmark runbook; screenshots; FG transient RT pool.
- [ ] Bindless layout codegen; troubleshooting; licenses.
- [ ] **RHI-D1–D3** WSI path.
- [ ] MSAA vs TAA matrix; SSR follow-ups; pipeline_binary research.

---



## P-Sim — Simulation *(parallel)*

**Deps:** **G2** ✓.

- [ ] Physics / animation / AI min slice (see prior Wishlist detail).
- [ ] GPU skin align with S18 later.

**Acceptance:** [ ] Dynamic prop + skinned clip + chase agent.

---



## P-Slice — Vertical slice extras *(parallel)*

- [ ] HUD; pause / frame advance; controller / game-state / events.
- [ ] Interact / chase — *deps: P-Sim*.
- [ ] Load-smoke scene; missing-asset warn path.

---



## Backlog

- [ ] Multi-threading v1 → MT v2 with S18.
- [ ] Task shader amplification — *post-S18*.
- [ ] RHI-E1 / E2 / E3 / E5; VSM / RT shadows research.
- [ ] Denser strand hair; ocean FFT; virtual texturing terrain.
- [ ] Cubemap DDS runtime load (explicit non-goal of DDS v0; IBL stays face PNG / bake path).
- [ ] San Miguel / additional ORCA packs (Bistro interior+exterior already scripted locally).
- [ ] Editor, networking, non-Windows, navmesh, full BT, audio.

**Accepted process (not a sprint task):** Bistro `bistro*.json` + `imported/` stay gitignored; regenerate via `setup.ps1 -BistroSourceZip`.

**Parking:** property editor; cross-platform windowing; material graph.
