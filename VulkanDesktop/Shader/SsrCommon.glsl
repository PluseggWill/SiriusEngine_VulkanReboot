// Shared Hi-Z screen-space reflection utilities (SsrTrace.comp).

#include "AoCommon.glsl"

float Ssr_ViewPosToNdcDepth(vec3 aViewPos, mat4 aProj)
{
    const vec4 clip = aProj * vec4(aViewPos, 1.0);
    return clip.z / clip.w;
}

float Ssr_SampleHiZDepth(sampler2D aHiZ, vec2 aUV, float aMip)
{
    return textureLod(aHiZ, aUV, aMip).r;
}

// Fade SSR near screen borders (source and hit UV).
float Ssr_EdgeFade(vec2 aUV, float aMargin)
{
    const float margin = max(aMargin, 1e-4);
    const vec2 dist = min(aUV, 1.0 - aUV);
    return smoothstep(0.0, margin, min(dist.x, dist.y));
}

// Smooth roughness gate: full weight below fadeStart, zero at maxRoughness.
float Ssr_RoughnessWeight(float aRoughness, float aMaxRoughness, float aFadeStartFrac)
{
    const float maxRough = max(aMaxRoughness, 1e-4);
    const float fadeStart = maxRough * clamp(aFadeStartFrac, 0.0, 0.95);
    return 1.0 - smoothstep(fadeStart, maxRough, aRoughness);
}

// Attenuate dielectric (low metallic) misuse — asphalt/foliage/walls stay quieter.
float Ssr_MetallicWeight(float aMetallic, float aDielectricScale)
{
    const float scale = clamp(aDielectricScale, 0.0, 1.0);
    return mix(scale, 1.0, smoothstep(0.0, 0.12, aMetallic));
}

// Thickness-tight hit confidence from Hi-Z depth delta (0 = weak/thick mismatch).
float Ssr_HitThicknessWeight(float aDepthDelta, float aThickness)
{
    const float thickness = max(aThickness, 1e-4);
    const float tight = thickness * 0.35;
    return 1.0 - smoothstep(tight, thickness, max(aDepthDelta, 0.0));
}

// Reject backfaces / mis-layer hits at the reflection intersection.
float Ssr_HitNormalWeight(vec3 aHitNormalView, vec3 aReflectDirView, vec3 aViewDirAtHitView)
{
    if (dot(aHitNormalView, aViewDirAtHitView) <= 0.0) {
        return 0.0;
    }
    if (dot(aHitNormalView, aReflectDirView) > 0.05) {
        return 0.0;
    }
    return 1.0;
}

// Stored camera NDC depth -> positive view distance (camera currently uses RH_NO).
// Thickness is measured in world units; no depth-range remap is applied.
float Ssr_SurfaceDepth(sampler2D depthTexture, vec2 uv)
{
    ivec2 size = textureSize(depthTexture, 0);
    return texelFetch(depthTexture, clamp(ivec2(uv * vec2(size)), ivec2(0), size - 1), 0).r;
}

float Ssr_ViewDistance(float depth, mat4 proj)
{
    return proj[3][2] / (depth + proj[2][2]);
}

