#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inTexCoord;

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
    vec4 worldPosition = object.model * vec4(inPosition, 1.0);

    gl_Position = camera.viewProjection * worldPosition;
    fragWorldPosition = worldPosition.xyz;
    fragNormal = mat3(transpose(inverse(object.model))) * inNormal;
    fragTexCoord = inTexCoord;
}
