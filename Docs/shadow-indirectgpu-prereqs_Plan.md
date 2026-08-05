# Plan: shadow-indirectgpu-prereqs

**Status:** Planned (2026-08-05)
**Scope:** Prerequisite foundation for a correct `indirectGpu` directional shadow path. This plan does not immediately replace the current CSM atlas path. It stages the object-data, indirect command, RHI count, GPU compact, validation, and fallback contracts required before `indirectGpu` can become a selectable shadow record mode.
**Parent:** [`shadow-hardening-epic_Plan.md`](shadow-hardening-epic_Plan.md) Track F.
**Related code:** `VulkanDesktop/Shader/ShadowMap.vert`, `VulkanDesktop/Gfx/Shadow/Gfx_ShadowMapPass.*`, `VulkanDesktop/RenderCore/Vk_ShadowMapPass.*`, `VulkanDesktop/RenderCore/Vk_GpuCull.cpp`, `VulkanDesktop/Gfx/Culling/Gfx_GpuCull.*`, `VulkanDesktop/RenderContract/Gpu_DrawTemplate.h`, `VulkanDesktop/RenderContract/Gpu_EntityRecord.h`, `VulkanDesktop/Rhi/Rhi_CommandList.h`.

## Decision

`indirectGpu` is worth landing only after the prerequisites in this plan are complete. The current engine already has pieces of the main-view indirect path, but the shadow pass is not ready for true GPU-driven indirect because `ShadowMap.vert` still reads object transforms through a per-draw dynamic UBO descriptor. GPU indirect commands cannot switch dynamic descriptor offsets per command.

The correct path is:

1. Remove the shadow pass dependency on per-draw dynamic UBO offsets.
2. Prove a direct shadow path that reads object transforms from a shadow object table.
3. Add CPU-built, mesh-grouped indirect shadow recording.
4. Add RHI indirect-count support and fail-closed feature gates.
5. Add GPU shared shadow compact.
6. Add per-cascade GPU compact.

## Non-goals

- Do not change CSM atlas quality, split tuning, contact-soft behavior, or bias defaults.
- Do not migrate the whole engine to merged global geometry buffers.
- Do not remove the direct shadow fallback until `indirectGpu` has passed Sponza/Bistro parity and validation cleanly.
- Do not introduce CPU readback for GPU-generated draw counts.
- Do not implement point/spot/transparent shadows.

## Current Constraints

| Area | Current state | Constraint |
|------|---------------|------------|
| Shadow object data | `ShadowMap.vert` uses dynamic UBO `ObjectData` | Blocks real multi-draw indirect |
| Main scene indirect | `Gpu_DrawIndirectCommand` exists and mirrors `VkDrawIndexedIndirectCommand` | Reuse layout for shadow indirect |
| Main GPU cull | `Vk_GpuCull` writes slot-indexed indirect buffers | Pattern reusable, buffers not directly reusable for per-cascade shadows |
| RHI indirect | `CommandListDrawIndexedIndirect` exists | Count variant is missing/unknown |
| Geometry binding | Meshes still have separate VB/IB | Shadow indirect must be mesh-grouped first |
| CSM | 4-cascade atlas path replays casters per cascade | Per-cascade compact is the long-term target |

## Hard Requirements

| ID | Requirement |
|----|-------------|
| SIG-R1 | `indirectGpu` must not depend on per-draw dynamic UBO descriptor offsets. |
| SIG-R2 | Every new path must have `direct` or `indirectCpu` fallback. |
| SIG-R3 | Unsupported indirect-count devices must fail closed to `indirectCpu` or `direct`; no CPU readback fallback. |
| SIG-R4 | Visual parity must be proven before enabling the next phase. |
| SIG-R5 | Shadow overlay/stats must expose record mode, command count, group count, object count, and GPU kept/rejected counts. |
| SIG-R6 | Per-cascade GPU cull must be conservative; false positives are allowed, false negatives block merge. |
| SIG-R7 | `Verify-CI.ps1` must pass for every phase. Shader changes must commit generated SPIR-V. |

