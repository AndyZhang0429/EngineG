#version 450

layout(push_constant) uniform SkyboxFrame {
    mat4 inverseViewProjection;
    vec4 cameraPosition;
    ivec4 timeVariant;
    vec4 clearColor;
} skybox;

layout(location = 0) out vec3 vDirection;

void main() {
    vec2 positions[3] = vec2[](
        vec2(-1.0, -1.0),
        vec2( 3.0, -1.0),
        vec2(-1.0,  3.0)
    );
    vec2 position = positions[gl_VertexIndex];
    gl_Position = vec4(position, 0.0, 1.0);

    vec4 farH = skybox.inverseViewProjection *
        vec4(position, 1.0, 1.0);
    vDirection = farH.xyz -
        skybox.cameraPosition.xyz * farH.w;
}
