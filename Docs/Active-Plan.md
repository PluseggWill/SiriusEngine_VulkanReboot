# Active Plan — SiriusEngine / VulkanDesktop

**Only open `[ ]` / queue / gates.** Detail tasks: [`Wishlist.md`](Wishlist.md).  
**Doc map:** `.cursor/rules/docs-roadmap-arch-sync.mdc` · **History:** [`Archived-Plan.md`](Archived-Plan.md) · **Policies:** [`EngineArchitecture.md`](EngineArchitecture.md)

Done → Archived-Plan stub; no `[x]` here.

**Pivot (2026-07):** Render-first. **S10 / G3 ✓** → **S10-H clear all content debt** → **S11** particles → water → CSM → terrain → hair → scale/geometry.

**Inserted (2026-08-03):** **FND render-foundation hardening** (arch review P0–P3) lands **before S10-H** — plan: [`render-foundation-hardening_Plan.md`](render-foundation-hardening_Plan.md).

---

## Queue (execution order)

| # | Sprint | Focus | Blocked by | Unlocks |
|---|--------|--------|------------|---------|
| **0** | **FND** | **Render-foundation hardening** (Rhi handles/surface, geometry→Gfx, layout tracker, hygiene) | — | Solid RenderCore/Rhi/Gfx base for S10-H+ |
| **1** | **S10-H** | **Clear all S10 content debt** | **FND**; S10 / G3 ✓ | Clean MeshImport/DDS/scripts before S11+ |
| **2** | **S11** | **GPU particles** | Depth + FG ✓; **S10-H** | Soft FX / emitters |
| **3** | **S12** | **Water** | Transparent ✓, SSR ✓; S9 ✓ | Reflections / refraction |
| **4** | **S13** | Cascaded shadows | S5 ✓ | Outdoor; **S14** terrain · *also in* [`bistro-quality-dogfood_Plan.md`](bistro-quality-dogfood_Plan.md) **W3** |
| **5** | **S14** | **Terrain** | S13 CSM preferred | Large outdoor scenes |
| **6** | **S15** | **Hair / fur** | G-buffer ✓; S9 ✓ | Strand/card look; early aniso |
| **7** | **S16** | Occlusion cull + compaction | S6 Hi-Z ✓, S3 cull ✓ | Dense scenes |
| **8** | **S17** | Meshlets | **G3** ✓; **S10-H** | S18 |
| **9** | **S18** | Mesh shader + GPU mesh | S17 | Full GPU-driven path |
| **10** | **S19** | Advanced materials + decals | G-buffer ✓ | Clearcoat / transmission / decals |
| **11** | **S20** | Volumetrics + cinematic post | S7 ✓, **G5** ✓ | Mood / DOF / MB |
| — | **S21** | Render lab + RHI WSI *(parallel)* | — | Measurement / WSI |
| — | **P-Sim** | Physics / anim / AI *(parallel)* | **G2** ✓ | Slice interactivity |

**Portable default:** `Data/Scenes/sponza.json` (`Config/engine.json`). **Optional Bistro:** `Config/engine.bistro.json` requires local ORCA via `setup.ps1 -BistroSourceZip …` or Fetch+Generate; `sponza_imported.json` remains available. **CI / Verify-Smoke:** `sponza.json` + `stress.json` (**unchanged** — Bistro not vendored).

**WIP quality epic:** [`bistro-quality-dogfood_Plan.md`](bistro-quality-dogfood_Plan.md) — world-space DDGI
radiance/visibility verified ([report](DdgiRefactor-2026-09-19.md)); original analytic-light import,
faster dynamic GI updates, relocation and wider hardware coverage remain.
Material/temporal/submission acceptance history is indexed in [`Archived-Plan.md`](Archived-Plan.md).

---

## Dependency graph