## Target Runtime Modes

| Mode | Description | Availability |
|------|-------------|--------------|
| `directDynamicUbo` | Existing legacy fallback: dynamic UBO per draw | Temporary debug fallback only |
| `directObjectTable` | Direct draws, transform from shadow object SSBO using `firstInstance` | Required before indirect |
| `indirectCpu` | CPU builds mesh-grouped indirect commands; GPU executes indirect | First production indirect mode |
| `indirectGpuShared` | GPU compacts one shared caster set used by all cascades | Intermediate GPU mode |
| `indirectGpuCascade` | GPU compacts separate command streams per cascade | Final target |

## Phase Dependency Graph

```mermaid
flowchart TB
  P0[SIG-P0 stats and gates]
  P1[SIG-P1 shadow object SSBO]
  P2[SIG-P2 direct object-table parity]
  P3[SIG-P3 CPU mesh-grouped indirect]
  P4[SIG-P4 RHI indirect-count]
  P5[SIG-P5 GPU shared compact]
  P6[SIG-P6 per-cascade GPU compact]
  P7[SIG-P7 defaults and docs]

  P0 --> P1
  P1 --> P2
  P2 --> P3
  P3 --> P4
  P4 --> P5
  P5 --> P6
  P6 --> P7
```

---

## SIG-P0 — Metrics, Toggles, And Fail-Closed Gates

**Problem:** Without explicit record-mode gates and stats, it is impossible to tell whether an indirect path is real or just a disguised direct path.

**Touch:**

- `VulkanDesktop/RenderContract/Gpu_LightingGlobals.h` or a dedicated shadow settings contract if one is introduced.
- `VulkanDesktop/Util/Util_LightingPanel.*` — Shadow tab controls.
- `VulkanDesktop/Util/Util_FrameStats.*`, `Util_StatsOverlay.cpp` — stats.
- `VulkanDesktop/RenderCore/Vk_ShadowMapPass.*` — selected mode and fallback reason.

**Steps:**

1. Add `shadowRecordMode` enum with values `directDynamicUbo`, `directObjectTable`, `indirectCpu`, `indirectGpuShared`, `indirectGpuCascade`.
2. Add mode selection to the Shadow ImGui tab.
3. Add stats: selected mode, effective mode, fallback reason, shadow object count, indirect command count, mesh group count, per-cascade command counts, GPU candidate/kept/rejected counts.
4. Add fail-closed mode resolution: if prerequisites are missing, effective mode falls back and logs once.
5. Add a one-line overlay warning when requested mode differs from effective mode.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| P0-V1 | UI can request each mode, but unsupported modes fall back cleanly. |
| P0-V2 | Overlay shows requested/effective record mode and fallback reason. |
| P0-V3 | Existing direct path output is unchanged when `directDynamicUbo` is selected. |
| P0-V4 | `Verify-CI.ps1` passes. |

---

## SIG-P1 — Shadow Object SSBO Contract

**Problem:** Dynamic UBO offsets cannot be changed per indirect command. Shadow transforms must move to a GPU-visible table.

**Touch:**

- New `VulkanDesktop/RenderContract/Gpu_ShadowObjectData.h`.
- `VulkanDesktop/Shader/ShadowMap.vert`.
- `VulkanDesktop/Gfx/Shadow/Gfx_ShadowMapPass.*`.
- `VulkanDesktop/RenderCore/Vk_ShadowMapPass.*`.
- `VulkanDesktop/RenderCore/Vk_FrameData.h`.
- `VulkanDesktop/GfxTests/GfxTests_Main.cpp`.

**Contract:**

```cpp
struct Gpu_ShadowObjectData {
    alignas(16) glm::mat4 myModel;
};
static_assert(sizeof(Gpu_ShadowObjectData) == 64);
```

Shader lookup uses `firstInstance` through `gl_InstanceIndex`:

