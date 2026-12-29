#version 450

layout(location = 0) in vec3 inCenter;
layout(location = 1) in vec2 inCorner;
layout(location = 2) in float inSize;
layout(location = 3) in vec4 inColor;
layout(location = 4) in vec2 inUV;

layout(set = 0, binding = 0) uniform CameraUniform {
    mat4 viewProjection;
    vec4 cameraPosition;
    vec4 skyboxAmbient;
} camera;

layout(push_constant) uniform ParticlePush {
    vec4 cameraRight;
    vec4 cameraUp;
} push;

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec2 outUV;

void main() {
    vec3 worldPosition = inCenter +
        (push.cameraRight.xyz * inCorner.x +
         push.cameraUp.xyz * inCorner.y) * inSize;
    gl_Position = camera.viewProjection * vec4(worldPosition, 1.0);
    outColor = inColor;
    outUV = inUV;
}