// Screen-space stepping with perspective-correct view positions. Coarse Hi-Z
// minima are bounds, not surfaces; only mip zero can confirm an intersection.
bool Ssr_TraceHiZ(
    vec3 origin, vec3 direction, mat4 proj, vec2 screenSize, sampler2D hiZ,
    int maxSteps, float maxDistance, float thickness, float hiZMaxMip,
    out vec2 hitUV, out float hitDelta)
{
    hitUV = vec2(0.0);
    hitDelta = 0.0;
    float distanceLimit = maxDistance;
    if (direction.z > 0.0) distanceLimit = min(distanceLimit, (-max(0.01, proj[3][2] / (proj[2][2] - 1.0)) - origin.z) / direction.z);
    if (distanceLimit <= 0.0) return false;
    vec3 end = origin + direction * distanceLimit;
    vec4 clip0 = proj * vec4(origin, 1.0);
    vec4 clip1 = proj * vec4(end, 1.0);
    if (clip0.w <= 0.0 || clip1.w <= 0.0) return false;
    vec2 uv0 = clip0.xy / clip0.w * 0.5 + 0.5;
    vec2 uv1 = clip1.xy / clip1.w * 0.5 + 0.5;
    float k0 = 1.0 / clip0.w;
    float k1 = 1.0 / clip1.w;
    vec3 q0 = origin * k0;
    vec3 q1 = end * k1;
    float pixels = length((uv1 - uv0) * screenSize);
    int steps = min(max(maxSteps, 1), max(int(ceil(pixels)), 1));
    float previousT = 0.0;
    float previousDelta = -thickness;
    for (int i = 1; i <= steps; ++i) {
        float t = float(i) / float(steps);
        vec2 uv = mix(uv0, uv1, t);
        if (any(lessThanEqual(uv, vec2(0.0))) || any(greaterThanEqual(uv, vec2(1.0)))) return false;
        vec3 pos = mix(q0, q1, t) / mix(k0, k1, t);
        float depth = Ssr_SurfaceDepth(hiZ, uv);
        float delta = -pos.z - Ssr_ViewDistance(depth, proj);
        if (depth < 1.0 && delta >= 0.0 && previousDelta < 0.0) {
            float lo = previousT;
            float hi = t;
            for (int r = 0; r < 8; ++r) {
                float mid = (lo + hi) * 0.5;
                vec2 midUV = mix(uv0, uv1, mid);
                vec3 midPos = mix(q0, q1, mid) / mix(k0, k1, mid);
                float midDelta = -midPos.z - Ssr_ViewDistance(Ssr_SurfaceDepth(hiZ, midUV), proj);
                if (midDelta >= 0.0) hi = mid; else lo = mid;
            }
            vec2 refinedUV = mix(uv0, uv1, hi);
            vec3 refinedPos = mix(q0, q1, hi) / mix(k0, k1, hi);
            float refinedDelta = -refinedPos.z - Ssr_ViewDistance(Ssr_SurfaceDepth(hiZ, refinedUV), proj);
            // Silhouettes can bracket a discontinuity without hitting a surface.
            if (refinedDelta >= 0.0 && refinedDelta <= thickness && length((refinedUV - uv0) * screenSize) > 2.0) {
                hitUV = refinedUV;
                hitDelta = refinedDelta;
                return true;
            }
        }
        previousT = t;
        previousDelta = delta;
    }
    return false;
}

// Sample previous-frame lit HDR at the hit world position (temporal reprojection).
bool Ssr_SampleLitHdrHistory(
    sampler2D aLitHistory,
    sampler2D aWorldPosTex,
    vec3 aHitWorld,
    mat4 aPrevViewProj,
    float aHistoryValid,
    float aDepthRejectSigma,
    out vec3 aOutRgb,
    out float aOutConfidence)
{
    aOutRgb = vec3(0.0);
    aOutConfidence = 0.0;
    if (aHistoryValid < 0.5) {
        return false;
    }

    const vec4 prevClip = aPrevViewProj * vec4(aHitWorld, 1.0);
    if (prevClip.w <= 1e-5) {
        return false;
    }

    const vec2 histUv = prevClip.xy / prevClip.w * 0.5 + 0.5;
    if (histUv.x < 0.0 || histUv.x > 1.0 || histUv.y < 0.0 || histUv.y > 1.0) {
        return false;
    }

    const ivec2 size = textureSize(aWorldPosTex, 0);
    const vec4 previousSurface = texelFetch(aWorldPosTex, clamp(ivec2(histUv * vec2(size)), ivec2(0), size - 1), 0);
    if (previousSurface.a < 0.5) return false;
    const vec3 histWorld = previousSurface.rgb;
    const float depthDiff = length(aHitWorld - histWorld);
    const float depthWeight = exp(-depthDiff / max(aDepthRejectSigma, 1e-4));
    if (depthWeight < 0.05) {
        return false;
    }

    aOutRgb = texture(aLitHistory, histUv).rgb;
    aOutConfidence = depthWeight;
    return true;
}
