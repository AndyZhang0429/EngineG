#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inTexCoord;

#ifdef SKINNING
layout(location = 3) in uvec2 inInfluenceRange;

layout(std430, set = 1, binding = 0) readonly buffer SkinPalette {
    mat4 boneMatrices[];
} skinPalette;

struct GpuInfluence {
    uint bone;
    float weight;
};

layout(std430, set = 1, binding = 1) readonly buffer SkinInfluences {
    GpuInfluence influences[];
} skinInfluences;
#endif

layout(location = 0) out vec3 fragNormal;
layout(location = 1) out vec3 fragWorldPosition;
layout(location = 2) out vec2 fragTexCoord;

layout(set = 0, binding = 0) uniform CameraUniform {
    mat4 viewProjection;
    vec4 cameraPosition;
} camera;

layout(push_constant) uniform ObjectUniform {
    mat4 model;
    vec4 color;
    ivec4 material;
    vec4 materialParams;
    vec4 reflectionColor;
} object;

void main() {
    vec4 modelPosition = vec4(inPosition, 1.0);
    vec3 modelNormal = inNormal;

#ifdef SKINNING
    mat4 skinMatrix = mat4(0.0);
    uint first = inInfluenceRange.x;
    uint count = inInfluenceRange.y;

    for(uint index = 0; index < count; ++index){
        GpuInfluence influence = skinInfluences.influences[first + index];
        skinMatrix += influence.weight * skinPalette.boneMatrices[influence.bone];
    }

    modelPosition = skinMatrix * modelPosition;
    modelNormal = mat3(skinMatrix) * modelNormal;
#endif

    vec4 worldPosition = object.model * modelPosition;

    gl_Position = camera.viewProjection * worldPosition;
    fragWorldPosition = worldPosition.xyz;
    fragNormal = mat3(transpose(inverse(object.model))) * modelNormal;
    fragTexCoord = inTexCoord;
}
