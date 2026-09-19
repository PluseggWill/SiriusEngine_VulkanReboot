#version 450

// FG v0: clustered deferred resolve — Cook-Torrance direct PBR + IBL + shadow (S5).
#include "PbrDirect.glsl"
#include "PbrIbl.glsl"
#include "PbrShadow.glsl"
#include "DdgiCommon.glsl"

const uint kMaxLightsPerCluster = 8u;
const uint kSunLightIndex = 0u;
const uint kDebugViewDepth = 1u;
const uint kDebugViewWorldNormal = 2u;
const uint kDebugViewShadowMap = 3u;
const uint kDebugViewAo = 4u;
const uint kDebugViewHiZ = 5u;
const uint kDebugViewDdgi = 6u;
const uint kDebugViewMotionVectors = 7u;

struct ClusterLight {
    vec4 direction;
    vec4 color;
};

struct ClusterLightList {
    uint lightCount;
    uint lightIndices[kMaxLightsPerCluster];
};

layout(push_constant) uniform PushConstants {
    uvec4 grid;              // tilesX, tilesY, tileSize, depthSlice
    vec4 ambientColor;
    vec4 viewWorldPos;
    vec4 aoAndDebug;         // x = aoEnabled, y = aoIntensity, z = Gfx_DebugViewMode, w = aoPower
    vec4 contactSoftParams;  // x = contact soft enabled, y = ddgi enabled, z = ddgi intensity, w = ddgi debug overlay
    uvec4 ddgiProbeCounts;   // xyz = probe counts; w = feature flags (bit0 cones, bit2 local probe)
    vec4 ddgiVolumeMin;
    vec4 ddgiVolumeMax;
    mat4 invViewProj;
} pc;

layout(set = 0, binding = 0) uniform sampler2D gbufferAlbedo;
layout(set = 0, binding = 1) uniform sampler2D gbufferNormalRoughness;
layout(set = 0, binding = 2) readonly buffer Lights {
    ClusterLight lights[];
};
layout(set = 0, binding = 3) readonly buffer ClusterLists {
    ClusterLightList lists[];
};
layout(set = 0, binding = 4) uniform sampler2D gbufferDepth;
layout(set = 0, binding = 5) uniform LightingGlobals {
    mat4 lightViewProj[4];
    vec4 shadowParams;  // x = SSR enabled, y = specular occlusion enabled, z = compare active (0/1), w = 1/shadowMapSize
    vec4 iblParams;     // x = intensity, y = enabled, z = prefilter max mip, w = cascade debug tint
    vec4 cascadeSplits; // xyz = view-space far splits; w = cascade count
} lightingGlobals;
layout(set = 0, binding = 6) uniform sampler2DArrayShadow shadowMap;
layout(set = 0, binding = 7) uniform samplerCube irradianceMap;
layout(set = 0, binding = 8) uniform samplerCube prefilterMap;
layout(set = 0, binding = 9) uniform sampler2D brdfLut;
layout(set = 0, binding = 10) uniform samplerCube skyMap;
// binding 11: non-compare depth read (descriptor parity; optional tooling).
layout(set = 0, binding = 11) uniform sampler2DArray shadowMapDepth;
layout(set = 0, binding = 12) uniform sampler2D gbufferWorldPosition;
layout(set = 0, binding = 13) uniform sampler2D aoMap;
layout(set = 0, binding = 14) uniform sampler2D hiZPyramid;
layout(set = 0, binding = 15) uniform sampler2D ddgiProbeAtlas;
layout(set = 0, binding = 16) uniform sampler2D ddgiVisibilityAtlas;
layout(set = 0, binding = 17) uniform sampler2D ssrMap;
layout(set = 0, binding = 18) uniform sampler2D bentNormalMap;
layout(set = 0, binding = 19) uniform sampler2D motionVectorsMap;

layout(location = 0) in vec2 vUV;
layout(set = 0, binding = 20) uniform sampler2D gbufferEmissionOcclusion;
layout(location = 0) out vec4 outColor;

