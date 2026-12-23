# Epic Plan: pbr-lighting-realism-epic

**Status:** Planned (2026-08-05)  
**Scope:** VulkanDesktop lighting realism hardening: PBR material inputs, color management, HDR IBL, tone mapping, shadows, reflections, GI, multi-light support, diagnostics, and validation scenes.  
**Related:** [`Active-Plan.md`](Active-Plan.md) S13/S19/S20 queue · [`EngineArchitecture.md`](EngineArchitecture.md) · [`SceneJSON.md`](SceneJSON.md) · [`shadow-hardening-epic_Plan.md`](shadow-hardening-epic_Plan.md) · closed [`Archived/plans/s4-pbr-gbuffer_Plan.md`](Archived/plans/s4-pbr-gbuffer_Plan.md) · closed [`Archived/plans/s5-ibl-shadows_Plan.md`](Archived/plans/s5-ibl-shadows_Plan.md) · closed [`Archived/plans/specular-ibl-stack_Plan.md`](Archived/plans/specular-ibl-stack_Plan.md) · closed [`Archived/plans/ddgi-lighting-epic_Plan.md`](Archived/plans/ddgi-lighting-epic_Plan.md)

## Naming

- **Epic ID:** `PBR-*` task codes below.
- **Vibe kickoff:** split one track/task at a time into `Docs/{task-name}_Plan.md` + `_Progress.md` if execution grows beyond a single PR. This epic remains the design reference.
- **Feature name:** PBR realism means the whole pipeline is physically plausible enough to be calibrated: material data, texture color space, BRDF, IBL, exposure, tone mapping, shadows, reflections, and GI must agree. A GGX shader alone is not enough.

## Executive Summary

Source: lighting implementation review (2026-08-05). The current shader core is not classic Blinn/Phong. `PbrDirect.glsl` implements a Cook-Torrance GGX metallic/roughness BRDF, deferred lighting consumes split-sum IBL, and the frame has shadow, AO, SSR, bloom, TAA, and DDGI-like passes. The visual issue is therefore not that the direct BRDF is fundamentally wrong. The realism gap comes from incomplete material inputs, low-dynamic-range IBL storage, simplified tone mapping/color management, non-physical light units, approximate GI/reflection paths, and limited shadow quality.

Current high-impact gaps:

| Area | Current assessment | Epic track |
|------|--------------------|------------|
| Material inputs | GBuffer mostly uses baseColor texture plus scalar roughness/metallic; no normal map, metallic-roughness/ORM, occlusion, emissive in the runtime material contract | **B** |
| Color/HDR | HDR scene buffer exists, but IBL irradiance/prefilter are loaded as 8-bit UNORM and tone mapping is a small Reinhard/ACES fit | **C**, **D** |
| IBL correctness | Split-sum IBL exists, but environment dynamic range and roughness-aware Fresnel/probe visibility need hardening | **C**, **F** |
| Shadow realism | Directional shadow is currently addressed by separate shadow-hardening epic; PBR acceptance must integrate those results | **E** |
| Reflections | SSR exists but is screen-space only; local reflection probe reuses distant prefilter cubemap instead of captured local probes | **F** |
| GI | `DdgiProbeUpdate.comp` is an ambient/GBuffer sampling approximation, not ray/probe radiance injection with directional irradiance | **G** |
| Lights | Cluster path currently exposes directional sun only (`kMaxLights = 1u`) and cluster build assigns all active lights to all clusters | **H** |
| Diagnostics | No complete PBR debug/calibration view set for albedo/metallic/roughness/F0/IBL/direct/tone-map separation | **A** |

**Goal end-state:** The engine can load representative glTF PBR assets with normal/ORM/emissive inputs, light them with HDR environment maps and calibrated sun/local lights, tone-map them with stable and natural color response, and expose debug views that isolate material, lighting, reflection, shadow, GI, and post-process issues. Realism improvements are accepted through calibration scenes, reference comparisons, and validation/smoke gates rather than ad-hoc slider tuning.

## Current Contract Snapshot

| Layer | Current implementation | Risk |
|-------|------------------------|------|
| Direct BRDF | `PbrDirect.glsl` uses GGX NDF, Smith geometry, Schlick Fresnel, metallic workflow | Good base, but direct-only correctness cannot compensate for missing inputs |
| GBuffer material | `GBuffer.frag` / `GBufferFrag_Bindless.frag` output albedo, metallic, world normal, roughness | No texture-driven microdetail or material variation beyond base color |
| Material import | MeshImport reads glTF base color factor/texture plus scalar metallic/roughness | Drops core PBR texture channels from glTF assets |
| IBL storage | `Vk_IblResources.cpp` uses `R8G8B8A8_SRGB` sky and `R8G8B8A8_UNORM` irradiance/prefilter | HDR highlights and natural environment luminance are clamped/quantized |
| Tonemap | `Tonemap.frag` has Reinhard and simple ACES fit | No auto exposure, white balance, color grading, or neutral glTF reference mode |
| Shadow | Single directional shadow path and 3x3 PCF in current PBR sampling | Large scenes and contact quality depend on separate CSM/shadow hardening |
| SSR | `SsrTrace.comp` traces screen-space hits and falls back to albedo/history | Missing off-screen/local captured reflection data |
| Local probe | Deferred shader has parallax-box math but reuses global prefilter cubemap content | Parallax direction may be corrected, but reflected content is not local |
| DDGI | Probe update samples screen GBuffer and ambient tint | Not true multi-directional, visibility-tested indirect radiance |
| Cluster lights | `Gfx_ClusterLighting::kMaxLights = 1u`; build shader is all-lights-to-all-clusters stub | Cannot evaluate multi-light scenes or local lights physically |

## Non-goals

