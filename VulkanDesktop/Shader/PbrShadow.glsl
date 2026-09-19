// PbrShadow.glsl — directional CSM shadow compare (direct sun only). No #version.
// CONTRACT: shadowParams.x = SSR enabled; shadowParams.y = specular occlusion enabled;
// shadowParams.z = compare active (0/1); shadowParams.w = 1/shadowMapSize for PCF texel stride.
// cascadeSplits.xyz = distances along camera forward (same units as Gfx_ComputeCascadeSplitDistances);
// cascadeSplits.w = active cascade count (1–4). Must stay in sync with Gpu_LightingGlobals.
// lightViewProj[] must be Vulkan ZO clip Z [0,1] (Gfx_MakeVulkanOrthoReverseZ). See ClipDepth.glsl.
// Production path: Pbr_ShadowVisibilityArray + sampler2DArrayShadow. Pbr_ShadowVisibility (2D) is legacy/tests.
#include "ClipDepth.glsl"

void Pbr_ShadowProject(mat4 lightViewProj, vec3 worldPos, out vec2 shadowUv, out float compareDepth)
{
    vec4 projectedCoord = lightViewProj * vec4(worldPos, 1.0);
    projectedCoord /= projectedCoord.w;
    shadowUv = Clip_NdcXYToUv(projectedCoord.xy);
    compareDepth = Clip_ZToFramebufferDepth(projectedCoord.z);
}

float Pbr_ShadowCompareTap2D(sampler2DShadow shadowMap, vec2 shadowUv, float compareDepth)
{
    // reverse-Z GREATER_OR_EQUAL + border black (0): out-of-frustum taps pass compare → lit.
    return texture(shadowMap, vec3(shadowUv, compareDepth));
}

float Pbr_ShadowCompareTapArray(sampler2DArrayShadow shadowMap, vec2 shadowUv, float compareDepth, int layer)
{
    return texture(shadowMap, vec4(shadowUv, float(layer), compareDepth));
}

float Pbr_ComputeViewSpaceDepth(vec3 worldPos, vec3 cameraEye, vec3 cameraForward)
{
    return max(0.0, dot(worldPos - cameraEye, cameraForward));
}

int Pbr_SelectCascadeIndex(float viewDepth, vec4 cascadeSplits)
{
    const int count = int(cascadeSplits.w + 0.5);
    if (count <= 1) {
        return 0;
    }
    if (viewDepth <= cascadeSplits.x) {
        return 0;
    }
    if (count <= 2 || viewDepth <= cascadeSplits.y) {
        return 1;
    }
    if (count <= 3 || viewDepth <= cascadeSplits.z) {
        return 2;
    }
    return min(count - 1, 3);
}

// Receiver-plane correction keeps every PCF tap on the receiving surface.
// A single center depth for all taps falsely shadows sloping walls/roofs.
vec2 Pbr_ReceiverDepthGradient(mat4 lightViewProj, vec3 geometricNormal)
{
    const vec3 shadowNormal = transpose(inverse(mat3(lightViewProj))) * geometricNormal;
    if (abs(shadowNormal.z) < 1e-6) {
        return vec2(0.0);
    }
    // Shadow UV has half the scale of clip XY; Z is already Vulkan [0,1].
    return clamp(-2.0 * shadowNormal.xy / shadowNormal.z, vec2(-1.0), vec2(1.0));
}