```glsl
layout(set = 0, binding = 0) readonly buffer ShadowObjects {
    mat4 model[];
} shadowObjects;

uint objectIndex = gl_InstanceIndex;
vec4 worldPosition = shadowObjects.model[objectIndex] * vec4(inPosition, 1.0);
```

**Steps:**

1. Add the std430 object struct and tests for size/alignment.
2. Allocate per-frame shadow object buffers, mapped CPU-to-GPU initially.
3. Populate a dense object table from `myShadowCasterPass` after Track B culling/LOD.
4. Add descriptor layout/pipeline variant for object-table shadow rendering.
5. Keep legacy dynamic-UBO pipeline selectable for parity testing.
6. Ensure direct draws pass `firstInstance = shadowObjectIndex`.

**Validation:**

| ID | Criterion |
|----|-----------|
| P1-V1 | `directObjectTable` renders with no per-draw dynamic UBO offsets. |
| P1-V2 | `directObjectTable` visually matches `directDynamicUbo` in Sponza and Bistro. |
| P1-V3 | Non-zero `firstInstance` lookup is verified by a unit test or smoke scene with multiple distinct transforms. |
| P1-V4 | Validation layers are clean for runtime switching between both direct modes. |

**Risk:** `gl_InstanceIndex` with non-zero `firstInstance` must be verified on the target Vulkan backend. If it fails, switch to `gl_DrawID` only with explicit feature validation.

---

## SIG-P2 — Direct Object-Table Fallback Hardening

**Problem:** The object-table path must be stable before indirect modes rely on it.

**Touch:**

- `Gfx_ShadowMapPass.*` — direct object-table record path.
- `Vk_ShadowMapPass.*` — buffer lifetime and descriptor updates.
- `Util_StatsOverlay.cpp` — object table stats.

**Steps:**

1. Make `directObjectTable` the default requested mode only in a developer config after parity is proven.
2. Add object-table overflow handling: if caster count exceeds buffer capacity, fall back to `directDynamicUbo` and log once.
3. Add debug stats for object table capacity and used count.
4. Add runtime toggle test: direct dynamic -> direct object table -> direct dynamic.
5. Remove duplicated transform upload if it is safe; otherwise keep both until `indirectCpu` lands.

**Validation:**

| ID | Criterion |
|----|-----------|
| P2-V1 | No missing/misplaced shadow casters in Sponza/Bistro. |
| P2-V2 | Object buffer overflow falls back cleanly without crash or validation error. |
| P2-V3 | Shadow stats show object table capacity/used count. |

---

## SIG-P3 — CPU-Built Mesh-Grouped Indirect

**Problem:** Direct object-table rendering still records one draw per caster per cascade. CPU-built indirect can reduce command recording overhead while keeping culling on CPU.

**Touch:**

- `VulkanDesktop/RenderContract/Gpu_DrawTemplate.h` — reuse `Gpu_DrawIndirectCommand`.
- `VulkanDesktop/Gfx/Shadow/Gfx_ShadowMapPass.*` — indirect record path.
- `VulkanDesktop/RenderCore/Vk_ShadowMapPass.*` — command buffer allocation/upload.
- `VulkanDesktop/RenderCore/Vk_FrameData.h` — per-frame shadow indirect buffers.
- `VulkanDesktop/Gfx/Gfx_RenderPacket.*` — mesh group metadata if needed.

**Steps:**

1. Build CPU-side `Gpu_DrawIndirectCommand[]` from post-cull shadow casters.
2. Set `firstInstance` to the dense shadow object table index.
3. Group commands by exact vertex/index buffer pair.
4. Upload commands to a per-frame indirect buffer with `Indirect | TransferDst` or mapped CPU-to-GPU usage.
5. Record each cascade by binding a mesh group's VB/IB once and calling `DrawIndexedIndirect` for that group's contiguous command range.
6. Keep `directObjectTable` fallback.
7. Add stats for mesh groups, indirect command count, and commands per cascade.