- Full path tracing, offline renderer parity, or a physically exact spectral pipeline.
- Replacing the existing hybrid deferred architecture or Rhi/RenderCore separation.
- Shipping Vulkan ray tracing as a hard dependency in the first landing. Ray tracing can be an optional GI/probe backend later.
- Replacing all existing art tuning at once. Defaults should improve, but legacy scenes should still run through compatibility settings during migration.
- Solving CSM implementation details inside this epic. Shadow implementation tasks live in [`shadow-hardening-epic_Plan.md`](shadow-hardening-epic_Plan.md); this epic consumes that result as a realism dependency.
- Complete glTF extension coverage in v1. Clearcoat, sheen, transmission, anisotropy, volume, and specular are follow-ups after core material correctness.

## Hard Requirements

| ID | Requirement |
|----|-------------|
| PBR-R1 | Base color and emissive textures must be sampled as sRGB; normal/ORM/metallic/roughness/occlusion textures must be sampled as linear data. |
| PBR-R2 | Runtime debug views must prove whether a visual issue comes from material, direct light, IBL, shadow, reflection, GI, or tone mapping. |
| PBR-R3 | Any new material channel must work in bindless and non-bindless paths or be explicitly gated with a documented fallback. |
| PBR-R4 | Deferred and forward lit paths must remain contractually consistent for shared material features. |
| PBR-R5 | IBL irradiance/prefilter resources must not clamp physically meaningful HDR values after Track C. |
| PBR-R6 | Tone mapping must define whether shader output is linear or encoded and must match swapchain format behavior. |
| PBR-R7 | Specular IBL must not be multiplied by directional sun shadow. Use AO/specular occlusion/probe visibility for environment visibility. |
| PBR-R8 | All lighting changes must keep validation layers clean and preserve `Verify-CI.ps1` / smoke profiles. |
| PBR-R9 | New expensive features must be opt-in or quality-profile controlled and must expose measurable cost. |
| PBR-R10 | Calibration scenes and reference captures are part of acceptance, not optional polish. |

## Target Runtime Contract

| Layer | Rule |
|-------|------|
| Material model | Core glTF metallic-roughness: baseColor, normal, metallicRoughness or ORM, occlusion, emissive, alpha mode. |
| Texture color space | Loader/manifest stores intended color space per texture; name heuristics are fallback only. |
| GBuffer | Stores or derives baseColor, world normal, roughness, metallic, material AO, emissive, and material flags with documented packing. |
| Direct light | GGX direct BRDF remains shared; point/spot/area extensions use physically meaningful attenuation and units. |
| IBL | HDR sky/irradiance/prefilter, GGX mip chain, BRDF LUT, roughness-aware Fresnel, and clear separation of diffuse/specular intensity for debugging. |
| Exposure | Manual exposure remains available; auto exposure uses log luminance/histogram with EV clamp and temporal adaptation. |
| Tone map | At least one neutral reference mode for glTF/PBR validation plus one filmic/artistic mode such as AgX. |
| Shadows | CSM/bias/filtering from shadow epic feed direct sun visibility only; environment visibility uses AO/specular occlusion/probe visibility. |
| Reflections | Reflection stack order is SSR hit -> local captured probe -> global IBL, with confidence based on roughness, screen edge, ray length, and visibility. |
| GI | DDGI/probe contribution is based on visibility-tested radiance, not ambient tint only, once Track G lands. |
| Diagnostics | Debug UI shows material channels, HDR luminance, IBL terms, direct terms, reflection confidence, GI, and post source/tone-map state. |

## Dependency Graph

```mermaid
flowchart TB
  A1[PBR-A1 calibration scenes]
  A2[PBR-A2 debug views]
  A3[PBR-A3 immediate correctness fixes]
  B1[PBR-B1 material schema]
  B2[PBR-B2 ORM/MR textures]
  B3[PBR-B3 normal maps]
  B4[PBR-B4 emissive/material AO]
  C1[PBR-C1 HDR IBL formats]
  C2[PBR-C2 IBL bake/import]
  C3[PBR-C3 IBL shader hardening]
  D1[PBR-D1 tone-map modes]
  D2[PBR-D2 auto exposure]
  D3[PBR-D3 grading controls]
  E1[PBR-E1 shadow integration]
  F1[PBR-F1 captured local probes]
  F2[PBR-F2 reflection stack blend]
  G1[PBR-G1 real probe GI backend]
  H1[PBR-H1 light contract]
  H2[PBR-H2 clustered local lights]
  I1[PBR-I1 gates/docs]

  A1 --> A2
  A2 --> A3
  A2 --> B1
  B1 --> B2
  B1 --> B3
  B2 --> B4
  B3 --> B4
  A1 --> C1
  C1 --> C2
  C2 --> C3
  C3 --> D1
  D1 --> D2
  D2 --> D3
  E1 --> I1
  C3 --> F1
  B4 --> F2
  F1 --> F2
  C3 --> G1
  B4 --> G1
  H1 --> H2
  H2 --> I1
  F2 --> I1
  G1 --> I1
  D3 --> I1
```

**Parallel OK:** A1/A2 can run with B1 schema design. C1 HDR resource work can run before full material support. D1 tone-map mode work can begin after A1 has calibration content. E1 follows shadow-hardening progress. G1 should wait until material and HDR IBL contracts are stable.

---

## Track A - Baseline, Diagnostics, And Immediate Correctness (P0)

**Why first:** Without calibration content and debug views, all later improvements risk becoming subjective slider tuning.

### PBR-A1 - PBR Calibration Scene And Reference Captures

**Problem:** There is no single scene that proves material response, IBL response, exposure, and tone-map behavior against known inputs.

**Touch:**

