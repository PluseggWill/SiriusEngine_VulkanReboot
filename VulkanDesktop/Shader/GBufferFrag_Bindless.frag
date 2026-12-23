#version 450
#extension GL_EXT_nonuniform_qualifier : enable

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

#define VK_MAX_BINDLESS_TEXTURES 1024
layout(set = 1, binding = 0) uniform sampler2D u_Textures[VK_MAX_BINDLESS_TEXTURES];

struct GpuMaterialEntry {
    uint textureIndex;
    float roughness;
    float metallic;
    float alpha;
    uint alphaMode;
    vec4 baseColorFactor;
    vec4 emissiveFactor;
    uvec4 channelTextures;
    vec4 surface; // cutoff, normal scale, normal Y sign, occlusion strength
};

layout(set = 1, binding = 1) readonly buffer MaterialTable {
    GpuMaterialEntry entries[];
} materials;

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
    const GpuMaterialEntry mat = materials.entries[inMaterialIndex];
    if (!gl_FrontFacing && mat.emissiveFactor.w < 2.0) discard;
    const vec4 texSample = texture(nonuniformEXT(u_Textures[mat.textureIndex]), inTexCoord);
    const vec3 albedo = mix(inColor, texSample.rgb, textureBlend) * mat.baseColorFactor.rgb;
    // Cutout: see GBuffer.frag — MASK + texture A, matching ShadowMap.frag.
    const float opacity = texSample.a * mat.alpha * mat.baseColorFactor.a;
    if (mat.alphaMode == kAlphaModeMask && opacity < mat.surface.x) {
        discard;
    }

    vec3 N = normalize(inWorldNormal) * (gl_FrontFacing ? 1.0 : -1.0);
    if (mat.channelTextures.x != 0xffffffffu) N = MaterialNormal(N, inWorldPos, inTexCoord, texture(nonuniformEXT(u_Textures[mat.channelTextures[0]]), inTexCoord).xyz, mat.surface, mat.emissiveFactor.w);
    vec3 orm = vec3(1.0);
    if (mat.channelTextures.y != 0xffffffffu) orm = texture(nonuniformEXT(u_Textures[mat.channelTextures[1]]), inTexCoord).rgb;
    float occlusion = orm.r;
    if (mat.channelTextures.w != 0xffffffffu) occlusion = texture(nonuniformEXT(u_Textures[mat.channelTextures[3]]), inTexCoord).r;
    occlusion = mix(1.0, occlusion, mat.surface.w);
    vec3 emission = mat.emissiveFactor.rgb;
    if (mat.channelTextures.z != 0xffffffffu) emission *= texture(nonuniformEXT(u_Textures[mat.channelTextures[2]]), inTexCoord).rgb;
    const vec2 mr = Pbr_ClampMetallicRoughness(mat.metallic * orm.b, mat.roughness * orm.g);
    outEmissionOcclusion = vec4(emission, occlusion);
    outAlbedo = vec4(albedo, mr.x);
    outNormalRoughness = vec4(N, mr.y);
    outWorldPosition = vec4(inWorldPos, 1.0);

    vec2 currUv = inCurrClip.xy / max(inCurrClip.w, 1e-6) * 0.5 + 0.5;
    vec2 prevUv = inPrevClip.xy / max(inPrevClip.w, 1e-6) * 0.5 + 0.5;
    outMotionVector = currUv - prevUv;
}