vec3 reconstructWorldPos(vec2 aUV, float aDepth)
{
    // aDepth = G-buffer clip Z (camera convention). Shadow uses ZO lightViewProj + ClipDepth.glsl.
    const vec4 ndc = vec4(aUV * 2.0 - 1.0, aDepth, 1.0);
    const vec4 worldH = pc.invViewProj * ndc;
    return worldH.xyz / worldH.w;
}

vec3 cameraForwardWorld()
{
    // Inverse projection is projective: unproject a point, then subtract the camera eye.
    const vec4 farPoint = pc.invViewProj * vec4(0.0, 0.0, 1.0, 1.0);
    return normalize(farPoint.xyz / farPoint.w - pc.viewWorldPos.xyz);
}

vec4 applyDebugView(vec4 aLitColor, vec3 aWorldNormal, float aDepth, vec3 aWorldPos, vec2 aUV, float aAo)
{
    const uint viewMode = uint(pc.aoAndDebug.z + 0.5);
    if (viewMode == kDebugViewDepth) {
        return vec4(vec3(aDepth), 1.0);
    }
    if (viewMode == kDebugViewWorldNormal) {
        return vec4(normalize(aWorldNormal) * 0.5 + 0.5, 1.0);
    }
    if (viewMode == kDebugViewShadowMap) {
        if (aDepth >= 0.999) {
            return vec4(0.0, 0.0, 0.0, 1.0);
        }
        const vec3 camForward = cameraForwardWorld();
        const float visibility = Pbr_ShadowVisibilityArray(shadowMap, lightingGlobals.lightViewProj, aWorldPos, cross(dFdx(aWorldPos), dFdy(aWorldPos)), lightingGlobals.shadowParams,
                                                             lightingGlobals.cascadeSplits, pc.viewWorldPos.xyz, camForward);
        if (lightingGlobals.iblParams.w > 0.001) {
            const int cascade = Pbr_ShadowCascadeIndex(aWorldPos, lightingGlobals.cascadeSplits, pc.viewWorldPos.xyz, camForward);
            return vec4(mix(vec3(visibility), Pbr_CascadeDebugTint(cascade), lightingGlobals.iblParams.w), 1.0);
        }
        return vec4(vec3(visibility), 1.0);
    }
    if (viewMode == kDebugViewAo) {
        return vec4(vec3(aAo), 1.0);
    }
    if ( viewMode == kDebugViewHiZ ) {
        // Sample full mip chain (requires multi-level image view). Remap ZO depth for visibility.
        const int  levels = textureQueryLevels( hiZPyramid );
        const uint mip    = min( pc.grid.w, uint( max( levels - 1, 0 ) ) );
        const float hiZ   = textureLod( hiZPyramid, aUV, float( mip ) ).r;
        const float vis   = pow( clamp( 1.0 - hiZ, 0.0, 1.0 ), 0.45 );
        return vec4( vec3( vis ), 1.0 );
    }
    if (viewMode == kDebugViewDdgi) {
        return aLitColor;
    }
    if (viewMode == kDebugViewMotionVectors) {
        // Signed bipolar: 0.5 = no motion. Scale ~32 so ~1px @1080p is visible.
        const vec2 mv = texture(motionVectorsMap, aUV).xy;
        return vec4(mv * 32.0 + 0.5, 0.5, 1.0);
    }
    return aLitColor;
}

vec4 sampleDdgiIrradiance(vec3 position, vec3 normal)
{
    if (pc.contactSoftParams.y < 0.5) {
        return vec4(0);
    }
    vec4 probeSample = DdgiGatherWithCoverage(ddgiProbeAtlas, ddgiVisibilityAtlas, position, normal,
                                        max(pc.ddgiProbeCounts.xyz, uvec3(1)),
                                        pc.ddgiVolumeMin.xyz, pc.ddgiVolumeMax.xyz, pc.ddgiVolumeMax.w);
    probeSample.rgb *= pc.contactSoftParams.z;
    return probeSample;
}

