#version 450

layout(push_constant) uniform SkyboxFrame {
    mat4 inverseViewProjection;
    vec4 cameraPosition;
    ivec4 timeVariant;
    vec4 clearColor;
} skybox;

layout(location = 0) out vec4 outColor;

void main() {
    outColor = skybox.clearColor;
}
