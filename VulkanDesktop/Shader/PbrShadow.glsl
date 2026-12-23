// Include after LightingGlobals and the layered shadowMap sampler.
// Reverse-Z Vulkan ZO matrices, GREATER_OR_EQUAL comparison.
#include "ClipDepth.glsl"

float Pbr_ShadowViewDepth(vec3 worldPos)
{
    return dot(lightingGlobals.shadowViewDepth, vec4(worldPos, 1.0));
}

int Pbr_SelectCascadeIndex(float viewDepth)
{
    const int count = clamp(int(lightingGlobals.cascadeSplits.w + 0.5), 1, 4);
    for (int i = 0; i < count - 1; ++i) {
        if (viewDepth <= lightingGlobals.cascadeSplits[i]) {
            return i;
        }
    }
    return count - 1;
}

bool Pbr_ShadowCoordIsValid(vec2 shadowUv, float compareDepth)
{
    return shadowUv.x >= 0.0 && shadowUv.x <= 1.0 && shadowUv.y >= 0.0 && shadowUv.y <= 1.0 && compareDepth >= 0.0 && compareDepth <= 1.0;
}

float Pbr_ShadowCompareTapArray(vec2 shadowUv, float compareDepth, int layer)
{
    if (!Pbr_ShadowCoordIsValid(shadowUv, compareDepth)) {
        return 1.0;
    }
    return texture(shadowMap, vec4(shadowUv, float(layer), compareDepth));
}

float Pbr_SampleShadowCascade(vec3 worldPos, vec3 geometricNormal, int cascade)
{
    const mat4 lightViewProj = lightingGlobals.lightViewProj[cascade];
    const vec3 shadowNormal = transpose(inverse(mat3(lightViewProj))) * geometricNormal;
    // Screen derivatives can yield either winding. Offset toward the light (+Z in reverse Z).
    const float normalBias = lightingGlobals.cascadeTexelSize[cascade] * lightingGlobals.shadowExtra.y;
    const vec3 receiver = worldPos + geometricNormal * sign(shadowNormal.z) * normalBias;
    const vec4 projected = lightViewProj * vec4(receiver, 1.0);
    const vec2 shadowUv = Clip_NdcXYToUv(projected.xy / projected.w);
    const float compareDepth = Clip_ZToFramebufferDepth(projected.z / projected.w);
    if (!Pbr_ShadowCoordIsValid(shadowUv, compareDepth)) {
        return 1.0;
    }

    // Receiver-plane correction keeps PCF taps on sloping surfaces. UV is half the clip XY scale.
    const vec2 depthGradient = abs(shadowNormal.z) < 1e-6 ? vec2(0.0)
        : clamp(-2.0 * shadowNormal.xy / shadowNormal.z, vec2(-1.0), vec2(1.0));
    const float texel = lightingGlobals.shadowParams.w;
    // Hardware bilinear comparison uses one reference for four texels.
    const float receiverBias = 2e-6 + texel * dot(abs(depthGradient), vec2(0.75));
    if (texel <= 0.0) {
        return Pbr_ShadowCompareTapArray(shadowUv, compareDepth + receiverBias, cascade);
    }

    float visibility = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            const vec2 offset = vec2(x, y) * texel;
            const float tapDepth = compareDepth + dot(depthGradient, offset) + receiverBias;
            visibility += Pbr_ShadowCompareTapArray(shadowUv + offset, tapDepth, cascade);
        }
    }
    return visibility / 9.0;
}

float Pbr_ShadowVisibilityArray(vec3 worldPos, vec3 geometricNormal, float viewDepth)
{
    if (lightingGlobals.shadowParams.z < 0.5 || viewDepth >= lightingGlobals.shadowExtra.x) {
        return 1.0;
    }

    const float normalLengthSq = dot(geometricNormal, geometricNormal);
    const vec3 normal = normalLengthSq > 1e-20 ? geometricNormal * inversesqrt(normalLengthSq) : vec3(0.0);
    const int cascade = Pbr_SelectCascadeIndex(viewDepth);
    const float visibility = Pbr_SampleShadowCascade(worldPos, normal, cascade);

    // Match Gfx_ComputeCsmSetup's overlap and fade the last layer to fully lit.
    const bool last = cascade + 1 >= int(lightingGlobals.cascadeSplits.w + 0.5);
    const float previousSplit = cascade == 0 ? lightingGlobals.shadowExtra.w : lightingGlobals.cascadeSplits[cascade - 1];
    const float split = last ? lightingGlobals.shadowExtra.x : lightingGlobals.cascadeSplits[cascade];
    const float blendStart = split - (split - previousSplit) * lightingGlobals.shadowExtra.z;
    if (viewDepth <= blendStart || blendStart >= split) {
        return visibility;
    }
    const float nextVisibility = last ? 1.0 : Pbr_SampleShadowCascade(worldPos, normal, cascade + 1);
    return mix(visibility, nextVisibility, smoothstep(blendStart, split, viewDepth));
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

vec3 Pbr_ShadowDebugColor(float visibility, float viewDepth, bool cascadeOnly)
{
    const vec3 tint = Pbr_CascadeDebugTint(Pbr_SelectCascadeIndex(viewDepth));
    return mix(vec3(visibility), tint, cascadeOnly ? 1.0 : lightingGlobals.iblParams.w);
}