- `Data/Scenes/` - new calibration scene JSON and asset references.
- `Data/Textures/` or generated test assets - gray card, Macbeth-like swatches, roughness/metallic ramps, neutral normal maps.
- `Docs/SceneJSON.md` - document any new material scene fields from Track B.
- `Scripts/` - optional capture helper if existing smoke capture infrastructure exists.

**Steps:**

1. Create a calibration scene with a material sphere grid: metallic on one axis, roughness on the other.
2. Add large diffuse planes with known base colors: 18% gray, white, black, saturated red/green/blue.
3. Add chrome, rough metal, dielectric plastic, ceramic, wood-like roughness variation, and emissive swatches once Track B supports them.
4. Use one neutral HDRI environment and one high-contrast outdoor HDRI for comparison.
5. Save reference screenshots from current engine before modifications and update baselines after each accepted track.
6. Add a short manual checklist: no double gamma, no clipped IBL highlight after HDR IBL, roughness ramp behaves monotonically, metallic ramp removes diffuse.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| A1-V1 | A calibration scene can be launched from config/CLI without touching stress CI defaults. |
| A1-V2 | The scene contains visible roughness and metallic gradients using engine material data, not shader constants. |
| A1-V3 | Baseline captures exist for manual comparison before Track B/C/D changes. |
| A1-V4 | Documentation identifies which reference viewer/settings are used for comparison, for example Khronos glTF Sample Viewer or Filament. |

**Risk:** Reference viewers may use different HDRI/exposure defaults. Treat comparison as trend/shape validation unless exact assets/settings are identical.

---

### PBR-A2 - PBR Debug Views And Term Isolation

**Problem:** Current debug views cover depth/normal/shadow/AO/DDGI/motion vectors, but not enough material and lighting terms to diagnose PBR correctness.

**Touch:**

- `VulkanDesktop/Shader/DeferredLighting.frag`
- `VulkanDesktop/Shader/TriangleFrag_Lit*.frag`
- `VulkanDesktop/Util/Util_RenderDebugPanel.*`
- `VulkanDesktop/App/DebugOverlay.cpp`
- `VulkanDesktop/Gfx/Gfx_DebugView.h`

**Steps:**

1. Add debug views for `AlbedoLinear`, `Metallic`, `Roughness`, `F0`, `NdotV`, `DirectOnly`, `IblDiffuseOnly`, `IblSpecularOnly`, `ReflectionConfidence`, `MaterialAO`, `Emissive`, and `HdrLuminance`.
2. Keep debug output pre-tonemap unless the mode explicitly says post-tonemap.
3. Add labels/tooltips that state whether the value is linear or display-mapped.
4. For unsupported channels before Track B lands, show fallback values clearly, such as material AO = 1 and emissive = 0.
5. Add a one-shot log of active tone map mode, exposure, IBL format/mip count, and material channel availability on scene load.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| A2-V1 | Calibration scene can isolate direct light, diffuse IBL, specular IBL, and final lit output. |
| A2-V2 | Material debug views match scene material constants before texture channels land. |
| A2-V3 | Debug views do not change lit output when disabled. |
| A2-V4 | Validation/smoke remains clean with every new debug view toggled at least once. |

**Risk:** More debug modes can bloat shader branches. Keep them behind existing debug-mode uniform switches and avoid additional descriptors until needed.

---

### PBR-A3 - Immediate Shader Correctness Fixes

**Problem:** A few small issues can make the existing PBR path physically less plausible even before bigger features land.

**Touch:**

- `VulkanDesktop/Shader/DeferredLighting.frag`
- `VulkanDesktop/Shader/LightingBindings.glsl`
- `VulkanDesktop/Shader/PbrIbl.glsl`
- `VulkanDesktop/Shader/TriangleFrag_Lit_Bindless.frag`

**Steps:**

1. Remove directional `sunShadow` multiplication from specular IBL in deferred and forward helper paths. Keep AO/specular occlusion as environment visibility controls.
2. Add `Pbr_FresnelSchlickRoughness` and use it for IBL Fresnel where appropriate.
3. Ensure bindless forward material layout explicitly matches `Gpu_MaterialTableEntry`, including std430 padding or a shared generated layout.
4. Confirm the sky path samples sRGB cubemap and emits linear HDR scene color consistently.
5. Add comments that distinguish direct light visibility from environment visibility.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| A3-V1 | Shadowed objects can still reflect environment through specular IBL, controlled by specular occlusion rather than sun shadow. |
| A3-V2 | Forward and deferred paths produce matching material output for the same test object. |
| A3-V3 | No descriptor or std430 validation mismatch occurs in bindless mode. |
| A3-V4 | Calibration scene shows rough dielectric grazing reflections are less plastic/overbright after roughness-aware Fresnel. |

**Risk:** Removing sunShadow from specular IBL can reveal missing specular occlusion/probe visibility in crevices. This is correct; Track F/G should handle real visibility.

---

## Track B - Complete Core PBR Material Inputs (P0/P1)

**Why:** Normal and roughness variation are the fastest path to believable materials. Without them, a correct BRDF still looks flat.

### PBR-B1 - Material Schema And Texture Color-Space Contract

**Problem:** Scene/material contracts currently assume one material texture and scalar PBR factors. Loader heuristics exist for DDS linear data, but the runtime material schema does not express the channel roles.

**Touch:**

- `VulkanDesktop/Gfx/Scene/Gfx_SceneLoader.*`
- `VulkanDesktop/Gfx/Gfx_MaterialTypes.h`
- `VulkanDesktop/RenderContract/Gpu_MaterialParams.h`
- `VulkanDesktop/RenderCore/Vk_DescriptorSystem.*`
- `VulkanDesktop/RenderCore/Vk_TextureLoader.*`
- `Docs/SceneJSON.md` and `Docs/SceneJSON.en.md`

**Steps:**