```mermaid
flowchart TB
  S9done[S9 Temporal / G5 — done]
  S10[S10 Content pipeline]
  G3{G3 MeshImport}
  FND[FND Render-foundation hardening]
  S10H[S10-H Clear all content debt]
  S11[S11 GPU particles]
  S12[S12 Water]
  S13[S13 CSM]
  S14[S14 Terrain]
  S15[S15 Hair / fur]
  S16[S16 Occlusion]
  S17[S17 Meshlets]
  S18[S18 Mesh shader + GPU mesh]
  S19[S19 Materials + decals]
  S20[S20 Volumetrics + cinematic]
  OwnDone[gfx-rhi-ownership — done]
  S21[S21 Lab + RHI]

  OwnDone -.->|done| S10
  FND --> S10H
  S9done --> S12
  S9done --> S15
  S9done --> S20
  S10 --> G3
  G3 --> S10H
  S10H --> S11
  S10H --> S17
  S10 -.->|rich scenes| S11
  S10 -.->|rich scenes| S12
  S10 -.->|rich scenes| S14
  DepthFG[Depth + FG — done] --> S11
  TransSSR[Transparent + SSR — done] --> S12
  S5done[S5 shadow — done] --> S13 --> S14
  GBdone[G-buffer — done] --> S15
  GBdone --> S19
  S6done[S6 Hi-Z — done] --> S16
  S3done[S3 GPU cull — done] --> S16
  G3 --> S17 --> S18
  S7done[S7 Post — done] --> S20
  S13 -.-> S20
```

**Next:** **FND** render-foundation hardening (arch review 2026-08-03: P0 robustness → Rhi surface → geometry→Gfx migration → hygiene; full task list in the epic plan). **Then S10-H** — clear **all** remaining S10 content debt (DDS / MeshImport / `.smesh` / scripts / hot-reload sampler / gitignore), then **S11**. Do not start S10-H / S11+ feature work until FND closes.

**Parallel OK:** S21 lab RHI (unrelated to S10 debt) ∥ S10-H; after S10-H: S11 ∥ S13; S16 ∥ S15; P-Sim ∥ anything.

---

## Gates

| Gate | Criteria | Unlocks |
|------|----------|---------|
| **G0** ✓ | `Verify-CI.ps1` green | Merges |
| **G1** ✓ | CPU vs GPU cull parity | (historical) |
| **G2** ✓ | P4 vertical slice v0 | P-Sim |
| **G3** ✓ | [`content-pipeline_Plan.md`](Archived/plans/content-pipeline_Plan.md) §A MeshImport v0 + `sponza_imported.json`; Bistro via `setup.ps1 -BistroSourceZip` (DDS) | **S17** meshlets; preferred dogfood for S11–S15 |
| **G4** ✓ | Stage 2 hybrid acceptance | (historical) |
| **G5** ✓ | S9: MV + TAA v0.5; shared temporal consumers; stress smoke green | Prefer before S12 polish / S20 |

Pass topology: [`EngineArchitecture.md`](EngineArchitecture.md) §7.

---

## Hardening index (open only)

| # | Landing | Where | Plan |
|---|---------|-------|------|
| — | **FND** render-foundation hardening | **#0 — before S10-H** | [`render-foundation-hardening_Plan.md`](render-foundation-hardening_Plan.md) |
| — | **PBR** lighting realism hardening | S19/S20 reference epic | [`pbr-lighting-realism-epic_Plan.md`](pbr-lighting-realism-epic_Plan.md) |
| — | **S10-H** clear **all** S10 content debt | **#1 — after FND** | [`Wishlist.md`](Wishlist.md) §S10-H |
| 18 | Bindless layout codegen | S21 | shader-bindless-policy maint |
| 41 | WSI maintenance1 | **S21** | vulkan-rhi-hardening §RHI-D |

**Bindless maint:** [`shader-bindless-policy_Plan.md`](Archived/plans/shader-bindless-policy_Plan.md) before changing scene passes / bindless / lit shaders.

**Validation:** [`SprintOutcomeValidation.md`](SprintOutcomeValidation.md).

---

## Closed (pointer)

S0–S8, G4, RHI-E4, P0–P4 → [`Archived-Plan.md`](Archived-Plan.md) · [`Archived/plans/`](Archived/plans/)