**Validation:**

| ID | Criterion |
|----|-----------|
| P3-V1 | `indirectCpu` matches `directObjectTable` visually. |
| P3-V2 | No per-draw dynamic descriptor offset binds remain in `indirectCpu`. |
| P3-V3 | Bistro shows lower CPU command recording cost or lower shadow draw API overhead. |
| P3-V4 | Validation clean for all cascade counts and resize. |

**Stop condition:** If `indirectCpu` does not measurably improve Bistro after mesh grouping, do not proceed to GPU compact until profiling identifies a remaining shadow bottleneck.

---

## SIG-P4 — RHI Indirect Count And Barrier Support

**Problem:** GPU compaction needs GPU-generated draw counts. Readback is not acceptable.

**Touch:**

- `VulkanDesktop/Rhi/Rhi_CommandList.h` and backend implementation.
- `VulkanDesktop/Rhi/Rhi_Enums.h`.
- `VulkanDesktop/RenderCore/Vk_RhiBackend.cpp`.
- `VulkanDesktop/GfxTests/GfxTests_Main.cpp`.

**Steps:**

1. Add `CommandListDrawIndexedIndirectCount` to RHI.
2. Implement Vulkan backend with `vkCmdDrawIndexedIndirectCount` or extension equivalent.
3. Add feature detection and expose a capability bit to shadow mode resolution.
4. Add barrier support for compute shader write -> indirect command/count read.
5. Add tests for command recording, capability fallback, and access/stage flag mappings.

**Validation:**

| ID | Criterion |
|----|-----------|
| P4-V1 | Unsupported devices disable `indirectGpu*` with a visible fallback reason. |
| P4-V2 | Supported path records indirect-count commands without validation errors. |
| P4-V3 | No CPU readback is used for compacted draw counts. |

---

## SIG-P5 — GPU Shared Shadow Compact

**Problem:** `indirectCpu` still relies on CPU-side caster culling and uses the same command stream for all cascades. Shared GPU compact proves compute-generated command streams before per-cascade specialization.

**Touch:**

- New `VulkanDesktop/Shader/ShadowCull.comp`.
- `VulkanDesktop/Gfx/Shadow/Gfx_ShadowMapPass.*`.
- `VulkanDesktop/RenderCore/Vk_ShadowMapPass.*`.
- `VulkanDesktop/RenderCore/Vk_FrameData.h`.
- `VulkanDesktop/Shader_Generated/*` for new compute shader.

**Candidate buffer fields:**

| Field | Purpose |
|-------|---------|
| bounds min/max | Conservative cull test |
| mesh group id | Output bucket |
| object table index | `firstInstance` |
| indirect template | index count, first index, vertex offset |
| flags | casts shadow, active, layer mask |

**Steps:**

1. Build a GPU candidate buffer from the same Track B shadow caster list used by `indirectCpu`.
2. Add a compute shader that conservatively filters candidates against the shared shadow receiver/caster volume.
3. Emit compacted indirect commands and count buffers per mesh group.
4. Use `DrawIndexedIndirectCount` to record shared compact commands for every cascade.
5. Add barriers: candidate upload -> compute read, compute write -> indirect command/count read, compute write -> vertex shader object-table read if object data is generated/updated by compute.
6. Add overlay stats: candidates, kept, rejected, groups, dispatch groups, fallback reason.

**Validation:**

| ID | Criterion |
|----|-----------|
| P5-V1 | `indirectGpuShared` matches `indirectCpu` visually. |
| P5-V2 | GPU kept count is <= candidate count and non-zero in normal scenes. |
| P5-V3 | No CPU readback is present. |
| P5-V4 | Unsupported indirect-count path falls back to `indirectCpu`. |

---

## SIG-P6 — Per-Cascade GPU Compact

**Problem:** Shared compact still replays casters into cascades they cannot affect. Per-cascade compact is the final CSM performance target.