1. Extend scene material entries with optional texture slots: `baseColorTexture`, `normalTexture`, `metallicRoughnessTexture` or `ormTexture`, `occlusionTexture`, and `emissiveTexture`.
2. Add material scalar/factor fields: `baseColorFactor`, `normalScale`, `roughnessFactor`, `metallicFactor`, `occlusionStrength`, `emissiveFactor`.
3. Add explicit texture usage metadata to avoid relying only on filename heuristics.
4. Preserve current single `texture` field as a compatibility alias for baseColor during migration.
5. Update material table structs and descriptor population to carry texture indices or sentinel fallback indices for every slot.
6. Add white/black/flat-normal fallback textures with correct formats.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| B1-V1 | Old scene JSON files still load with the legacy base texture path. |
| B1-V2 | New material JSON can specify all core PBR texture slots and factors. |
| B1-V3 | Loader logs texture role and selected Vulkan format for every material texture. |
| B1-V4 | SceneJSON docs include color-space rules for each slot. |

**Risk:** Descriptor pressure increases. Keep v1 bindless-friendly by using texture indices into existing bindless arrays rather than per-material descriptor sets where possible.

---

### PBR-B2 - Metallic-Roughness / ORM Texture Sampling

**Problem:** Roughness and metallic are uniform material constants, so surfaces lack microfacet variation and look artificial.

**Touch:**

- `VulkanDesktop/Shader/GBuffer*.frag`
- `VulkanDesktop/Shader/TriangleFrag_Lit*.frag`
- `VulkanDesktop/RenderContract/Gpu_MaterialParams.h`
- `VulkanDesktop/Tools/MeshImport/main.cpp`
- `VulkanDesktop/GfxTests/GfxTests_Main.cpp`

**Steps:**

1. Import glTF `metallicRoughnessTexture` when present. Use glTF convention: G = roughness, B = metallic.
2. Support packed ORM convention as an engine option: R = occlusion, G = roughness, B = metallic.
3. Multiply sampled roughness/metallic by material factors and clamp through `Pbr_ClampMetallicRoughness`.
4. Store material AO separately from screen-space AO. Do not multiply it into albedo.
5. Add debug views for sampled roughness, metallic, and material AO.
6. Add a material fixture or generated texture that verifies channel mapping.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| B2-V1 | A glTF asset with metallic-roughness texture shows per-pixel roughness and metallic in debug views. |
| B2-V2 | Texture format is linear UNORM/BCn, not sRGB. |
| B2-V3 | Metallic = 1 removes diffuse contribution; roughness ramp changes specular lobe width monotonically. |
| B2-V4 | Forward and deferred material terms match on the calibration scene. |

**Risk:** Some source assets use glossiness or inverted roughness. Do not auto-invert unless the asset manifest explicitly declares it.

---

### PBR-B3 - Tangent-Space Normal Mapping

**Problem:** World normal currently comes from vertex normals only. Realistic surface detail needs tangent-space normal maps and stable tangent basis generation.

**Touch:**

- `VulkanDesktop/Tools/MeshImport/main.cpp`
- mesh binary/vertex layout definitions
- `VulkanDesktop/Shader/GBuffer.vert`
- `VulkanDesktop/Shader/GBuffer*.frag`
- `VulkanDesktop/Shader/TriangleVertex.vert`
- `VulkanDesktop/Shader/TriangleFrag_Lit*.frag`

**Steps:**

1. Import glTF tangents when available.
2. If tangents are missing, generate tangents during import. Prefer MikkTSpace-compatible output if a library or existing implementation is available; otherwise document v1 limitations.
3. Add tangent sign/handedness support so bitangent reconstructs correctly.
4. Sample normal texture as linear data and decode from `[0,1]` to `[-1,1]`.
5. Apply `normalScale` and transform tangent-space normal through TBN to world normal.
6. Add a debug view that shows final world normal after normal mapping and a second optional view for tangent-space normal decode.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| B3-V1 | Normal-mapped test asset changes lighting detail without changing geometry. |
| B3-V2 | Rotating model/camera does not flip normal direction or produce obvious seams beyond asset seams. |
| B3-V3 | Direct and IBL specular react to normal map detail. |
| B3-V4 | Normal texture uses linear format and fallback flat normal produces current behavior. |

**Risk:** Tangent generation can change mesh import output format. Version generated assets or provide a clear reimport path.

---

### PBR-B4 - Emissive And Material AO Integration

**Problem:** Emissive and material AO are core glTF inputs. Without them, many authored assets look wrong and bloom has less useful HDR signal.

**Touch:**

- material schema from B1
- `VulkanDesktop/Shader/GBuffer*.frag`
- `VulkanDesktop/Shader/DeferredLighting.frag`
- `VulkanDesktop/Shader/TriangleFrag_Lit*.frag`
- `VulkanDesktop/Shader/BloomThreshold.comp`

**Steps:**

1. Add emissive factor/texture to material evaluation and final HDR color.
2. Add material AO to diffuse indirect lighting only. Do not attenuate direct lighting with material AO.
3. Decide GBuffer packing: either add a compact material extra target or repack unused channels with documented precision tradeoffs.
4. Ensure emissive contributes before bloom threshold and tone mapping.
5. Add debug views for material AO and emissive HDR.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| B4-V1 | Emissive glTF sample asset glows in HDR and can trigger bloom. |
| B4-V2 | Material AO darkens diffuse IBL/GI but not direct sun. |
| B4-V3 | Disabling screen-space AO does not remove material AO. |
| B4-V4 | GBuffer packing is documented and validated against shader layout. |

**Risk:** Additional GBuffer target increases bandwidth. Start with correctness; optimize packing after visual acceptance.

---

## Track C - HDR IBL And Environment Lighting (P0/P1)

**Why:** PBR realism depends heavily on environment dynamic range and correct specular prefiltering.

### PBR-C1 - HDR IBL Resource Formats

