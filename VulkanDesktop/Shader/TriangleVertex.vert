#version 450

// Set 0 frame UBO (Gpu_CameraData); Set 2 per-instance model via UNIFORM_BUFFER_DYNAMIC + dynamicOffset.
// Extra temporal fields after proj match GBuffer.vert / Gpu_CameraData; unused here.
layout(set = 0, binding = 0) uniform CameraData {
    mat4 view;
    mat4 proj;
    mat4 prevViewProj;
    mat4 currViewProj;
    vec4 temporalJitterAndFlags;
} cameraData;

layout(set = 2, binding = 0) uniform ObjectData {
    mat4 model;
    uint materialIndex;
} objectData;

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inColor;
layout(location = 2) in vec2 inTexCoord;
layout(location = 3) in vec3 inNormal;

layout(location = 0) out vec3 outColor;
layout(location = 1) out vec2 outTexCoord;
layout(location = 2) out vec3 outWorldNormal;
layout(location = 3) out vec3 outWorldPos;
layout(location = 4) flat out uint outMaterialIndex;

void main()
{
    vec4 worldPosition = objectData.model * vec4(inPosition, 1.0);
    gl_Position = cameraData.proj * cameraData.view * worldPosition;
    outColor = inColor;
    outTexCoord = inTexCoord;
    outWorldNormal = normalize(transpose(inverse(mat3(objectData.model))) * inNormal);
    outWorldPos = worldPosition.xyz;
    outMaterialIndex = objectData.materialIndex;
}