vec3 sampleDdgiDebugView(vec3 position, vec3 normal)
{
    const vec4 probeSample = sampleDdgiIrradiance(position, normal);
    return probeSample.rgb * probeSample.a / 3.14159265;
}

void main()
{
    const vec4 albedoMetallic = texture(gbufferAlbedo, vUV);
    const vec3 albedo = albedoMetallic.rgb;
    const float metallic = albedoMetallic.a;
    const vec4 normalRoughness = texture(gbufferNormalRoughness, vUV);
    const vec3 N = normalize(normalRoughness.xyz);
    const float roughness = normalRoughness.w;
    const float depth = texture(gbufferDepth, vUV).r;

    // The world-position target is RGBA16F: at large scene coordinates its
    // quantization creates shadow bands and changes with camera rasterization.
    // Reconstruct from D32 and the same jittered projection used by G-buffer.
    const vec3 worldPos = reconstructWorldPos(vUV, depth);

    const vec3 V = normalize(pc.viewWorldPos.xyz - worldPos);

    if (depth >= 0.999) {
        outColor = vec4(Pbr_SampleSky(skyMap, worldPos, pc.viewWorldPos.xyz), 1.0);
        return;
    }

    const uint tileX = uint(gl_FragCoord.x) / pc.grid.z;
    const uint tileY = uint(gl_FragCoord.y) / pc.grid.z;
    const uint clusterId = tileX + tileY * pc.grid.x + pc.grid.w * pc.grid.x * pc.grid.y;

    float sunShadow = Pbr_ShadowVisibilityArray(shadowMap, lightingGlobals.lightViewProj, worldPos, cross(dFdx(worldPos), dFdy(worldPos)), lightingGlobals.shadowParams, lightingGlobals.cascadeSplits,
                                                pc.viewWorldPos.xyz, cameraForwardWorld());
    float ao = texture(aoMap, vUV).r;
    if (pc.contactSoftParams.x > 0.5) {
        const vec2 contact = texture(aoMap, vUV).rg;
        ao = contact.r;
        sunShadow = contact.g;
    }

    const uint iblEnabled = uint(lightingGlobals.iblParams.y + 0.5);
    const float iblIntensity = lightingGlobals.iblParams.x;
    const vec3 R = reflect(-V, N);
    const float NdotV = max(dot(N, V), 0.0);
    const vec3 F0 = mix(vec3(PBR_DIELECTRIC_F0), albedo, metallic);
    const vec3 F = Pbr_FresnelSchlick(NdotV, F0);
    const vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);
    vec3 diffuseAmbient = vec3(0.0);
    vec3 specularIbl = vec3(0.0);
    if (iblEnabled != 0u) {
        const float clampedRoughness = clamp(max(roughness, PBR_MIN_ROUGHNESS), 0.0, 1.0);
        diffuseAmbient = Pbr_SampleIrradiance(irradianceMap, N) * kD * albedo * iblIntensity;
        const vec3  prefilteredColor = Pbr_SamplePrefilter(prefilterMap, R, clampedRoughness, lightingGlobals.iblParams.z);
        const vec2  brdf             = Pbr_BrdfLut(NdotV, clampedRoughness, brdfLut);
        vec3 specularEnv = prefilteredColor * (F * brdf.x + brdf.y) * sunShadow * iblIntensity;
        const uint featureFlags = pc.ddgiProbeCounts.w;
        const bool localProbe = (featureFlags & 2u) != 0u;
        if (localProbe) {
            const vec3 probeMin = pc.ddgiVolumeMin.xyz;
            const vec3 probeMax = pc.ddgiVolumeMax.xyz;
            const vec3 boxCenter = 0.5 * (probeMin + probeMax);
            const vec3 boxExtents = max(0.5 * (probeMax - probeMin), vec3(1e-4));
            const vec3 rel = abs(worldPos - boxCenter) / boxExtents;
            const float probeWeight = clamp(1.0 - max(rel.x, max(rel.y, rel.z)), 0.0, 1.0) * pc.contactSoftParams.z;
            const vec3 probeSpec = Pbr_SampleParallaxBoxProbe(prefilterMap, worldPos, R, probeMin, probeMax, clampedRoughness, lightingGlobals.iblParams.z);
            specularEnv = mix(specularEnv, probeSpec * iblIntensity, probeWeight);
        }
        specularIbl = specularEnv;
        const float ssrEnabled = lightingGlobals.shadowParams.x;
        if (ssrEnabled > 0.5) {
            const vec4 ssr = texture(ssrMap, vUV);
            specularIbl = mix(specularIbl, ssr.rgb * (F * brdf.x + brdf.y), clamp(ssr.a, 0.0, 1.0));
        }
    } else {
        diffuseAmbient = pc.ambientColor.rgb * albedo;
    }

    const float aoEnabled = pc.aoAndDebug.x;
    const float aoIntensity = pc.aoAndDebug.y;
    const float aoPower = pc.aoAndDebug.w;
    ao = mix(1.0, pow(clamp(ao, 0.0, 1.0), aoPower), aoIntensity);
    if (aoEnabled < 0.5) {
        ao = 1.0;
    }

    const vec4 giSample = sampleDdgiIrradiance(worldPos, N);
    const vec3 ddgiDiffuse = giSample.rgb * kD * albedo / 3.14159265;
    vec3 indirectDiffuse;
    if (iblEnabled != 0u) {
        // Traced GI already includes sky irradiance. Replace diffuse IBL within
        // initialized coverage rather than counting the same environment twice.
        // A zero intensity restores the fallback for convenient A/B inspection.
        const float coverage = giSample.a * clamp(pc.contactSoftParams.z, 0.0, 1.0);
        indirectDiffuse = mix(diffuseAmbient, ddgiDiffuse, coverage);
    } else {
        indirectDiffuse = diffuseAmbient + ddgiDiffuse * giSample.a;
    }
    const vec3 ddgi = ddgiDiffuse * giSample.a;
    // AO attenuates diffuse IBL + DDGI; specular IBL uses roughness-aware specular occlusion (Frostbite §4.10.2).
    const float specularOccEnabled = lightingGlobals.shadowParams.y;
    float specularOcc = 1.0;
    if (specularOccEnabled > 0.5) {
        const uint featureFlags = pc.ddgiProbeCounts.w;
        const bool useCones = (featureFlags & 1u) != 0u;
        if (useCones) {
            vec3 bentN = Pbr_DecodeOctahedral(texture(bentNormalMap, vUV).rg);
            if (length(bentN) < 0.1) {
                bentN = N;
            }
            specularOcc = Pbr_SpecularOcclusionCones(bentN, R, ao, roughness);
        } else {
            specularOcc = Pbr_SpecularOcclusion(NdotV, ao, roughness);
        }
    }
    vec4 emissionOcclusion = texture(gbufferEmissionOcclusion, vUV);
    vec3 lit = indirectDiffuse * ao * emissionOcclusion.a + specularIbl * specularOcc + emissionOcclusion.rgb;

    const ClusterLightList cluster = lists[clusterId];
    const uint lightCount = min(cluster.lightCount, kMaxLightsPerCluster);
    for (uint i = 0u; i < lightCount; ++i) {
        const ClusterLight light = lights[cluster.lightIndices[i]];
        const vec3 L = normalize(light.direction.xyz);
        vec3 radiance = light.color.rgb;
        if (cluster.lightIndices[i] == kSunLightIndex) {
            radiance *= sunShadow;
        }
        lit += Pbr_EvalDirect(N, V, L, albedo, metallic, roughness, radiance);
    }

    if (uint(pc.aoAndDebug.z + 0.5) == kDebugViewDdgi) {
        outColor = vec4(sampleDdgiDebugView(worldPos, N), 1.0);
        return;
    }
    // Apply the GI inspection overlay after direct lights; otherwise 'GI only'
    // still contains the sun and cannot reveal missing probe contributions.
    lit = mix(lit, ddgi, clamp(pc.contactSoftParams.w, 0.0, 1.0));
    outColor = applyDebugView(vec4(lit, 1.0), N, depth, worldPos, vUV, ao);
}