**Problem:** Current irradiance and prefilter cubemaps use 8-bit UNORM, which clamps HDR environment information.

**Touch:**

- `VulkanDesktop/RenderCore/Vk_IblResources.*`
- `VulkanDesktop/RenderCore/Vk_TextureLoader.*`
- `VulkanDesktop/RenderCore/Vk_ResourceContext.*`
- `VulkanDesktop/Shader/PbrIbl.glsl`

**Steps:**

1. Add support for `RGBA16F` or `BC6H` cubemap upload for sky, irradiance, and prefilter maps.
2. Change BRDF LUT target/loading to `RG16F` or compatible linear format if the loader supports it.
3. Preserve old 8-bit environment manifests as compatibility fallback with a warning.
4. Log cubemap format, size, mip count, and prefilter max mip level on load.
5. Ensure sampler LOD and image view mip count match the prefilter chain.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| C1-V1 | HDR environment manifest loads without clamping to 8-bit UNORM. |
| C1-V2 | Chrome sphere in calibration scene shows high-intensity sky/sun highlights. |
| C1-V3 | Existing 8-bit fallback environments still load. |
| C1-V4 | Validation layers remain clean across resize and environment load. |

**Risk:** HDR upload path may require new image decode support for `.hdr`/`.exr` or generated DDS/BC6H assets. Land format plumbing first if decoder work is larger.

---

### PBR-C2 - Environment Import/Bake Pipeline

**Problem:** Split-sum IBL quality depends on correct diffuse convolution, GGX prefilter mip chain, and BRDF LUT generation.

**Touch:**

- `Scripts/` or `VulkanDesktop/Tools/` - environment bake tool.
- `Data/Environment/*/manifest.json`
- `Vk_IblResources.*`
- `Docs/CLI.md`

**Steps:**

1. Define manifest fields for source HDRI, sky cubemap, irradiance cubemap, prefilter mip chain, BRDF LUT, and units/exposure metadata.
2. Add an offline script/tool to convert equirect HDR to cubemap faces.
3. Bake diffuse irradiance as cosine-weighted radiance consistent with `Pbr_SampleIrradiance` comments.
4. Bake GGX prefilter mip levels across roughness 0 to 1.
5. Generate or validate BRDF LUT with the same BRDF assumptions as `PbrDirect.glsl`.
6. Add checks that manifest mip count and files match.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| C2-V1 | A new HDRI can be imported into a manifest and loaded by the engine. |
| C2-V2 | Prefilter mip debug or roughness sphere grid confirms roughness maps to mip levels correctly. |
| C2-V3 | Diffuse ambient direction/color matches the source HDRI broadly. |
| C2-V4 | Tool reports clear errors for missing faces/mips or mismatched dimensions. |

**Risk:** Offline bake correctness is easy to get subtly wrong. Use a known-good reference or compare against Filament/cmake tooling if available.

---

### PBR-C3 - IBL Shader Hardening

**Problem:** Existing IBL shader is close, but roughness Fresnel, visibility, intensity separation, and debugability need tightening.

**Touch:**

- `VulkanDesktop/Shader/PbrIbl.glsl`
- `VulkanDesktop/Shader/DeferredLighting.frag`
- `VulkanDesktop/Shader/LightingBindings.glsl`
- `VulkanDesktop/RenderContract/Gpu_LightingGlobals.h`
- `VulkanDesktop/Util/Util_LightingPanel.*`

**Steps:**

1. Use roughness-aware Fresnel for IBL.
2. Keep diffuse IBL, specular IBL, and sky background intensity separately tunable in debug UI. Default should be physically coherent, but debug sliders help isolation.
3. Remove any remaining directional shadow coupling from environment specular.
4. Apply material AO and screen-space AO only to diffuse indirect terms unless a specular occlusion mode is explicitly selected.
5. Keep specular occlusion from GTAO/bent normal as an optional environment visibility approximation.
6. Add debug views for prefiltered color, BRDF LUT result, and final specular IBL.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| C3-V1 | Diffuse IBL, specular IBL, and sky can be isolated independently in debug view. |
| C3-V2 | Roughness sphere grid transitions smoothly without mip popping. |
| C3-V3 | Shadowed metal still reflects environment unless occluded by AO/specular occlusion. |
| C3-V4 | Defaults look plausible without requiring `myIblIntensity > 1` as compensation for LDR loss. |

**Risk:** Artists may rely on old intensity values. Migrate defaults and preserve persisted tuning compatibility if necessary.

---

## Track D - Tone Mapping, Exposure, And Color Management (P0/P1)

**Why:** The user-visible complaint about unnatural color often comes from tone mapping/exposure even when lighting math is reasonable.

### PBR-D1 - Neutral And Filmic Tone Mapping Modes

**Problem:** Current tone map options are Reinhard and a compact ACES approximation. There is no neutral validation mode or modern filmic mode.

**Touch:**

- `VulkanDesktop/Shader/Tonemap.frag`
- `VulkanDesktop/RenderContract/Gpu_PostSettings.h`
- `VulkanDesktop/Util/Util_PostProcessPanel.*`
- `VulkanDesktop/Util/Util_TuningPrefs.*`

**Steps:**

1. Add a neutral PBR validation mode, preferably Khronos PBR Neutral or equivalent.
2. Add a filmic/artistic mode such as AgX.
3. Keep Reinhard and existing ACES available for comparison.
4. Ensure shader output remains linear when rendering to sRGB swapchain formats.
5. Add UI labels and persisted enum values without breaking old tuning files.
6. Add a gray ramp and saturated color test in calibration scene to detect hue shifts and clipping.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| D1-V1 | Tone-map mode can switch among Reinhard, ACES, Neutral, and AgX without descriptor/pipeline recreation failures. |
| D1-V2 | Neutral mode gives stable reference output for glTF material validation. |
| D1-V3 | AgX/filmic mode rolls off highlights without harsh clipping or severe hue skew. |
| D1-V4 | No double gamma occurs on the sRGB swapchain path. |

