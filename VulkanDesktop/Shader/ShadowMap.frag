#version 450

#ifdef SHADOW_BINDLESS
#extension GL_EXT_nonuniform_qualifier : require
layout(set = 1, binding = 0) uniform sampler2D textures[1024];
struct MaterialEntry {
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
layout(set = 1, binding = 1) readonly buffer MaterialTable { MaterialEntry entries[]; } materials;
#else
layout(set = 1, binding = 0) uniform sampler2D baseColorTexture;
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
#endif
layout(location = 0) in vec2 texCoord;
layout(location = 1) flat in uint materialIndex;

// Match the camera passes: only MASK materials clip, using texture and both scalar alpha factors.
void main()
{
#ifdef SHADOW_BINDLESS
    MaterialEntry material = materials.entries[materialIndex];
    if (!gl_FrontFacing && material.emissiveFactor.w < 2.0) discard;
    if (material.alphaMode == 1u && texture(textures[nonuniformEXT(material.textureIndex)], texCoord).a * material.alpha * material.baseColorFactor.a < material.surface.x)
#else
    if (!gl_FrontFacing && material.emissiveFactor.w < 2.0) discard;
    if (material.alphaMode == 1u && texture(baseColorTexture, texCoord).a * material.alpha * material.baseColorFactor.a < material.surface.x)
#endif
        discard;
}
