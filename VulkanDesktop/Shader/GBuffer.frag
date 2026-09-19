#version 450

#include "PbrDirect.glsl"
#include "MaterialNormal.glsl"

layout(set = 0, binding = 1) uniform EnvironmentData {
    vec4 fogColor;
    vec4 fogDistances;
    vec4 ambientColor;
    vec4 sunlightDirection;
    vec4 sunlightColor;
    vec4 viewWorldPos;
} envData;

layout(set = 1, binding = 0) uniform sampler2D texSampler;
layout(set = 1, binding = 1) uniform MaterialData {
    vec4 baseColorFactor;
    float roughness;
    float metallic;
    float alpha;
    uint alphaMode;
    vec4 emissiveFactor;
    uvec4 channelTextures;
    vec4 surface; // cutoff, normal scale, normal Y sign, occlusion strength
} material;
layout(set = 1, binding = 2) uniform sampler2D normalTexture;
layout(set = 1, binding = 3) uniform sampler2D ormTexture;
layout(set = 1, binding = 4) uniform sampler2D emissiveTexture;
layout(set = 1, binding = 5) uniform sampler2D occlusionTexture;

layout(location = 0) in vec3 inColor;
layout(location = 1) in vec2 inTexCoord;
layout(location = 2) in vec3 inWorldNormal;
layout(location = 3) in vec3 inWorldPos;
layout(location = 4) flat in uint inMaterialIndex;
layout(location = 5) in vec4 inCurrClip;
layout(location = 6) in vec4 inPrevClip;

layout(location = 0) out vec4 outAlbedo;
layout(location = 1) out vec4 outNormalRoughness;
layout(location = 2) out vec4 outWorldPosition;
layout(location = 3) out vec2 outMotionVector;
layout(location = 4) out vec4 outEmissionOcclusion;

const uint kAlphaModeMask = 1u;

void main()
{
    const float textureBlend = clamp(envData.fogDistances.z, 0.0, 1.0);
    if (!gl_FrontFacing && material.emissiveFactor.w < 2.0) discard;
    const vec4 texSample = texture(texSampler, inTexCoord);
    const vec3 albedo = mix(inColor, texSample.rgb, textureBlend) * material.baseColorFactor.rgb;
    // Cutout: texture A × material.alpha × baseColor.a.
    // CONTRACT: alphaMode==MASK required; Bistro foliage often needs MeshImport name heuristic or JSON patch
    // because source glTF leaves alphaMode=OPAQUE. ShadowMap.frag uses the same opacity cutoff.
    const float opacity = texSample.a * material.alpha * material.baseColorFactor.a;
    if (material.alphaMode == kAlphaModeMask && opacity < material.surface.x) {
        discard;
    }

    vec3 N = normalize(inWorldNormal) * (gl_FrontFacing ? 1.0 : -1.0);
    if (material.channelTextures.x != 0xffffffffu) N = MaterialNormal(N, inWorldPos, inTexCoord, texture(normalTexture, inTexCoord).xyz, material.surface, material.emissiveFactor.w);
    vec3 orm = vec3(1.0);
    if (material.channelTextures.y != 0xffffffffu) orm = texture(ormTexture, inTexCoord).rgb;
    float occlusion = orm.r;
    if (material.channelTextures.w != 0xffffffffu) occlusion = texture(occlusionTexture, inTexCoord).r;
    occlusion = mix(1.0, occlusion, material.surface.w);
    vec3 emission = material.emissiveFactor.rgb;
    if (material.channelTextures.z != 0xffffffffu) emission *= texture(emissiveTexture, inTexCoord).rgb;
    const vec2 mr = Pbr_ClampMetallicRoughness(material.metallic * orm.b, material.roughness * orm.g);
    outEmissionOcclusion = vec4(emission, occlusion);
    outAlbedo = vec4(albedo, mr.x);
    outNormalRoughness = vec4(N, mr.y);
    outWorldPosition = vec4(inWorldPos, 1.0);

    vec2 currUv = inCurrClip.xy / max(inCurrClip.w, 1e-6) * 0.5 + 0.5;
    vec2 prevUv = inPrevClip.xy / max(inPrevClip.w, 1e-6) * 0.5 + 0.5;
    outMotionVector = currUv - prevUv;
}