**Risk:** Tone-map changes can make old scenes look different. Keep mode selectable and set defaults only after calibration review.

---

### PBR-D2 - Auto Exposure / Eye Adaptation

**Problem:** Manual exposure works for one scene but does not produce stable natural lighting across HDR environments or indoor/outdoor transitions.

**Touch:**

- new compute shader for luminance histogram or mip-reduction
- `VulkanDesktop/Gfx/PostEffect/Gfx_PostProcessPass.*`
- `VulkanDesktop/RenderCore/Vk_PostProcessPass.*`
- `VulkanDesktop/RenderContract/Gpu_PostSettings.h`
- `VulkanDesktop/Util/Util_PostProcessPanel.*`

**Steps:**

1. Compute log luminance from the selected HDR post source before tone mapping.
2. Reduce to average/log-average luminance using histogram or mip-chain reduction.
3. Add temporal adaptation with separate brighten/darken speeds.
4. Add EV clamp min/max, exposure compensation, and metering key.
5. Allow manual exposure override and show computed EV/luminance in debug UI.
6. Store exposure history per temporal lifetime and reset on scene/environment changes.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| D2-V1 | Auto exposure adapts smoothly when moving from dark to bright areas. |
| D2-V2 | Calibration gray card maps to expected display brightness under neutral mode. |
| D2-V3 | Exposure history resets cleanly on resize and scene reload. |
| D2-V4 | Compute cost is visible in overlay and can be disabled. |

**Risk:** Auto exposure can hide lighting errors by compensating. Keep manual fixed exposure as the default for calibration scenes.

---

### PBR-D3 - White Balance And Lightweight Grading

**Problem:** Natural color sometimes needs display-referred controls after physically plausible lighting is established.

**Touch:**

- `Tonemap.frag`
- `Gpu_PostSettings.h`
- `Util_PostProcessPanel.*`
- tuning persistence

**Steps:**

1. Add temperature/tint white balance controls.
2. Add saturation, contrast, and exposure compensation controls.
3. Optionally add lift/gamma/gain or ASC CDL if simple controls are insufficient.
4. Apply grading in a documented order relative to exposure and tone mapping.
5. Keep neutral defaults exactly neutral.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| D3-V1 | Defaults preserve existing neutral output for calibration. |
| D3-V2 | White balance can correct warm/cool HDRI bias without changing light energy inputs. |
| D3-V3 | Tuning preferences persist and reload grading values. |

**Risk:** Grading can become a crutch for bad lighting. Do not tune defaults until Track B/C are accepted.

---

## Track E - Shadow Realism Integration (P1)

**Why:** Direct sun realism depends on CSM/bias/filtering, but the detailed implementation is handled by the dedicated shadow epic.

### PBR-E1 - Consume Shadow-Hardening Output In PBR Acceptance

**Problem:** PBR visual acceptance needs shadow quality constraints even if the implementation is tracked elsewhere.

**Touch:**

- `Docs/shadow-hardening-epic_Plan.md`
- `VulkanDesktop/Shader/PbrShadow.glsl`
- `DeferredLighting.frag`
- `LightingBindings.glsl`
- calibration scenes

**Steps:**

1. Treat real CSM as the default outdoor shadow target once `shadow-hardening-epic` Track C/D is complete.
2. Ensure shadow visibility modulates direct sun only.
3. Keep contact-soft/contact AO optional and measurable; it must not hide poor cascade/bias choices.
4. Add calibration captures with shadowed dielectric and metal surfaces showing environment reflection persists in shadow.
5. Add debug composite showing direct shadow, AO, specular occlusion, and final indirect separately.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| E1-V1 | Directional shadow only affects direct sun term in PBR lighting. |
| E1-V2 | Shadow debug view and indirect debug views explain why a shadowed pixel is dark. |
| E1-V3 | CSM profile from shadow epic passes PBR calibration scene without obvious near-field aliasing. |

**Risk:** Shadow and PBR epics can race on shared shader contracts. Coordinate changes through `Gpu_LightingGlobals` and shared include files.

---

## Track F - Reflection Stack And Local Probes (P1/P2)

**Why:** Metals, polished floors, water, and indoor scenes rely on correct local reflection, not just a distant sky cubemap.

### PBR-F1 - Captured Local Reflection Probes

**Problem:** Parallax box-probe math exists, but probe content is currently the global prefilter cubemap, so reflected content is not local.

**Touch:**

- `VulkanDesktop/RenderContract/Gpu_LightingGlobals.h`
- `VulkanDesktop/Shader/PbrIbl.glsl`
- `VulkanDesktop/Shader/DeferredLighting.frag`
- scene JSON/probe components
- new cubemap capture or offline bake path

**Steps:**

1. Add scene representation for local reflection probes: type, box/sphere bounds, priority, intensity, and cubemap asset/capture source.
2. For v1, support offline baked local probe cubemaps loaded from manifest.
3. Add runtime or tool-side GGX prefilter generation for each local probe.
4. Bind a small probe array or bindless cubemap index table to deferred lighting.
5. Select/blend probes by volume containment and priority.
6. Keep global IBL fallback when no local probe applies.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| F1-V1 | Indoor reflective object can use an indoor probe instead of the outdoor sky cubemap. |
| F1-V2 | Probe debug view shows selected probe ID/weight. |
| F1-V3 | Probe bounds and parallax correction are visually verifiable. |
| F1-V4 | Missing probe asset falls back cleanly to global IBL. |

**Risk:** Runtime cubemap capture is expensive and complex. Offline local probes are acceptable for first landing.

---

