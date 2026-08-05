// PbrShadow.glsl — directional shadow compare (direct sun only). No #version.
// CONTRACT: shadowParams.x = SSR enabled; shadowParams.y = specular occlusion enabled;
// shadowParams.z = compare active (0/1); shadowParams.w = active cascade count.
// IBL diffuse is not modulated by sun shadow; specular IBL uses sunShadow in deferred/forward.
// lightViewProj must be Vulkan ZO clip Z [0,1] (Gfx_MakeVulkanOrthoReverseZ). See ClipDepth.glsl.
#include "ClipDepth.glsl"

void Pbr_ShadowProject(mat4 lightViewProj, vec3 worldPos, out vec2 shadowUv, out float compareDepth)
{
    vec4 projectedCoord = lightViewProj * vec4(worldPos, 1.0);
    projectedCoord /= projectedCoord.w;
    shadowUv = Clip_NdcXYToUv(projectedCoord.xy);
    compareDepth = Clip_ZToFramebufferDepth(projectedCoord.z);
}

bool Pbr_ShadowCoordIsValid(vec2 shadowUv, float compareDepth)
{
    return shadowUv.x >= 0.0 && shadowUv.x <= 1.0 && shadowUv.y >= 0.0 && shadowUv.y <= 1.0 && compareDepth >= 0.0 && compareDepth <= 1.0;
}

float Pbr_ShadowCompareTap(sampler2DShadow shadowMap, vec2 shadowUv, float compareDepth)
{
    if (!Pbr_ShadowCoordIsValid(shadowUv, compareDepth)) {
        return 1.0;
    }

    // reverse-Z GREATER_OR_EQUAL. Out-of-frustum taps are explicitly lit above.
    return texture(shadowMap, vec3(shadowUv, compareDepth));
}

float Pbr_ShadowViewDepth(vec3 worldPos, vec3 viewWorldPos, vec3 viewForward)
{
    const vec3 safeForward = dot(viewForward, viewForward) > 1e-6 ? normalize(viewForward) : vec3(0.0, 0.0, -1.0);
    return max(dot(worldPos - viewWorldPos, safeForward), 0.0);
}

uint Pbr_SelectShadowCascadeByDepth(float viewDepth, vec4 cascadeSplits, vec4 shadowParams)
{
    const uint cascadeCount = clamp(uint(shadowParams.w + 0.5), 1u, 4u);
    for (uint i = 0u; i < cascadeCount - 1u; ++i) {
        if (viewDepth <= cascadeSplits[i]) {
            return i;
        }
    }
    return cascadeCount - 1u;
}

uint Pbr_SelectShadowCascade(vec3 worldPos, vec3 viewWorldPos, vec3 viewForward, vec4 cascadeSplits, vec4 shadowParams)
{
    return Pbr_SelectShadowCascadeByDepth(Pbr_ShadowViewDepth(worldPos, viewWorldPos, viewForward), cascadeSplits, shadowParams);
}

float Pbr_ShadowCompareCascade(sampler2DShadow shadowMap, mat4 lightViewProj, vec4 atlasScaleOffset, vec3 worldPos, float atlasTexelSize)
{
    vec2 shadowUv;
    float compareDepth;
    Pbr_ShadowProject(lightViewProj, worldPos, shadowUv, compareDepth);
    if (!Pbr_ShadowCoordIsValid(shadowUv, compareDepth)) {
        return 1.0;
    }

    const vec2 atlasUv = shadowUv * atlasScaleOffset.xy + atlasScaleOffset.zw;
    const vec2 atlasMin = atlasScaleOffset.zw;
    const vec2 atlasMax = atlasScaleOffset.zw + atlasScaleOffset.xy;
    float visibility = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            const vec2 tapUv = atlasUv + vec2(float(x), float(y)) * atlasTexelSize;
            visibility += tapUv.x >= atlasMin.x && tapUv.x <= atlasMax.x && tapUv.y >= atlasMin.y && tapUv.y <= atlasMax.y ? Pbr_ShadowCompareTap(shadowMap, tapUv, compareDepth) : 1.0;
        }
    }
    return visibility / 9.0;
}

float Pbr_ShadowVisibilityCsm(sampler2DShadow shadowMap, mat4 lightViewProj[4], vec4 cascadeSplits, vec4 cascadeTexelSize, vec4 cascadeAtlasScaleOffset[4], vec3 worldPos,
                              vec3 worldNormal, vec3 viewWorldPos, vec3 viewForward, vec4 shadowParams, vec4 shadowExtra)
{
    if (shadowParams.z < 0.5) {
        return 1.0;
    }

    const uint cascadeCount = clamp(uint(shadowParams.w + 0.5), 1u, 4u);
    const float viewDepth = Pbr_ShadowViewDepth(worldPos, viewWorldPos, viewForward);
    const uint cascadeIndex = Pbr_SelectShadowCascadeByDepth(viewDepth, cascadeSplits, shadowParams);
    const vec3 safeNormal = dot(worldNormal, worldNormal) > 1e-6 ? normalize(worldNormal) : vec3(0.0);
    const vec3 normalOffset = safeNormal * cascadeTexelSize[cascadeIndex] * shadowExtra.y;
    const float visibility = Pbr_ShadowCompareCascade(shadowMap, lightViewProj[cascadeIndex], cascadeAtlasScaleOffset[cascadeIndex], worldPos + normalOffset, shadowExtra.x);

    if (cascadeIndex + 1u >= cascadeCount) {
        const float farSplit = cascadeSplits[cascadeIndex];
        const float farFadeWidth = max(farSplit * shadowExtra.z, 0.001);
        const float farFade = smoothstep(farSplit - farFadeWidth, farSplit, viewDepth);
        return mix(visibility, 1.0, farFade);
    }

    const float splitEnd = cascadeSplits[cascadeIndex];
    const float fadeWidth = max(splitEnd * shadowExtra.z, 0.001);
    const float fade = smoothstep(splitEnd - fadeWidth, splitEnd, viewDepth);
    if (fade <= 0.0) {
        return visibility;
    }

    const vec3 nextOffset = safeNormal * cascadeTexelSize[cascadeIndex + 1u] * shadowExtra.y;
    const float nextVisibility = Pbr_ShadowCompareCascade(shadowMap, lightViewProj[cascadeIndex + 1u], cascadeAtlasScaleOffset[cascadeIndex + 1u], worldPos + nextOffset, shadowExtra.x);
    return mix(visibility, nextVisibility, fade);
}

float Pbr_ShadowVisibility(sampler2DShadow shadowMap, mat4 lightViewProj, vec3 worldPos, vec4 shadowParams)
{
    if (shadowParams.z < 0.5) {
        return 1.0;
    }

    vec2 shadowUv;
    float compareDepth;
    Pbr_ShadowProject(lightViewProj, worldPos, shadowUv, compareDepth);
    if (!Pbr_ShadowCoordIsValid(shadowUv, compareDepth)) {
        return 1.0;
    }

    const float texel = shadowParams.w;
    if (texel <= 0.0) {
        return Pbr_ShadowCompareTap(shadowMap, shadowUv, compareDepth);
    }

    // 3x3 PCF — stable contact shadows without single-tap noise.
    float visibility = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            const vec2 offset = vec2(float(x), float(y)) * texel;
            visibility += Pbr_ShadowCompareTap(shadowMap, shadowUv + offset, compareDepth);
        }
    }
    return visibility / 9.0;
}