**Touch:**

- `ShadowCull.comp` — per-cascade cull variant.
- `Gfx_LightingMath.h` — expose per-cascade light-space receiver volumes/padding.
- `Vk_ShadowMapPass.*` — per-cascade command ranges and count buffers.
- Overlay/stats files.

**Steps:**

1. Export per-cascade receiver volumes in a GPU-friendly struct.
2. For each candidate and cascade, test conservative light-space XY/depth overlap with padding.
3. Emit commands into per-cascade, per-mesh-group command streams.
4. Record each atlas tile with only that cascade's command ranges.
5. Add per-cascade stats: candidate count, kept count, rejected count, command count, index count estimate.
6. Add a debug mode to force shared compact for visual comparison.

**Validation:**

| ID | Criterion |
|----|-----------|
| P6-V1 | `indirectGpuCascade` matches `indirectGpuShared` visually. |
| P6-V2 | Far cascades submit fewer commands/indices than shared compact in Bistro. |
| P6-V3 | Manual camera sweep shows no missing off-screen caster shadows. |
| P6-V4 | Per-cascade fallback to shared compact is available if overflow occurs. |

**Risk:** False negatives are the main danger. Start with generous extrusion along light direction and reduce only after captures show no missing shadows.

---

## SIG-P7 — Defaults, Cleanup, And Documentation

**Problem:** Multiple modes are useful for validation, but defaults need to be clear and stable.

**Steps:**

1. Keep `directObjectTable` or `indirectCpu` as the default until `indirectGpuCascade` has Bistro validation.
2. Keep `directDynamicUbo` hidden but available for one milestone after object-table rollout.
3. Document mode selection and fallback reasons in `EngineArchitecture.md`.
4. Update `shadow-hardening-epic_Plan.md` status after each phase.
5. Add final regression gates to the manual shadow validation matrix.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| P7-V1 | Default mode has no validation errors and no obvious missing shadows. |
| P7-V2 | Performance mode can opt into `indirectGpuCascade` only when supported. |
| P7-V3 | Docs describe direct/object-table/indirectCpu/indirectGpu differences accurately. |

## Manual Validation Matrix

| Case | Mode | Scene | Required result |
|------|------|-------|-----------------|
| V1 | `directDynamicUbo` vs `directObjectTable` | Sponza | Pixel-level shadow parity except expected floating precision noise |
| V2 | `directObjectTable` vs `indirectCpu` | Sponza/Bistro | No missing or shifted shadows |
| V3 | `indirectCpu` vs `indirectGpuShared` | Bistro | No missing shadows; kept count reasonable |
| V4 | `indirectGpuShared` vs `indirectGpuCascade` | Bistro | No missing shadows; far cascade command count reduced |
| V5 | All supported modes | Resize/toggle/sun below horizon | Validation clean and fallback reason accurate |
| V6 | Overflow stress | Artificial high caster count | Clean fallback, no crash |

## Automated Verification

- `powershell -File Scripts/Verify-CI.ps1` must pass after each phase.
- Shader changes must regenerate and commit SPIR-V.
- GfxTests must cover:
  - `Gpu_ShadowObjectData` size/alignment.
  - `firstInstance` object index command construction.
  - indirect command struct parity.
  - shadow mode fallback resolution.
  - RHI indirect-count capability fallback.
  - barrier access/stage mapping for compute write -> indirect read.

## Merge Blockers

| Blocker | Description |
|---------|-------------|
| MB-1 | Any `indirectCpu`/`indirectGpu` mode still relies on per-draw dynamic UBO descriptor offsets. |
| MB-2 | GPU-generated draw counts require CPU readback. |
| MB-3 | Missing shadow casters in Sponza/Bistro manual validation. |
| MB-4 | Unsupported features crash instead of falling back. |
| MB-5 | Overlay does not expose effective mode and fallback reason. |
| MB-6 | Validation layers report descriptor, image layout, or indirect buffer access errors. |