### PBR-F2 - SSR / Probe / IBL Blending Policy

**Problem:** SSR currently blends hits over IBL mostly by SSR alpha. It needs confidence and fallback rules to avoid screen-edge popping and rough-surface artifacts.

**Touch:**

- `VulkanDesktop/Shader/SsrTrace.comp`
- `VulkanDesktop/Shader/DeferredLighting.frag`
- `VulkanDesktop/Util/Util_LightingPanel.*`
- reflection debug views

**Steps:**

1. Compute SSR confidence from hit validity, screen-edge distance, ray length, roughness, normal facing, and temporal history confidence.
2. Fade SSR by roughness and disable/attenuate beyond the configured max roughness.
3. Blend order: SSR hit -> selected local probe -> global IBL.
4. Apply specular occlusion/probe visibility after reflection source selection unless a source has its own visibility.
5. Add debug view for reflection source and confidence.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| F2-V1 | Reflections fade at screen edges instead of hard popping. |
| F2-V2 | Rough materials prefer blurred probe/IBL over noisy SSR. |
| F2-V3 | Local probe fallback is visible when SSR misses. |
| F2-V4 | Debug view shows source selection per pixel. |

**Risk:** Over-aggressive SSR fading can reduce perceived reflection quality. Prefer stable fallback over popping.

---

## Track G - GI / DDGI Realism Upgrade (P2)

**Why:** The current DDGI-like pass improves dark areas but cannot provide reliable color bleeding or hidden-surface indirect light.

### PBR-G1 - Visibility-Tested Probe GI Backend

**Problem:** `DdgiProbeUpdate.comp` samples screen GBuffer and ambient tint. It is not a real probe irradiance solution.

**Touch:**

- `VulkanDesktop/Shader/DdgiProbeUpdate.comp`
- DDGI atlas resources in deferred pass
- scene acceleration structure or simplified ray backend
- `DeferredLighting.frag`
- debug UI and stats

**Steps:**

1. Replace single RGB-per-probe approximation with directional irradiance representation, preferably octahedral atlas per probe.
2. Add a ray source backend. Acceptable v1 options are CPU/BVH bake, GPU SDF/voxel marching, or optional Vulkan ray query if available.
3. Inject direct lighting and emissive/material radiance into probe rays.
4. Store probe visibility/depth moments to reduce leaking.
5. Add probe relocation/classification to avoid probes inside geometry.
6. Temporally accumulate radiance with hysteresis and reset on scene/light changes.
7. Sample GI in deferred lighting using world position, normal, visibility, and trilinear probe blending.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| G1-V1 | A red wall produces visible red indirect bounce on nearby neutral surfaces. |
| G1-V2 | Occluded back sides do not receive obvious leaked GI at default settings. |
| G1-V3 | Probe debug view shows irradiance and visibility, not only ambient tint. |
| G1-V4 | DDGI can be disabled cleanly and fallback IBL remains stable. |

**Risk:** Real GI can become a large project. Land an offline/static probe backend first if runtime ray tracing would block the whole epic.

---

## Track H - Multi-Light And Physical Units (P2)

**Why:** Scenes need local lights and predictable units. A single directional sun is not enough for material validation beyond outdoor lighting.

### PBR-H1 - Light Contract With Types And Units

**Problem:** `Gpu_ClusterLight` currently carries direction and color only, effectively matching a directional sun.

**Touch:**

- `VulkanDesktop/RenderContract/Gpu_ClusterLight.h`
- `VulkanDesktop/Gfx/Lighting/Gfx_ClusterLighting.h`
- `VulkanDesktop/Shader/DeferredLighting.frag`
- scene JSON and UI for lights

**Steps:**

1. Extend light data with type, position, direction, color, intensity, range, radius, and spot angles.
2. Define units: sun/direct irradiance or lux-equivalent scalar, point/spot lumen or candela, area light radiance approximation if added.
3. Keep old sunlight environment input mapped to a directional light for compatibility.
4. Add debug UI showing physical and artist-friendly values.
5. Add tests for std140/std430 layout and shader reflection if available.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| H1-V1 | Directional sun still renders through the new light contract. |
| H1-V2 | Point and spot light data can be uploaded without layout mismatch. |
| H1-V3 | UI and docs state what intensity units mean. |

**Risk:** Unit conversion can be confusing. Provide both physical labels and compatibility multipliers during migration.

---

### PBR-H2 - Clustered Local Light Evaluation

**Problem:** Cluster build assigns all active lights to all clusters and `kMaxLights` is 1. This is not scalable and cannot represent local lighting realism.

**Touch:**

- `VulkanDesktop/Shader/ClusterBuild.comp`
- `VulkanDesktop/Shader/DeferredLighting.frag`
- `VulkanDesktop/Gfx/Lighting/Gfx_ClusterBuildPass.*`
- `VulkanDesktop/RenderCore/Vk_ClusterBuildPass.cpp`
- `VulkanDesktop/GfxTests/GfxTests_Main.cpp`

**Steps:**

1. Increase light capacity behind a config/profile value.
2. Compute cluster bounds in view space and test point/spot light volumes against clusters.
3. Evaluate physically plausible point/spot attenuation in deferred lighting.
4. Keep overflow behavior explicit: clamp, count dropped lights, and expose warning metrics.
5. Add debug view for cluster light count heatmap.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| H2-V1 | Multiple point lights affect only nearby clusters. |
| H2-V2 | Cluster debug view shows spatially varying light counts. |
| H2-V3 | Overflow count is visible and does not corrupt lighting. |
| H2-V4 | 100 small lights in a test scene remains bounded and validation clean. |

**Risk:** Local lights can blow out exposure if units/defaults are poor. Use fixed-exposure calibration and auto-exposure testing separately.

---

## Track I - Gates, Documentation, And Rollout (P0-P2)