float Pbr_SampleShadowCascade(sampler2DArrayShadow shadowMap, mat4 lightViewProj,
                              vec3 worldPos, vec3 geometricNormal, float texel, int cascade)
{
    vec2 shadowUv;
    float compareDepth;
    Pbr_ShadowProject(lightViewProj, worldPos, shadowUv, compareDepth);
    if (compareDepth < 0.0 || compareDepth > 1.0 ||
        any(lessThan(shadowUv, vec2(0.0))) || any(greaterThan(shadowUv, vec2(1.0)))) {
        return 1.0;
    }

    const vec2 depthGradient = Pbr_ReceiverDepthGradient(lightViewProj, geometricNormal);
    // Hardware bilinear comparison still compares four texels to one reference.
    // Cover its sub-texel depth difference, plus a small numerical error margin.
    // Reverse Z requires a POSITIVE receiver bias (towards the light).
    const float receiverBias = 2e-6 + texel * dot(abs(depthGradient), vec2(0.75));
    if (texel <= 0.0) {
        return Pbr_ShadowCompareTapArray(shadowMap, shadowUv, compareDepth + receiverBias, cascade);
    }

    float visibility = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            const vec2 offset = vec2(x, y) * texel;
            const float tapDepth = compareDepth + dot(depthGradient, offset) + receiverBias;
            visibility += Pbr_ShadowCompareTapArray(shadowMap, shadowUv + offset, tapDepth, cascade);
        }
    }
    return visibility / 9.0;
}

float Pbr_ShadowVisibilityArray(sampler2DArrayShadow shadowMap, mat4 lightViewProj[4],
                                vec3 worldPos, vec3 geometricNormal, vec4 shadowParams,
                                vec4 cascadeSplits, vec3 cameraEye, vec3 cameraForward)
{
    if (shadowParams.z < 0.5) {
        return 1.0;
    }

    const float viewDepth = Pbr_ComputeViewSpaceDepth(worldPos, cameraEye, cameraForward);
    const int cascade = Pbr_SelectCascadeIndex(viewDepth, cascadeSplits);
    const float visibility = Pbr_SampleShadowCascade(shadowMap, lightViewProj[cascade],
                                                    worldPos, geometricNormal, shadowParams.w, cascade);
    const int count = int(cascadeSplits.w + 0.5);
    if (cascade + 1 >= count) {
        return visibility;
    }

    // The CPU expands the next slice into this final 10% interval. Blend only
    // near a split, so most pixels retain the original nine-comparison cost.
    const float previousSplit = cascade == 0 ? 0.0 : cascadeSplits[cascade - 1];
    const float split = cascadeSplits[cascade];
    const float blendStart = split - (split - previousSplit) * 0.1;
    const float blendWeight = smoothstep(blendStart, split, viewDepth);
    if (blendWeight <= 0.0) {
        return visibility;
    }

    const float nextVisibility = Pbr_SampleShadowCascade(shadowMap, lightViewProj[cascade + 1],
                                                        worldPos, geometricNormal, shadowParams.w, cascade + 1);
    return mix(visibility, nextVisibility, blendWeight);
}

// Legacy single-cascade entry (tests / fallback when cascadeSplits.w <= 1).
float Pbr_ShadowVisibility(sampler2DShadow shadowMap, mat4 lightViewProj, vec3 worldPos, vec4 shadowParams)
{
    if (shadowParams.z < 0.5) {
        return 1.0;
    }

    vec2 shadowUv;
    float compareDepth;
    Pbr_ShadowProject(lightViewProj, worldPos, shadowUv, compareDepth);

    const float texel = shadowParams.w;
    if (texel <= 0.0) {
        return Pbr_ShadowCompareTap2D(shadowMap, shadowUv, compareDepth);
    }

    float visibility = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            const vec2 offset = vec2(float(x), float(y)) * texel;
            visibility += Pbr_ShadowCompareTap2D(shadowMap, shadowUv + offset, compareDepth);
        }
    }
    return visibility / 9.0;
}

int Pbr_ShadowCascadeIndex(vec3 worldPos, vec4 cascadeSplits, vec3 cameraEye, vec3 cameraForward)
{
    const float viewDepth = Pbr_ComputeViewSpaceDepth(worldPos, cameraEye, cameraForward);
    return Pbr_SelectCascadeIndex(viewDepth, cascadeSplits);
}

vec3 Pbr_CascadeDebugTint(int cascadeIndex)
{
    const vec3 tints[4] = vec3[4](
        vec3(1.0, 0.35, 0.35),
        vec3(0.35, 1.0, 0.35),
        vec3(0.35, 0.55, 1.0),
        vec3(1.0, 0.85, 0.35));
    return tints[clamp(cascadeIndex, 0, 3)];
}
