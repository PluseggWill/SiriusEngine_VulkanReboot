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

// Hi-Z ray march in view space. Returns true when the ray passes behind the closest surface.
// PROVISIONAL: fixed step size causes layered bands; 4-iter binary refine after first hit is a
// mitigation (not adaptive step / jitter). Camera still uses OpenGL clip Z — compare carefully.
bool Ssr_TraceHiZ(
    vec3 aRayOriginView,
    vec3 aRayDirView,
    mat4 aProj,
    vec2 aScreenSize,
    sampler2D aHiZ,
    int aMaxSteps,
    float aMaxDistance,
    float aThickness,
    float aHiZMaxMip,
    out vec2 aHitUV,
    out float aHitDepthDelta)
{
    const int maxSteps = max(aMaxSteps, 1);
    const float stepLen = aMaxDistance / float(maxSteps);
    vec3 pos = aRayOriginView;
    vec3 prev = aRayOriginView;
    aHitDepthDelta = 0.0;

    for (int i = 1; i <= maxSteps; ++i) {
        prev = pos;
        pos += aRayDirView * stepLen;
        const vec2 uv = Ao_ProjectViewPosToUv(pos, aProj);
        if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) {
            return false;
        }

        const float mip = clamp(float(i) / float(maxSteps) * aHiZMaxMip, 0.0, aHiZMaxMip);
        const float sceneDepth = Ssr_SampleHiZDepth(aHiZ, uv, mip);
        const float rayDepth = Ssr_ViewPosToNdcDepth(pos, aProj);
        const float depthDelta = rayDepth - sceneDepth;

        if (rayDepth >= sceneDepth && depthDelta <= aThickness) {
            // Binary refine between prev/pos to kill fixed-step "layering" bands.
            vec3 lo = prev;
            vec3 hi = pos;
            vec2 refinedUv = uv;
            float refinedDelta = depthDelta;
            for (int r = 0; r < 4; ++r) {
                const vec3 mid = mix(lo, hi, 0.5);
                const vec2 midUv = Ao_ProjectViewPosToUv(mid, aProj);
                if (midUv.x < 0.0 || midUv.x > 1.0 || midUv.y < 0.0 || midUv.y > 1.0) {
                    hi = mid;
                    continue;
                }
                const float midScene = Ssr_SampleHiZDepth(aHiZ, midUv, 0.0);
                const float midRay = Ssr_ViewPosToNdcDepth(mid, aProj);
                const float midDelta = midRay - midScene;
                if (midRay >= midScene) {
                    hi = mid;
                    refinedUv = midUv;
                    refinedDelta = midDelta;
                } else {
                    lo = mid;
                }
            }
            aHitUV = refinedUv;
            aHitDepthDelta = refinedDelta;
            return true;
        }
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
    if (abs(prevClip.w) < 1e-5) {
        return false;
    }

    const vec2 histUv = prevClip.xy / prevClip.w * 0.5 + 0.5;
    if (histUv.x < 0.0 || histUv.x > 1.0 || histUv.y < 0.0 || histUv.y > 1.0) {
        return false;
    }

    const vec3 histWorld = texture(aWorldPosTex, histUv).rgb;
    const float depthDiff = length(aHitWorld - histWorld);
    const float depthWeight = exp(-depthDiff / max(aDepthRejectSigma, 1e-4));
    if (depthWeight < 0.05) {
        return false;
    }

    aOutRgb = texture(aLitHistory, histUv).rgb;
    aOutConfidence = depthWeight;
    return true;
}