### PBR-I1 - Acceptance Gates And Documentation Updates

**Problem:** Lighting realism regressions are hard to detect without repeatable gates and docs.

**Touch:**

- `Docs/SceneJSON.md`
- `Docs/CLI.md`
- `Docs/SprintOutcomeValidation.md`
- `Docs/EngineArchitecture.md`
- `Docs/Wishlist.md` or `Active-Plan.md` if scheduling changes
- validation scripts if capture automation is added

**Steps:**

1. Document the final material schema and texture color-space rules.
2. Document environment manifest format and HDR IBL bake/import workflow.
3. Add a `PBR calibration` validation section with manual screenshot checklist and optional automated capture command.
4. Document default tone map/exposure/color management behavior.
5. Update architecture docs with final lighting stack: material -> GBuffer -> direct -> shadow -> IBL -> reflection -> GI -> post.
6. Keep stress CI lightweight; add heavier PBR validation as local/manual or nightly profile.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| I1-V1 | A new developer can add a PBR material with correct texture slots using documented scene JSON. |
| I1-V2 | A new HDR environment can be baked/imported using documented commands. |
| I1-V3 | Calibration checklist covers material, IBL, tone map, reflection, shadow, and GI terms. |
| I1-V4 | `Verify-CI.ps1` and smoke profiles remain green after default features are enabled. |

---

## Recommended Landing Order

| Order | Task | Reason |
|-------|------|--------|
| 1 | PBR-A1/A2 | Establish objective calibration and debug visibility first. |
| 2 | PBR-A3 | Small correctness fixes reduce misleading output early. |
| 3 | PBR-B1/B2/B3/B4 | Material textures and normal maps produce the largest immediate realism improvement. |
| 4 | PBR-C1/C2/C3 | HDR IBL unlocks proper reflections and environment lighting. |
| 5 | PBR-D1/D2/D3 | Natural color/exposure after material and HDR light inputs are credible. |
| 6 | PBR-E1 | Integrate CSM/shadow-hardening outputs into PBR acceptance. |
| 7 | PBR-F1/F2 | Local reflection probes and SSR fallback improve metals/water/interiors. |
| 8 | PBR-H1/H2 | Multi-light support broadens scene coverage. |
| 9 | PBR-G1 | Real GI is highest complexity; land after material/HDR/probe contracts are stable. |
| 10 | PBR-I1 | Finalize docs/gates continuously, then close the epic. |

## Highest-ROI Feature Set

If capacity is limited, prioritize this minimal package before deeper GI or multi-light work:

| Priority | Feature | Why |
|----------|---------|-----|
| 1 | Normal map + metallicRoughness/ORM + emissive | Fixes flat/plastic material response immediately. |
| 2 | HDR IBL + roughness-aware IBL shader | Restores real environment highlight range and material reflections. |
| 3 | Neutral/AgX tone mapping + fixed color-space contract | Addresses unnatural color and highlight rolloff. |
| 4 | Specular IBL shadow decoupling + debug views | Removes a physical mismatch and makes diagnosis fast. |
| 5 | Captured local probes | Makes indoor/metal/reflection-heavy scenes believable. |

## Validation Matrix

| Scenario | Required checks |
|----------|-----------------|
| Material sphere grid | Metallic and roughness ramps behave monotonically; debug channels match expected values. |
| Normal map asset | Lighting detail follows tangent-space normal without flips/seams. |
| HDRI chrome sphere | Highlight dynamic range is preserved and tracks environment direction. |
| Gray card | Neutral tone map/manual exposure maps expected luminance without double gamma. |
| Shadowed metal | Direct sun is shadowed, environment reflection remains with specular occlusion only. |
| Emissive object | Emissive contributes to HDR scene and bloom threshold. |
| Indoor reflective scene | Local probe selected over global sky; SSR falls back smoothly. |
| Color bleeding scene | GI backend produces visible indirect color with controlled leakage. |
| Multi-light scene | Cluster heatmap matches local light volumes; overflow is visible and safe. |

## Risks And Mitigations

| Risk | Mitigation |
|------|------------|
| Visual output changes too much at once | Land behind debug/profile toggles and use calibration captures after each track. |
| GBuffer bandwidth increases | Prioritize correctness first, then repack or use material extra targets selectively. |
| Texture color-space mistakes cause double gamma or wrong roughness | Make texture role explicit in material schema and log Vulkan format. |
| HDR IBL bake is subtly wrong | Compare against a reference viewer/tool and validate with roughness sphere grid. |
| Auto exposure hides lighting bugs | Keep fixed manual exposure for calibration scenes and show computed EV in debug UI. |
| GI scope explodes | Accept offline/static probe backend as v1 and keep runtime ray tracing optional. |
| Forward/deferred divergence | Add shared GLSL includes or generated material layout where possible; test both paths in calibration scene. |
| Existing scenes depend on old tuning | Preserve compatibility fields and migrate defaults gradually. |

## Completion Definition

This epic is complete when:

| ID | Criterion |
|----|-----------|
| DONE-1 | Core PBR material textures and factors load from scene/glTF import and render in deferred and forward paths. |
| DONE-2 | HDR IBL environments load with correct formats and roughness-prefilter behavior. |
| DONE-3 | Tone mapping has neutral and filmic modes with documented output color-space behavior. |
| DONE-4 | Specular IBL, direct shadows, AO, reflections, and GI have separated debug views and do not mask each other's mistakes. |
| DONE-5 | Calibration scene captures demonstrate plausible material, environment, shadow, reflection, and tone-map output. |
| DONE-6 | Validation layers, `Verify-CI.ps1`, and smoke profiles are clean with default feature settings. |
| DONE-7 | Docs cover material schema, environment manifests, color-space rules, tone mapping, and validation workflow. |
