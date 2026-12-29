#version 450

layout(location = 0) in vec4 inColor;
layout(location = 1) in vec2 inUV;

layout(location = 0) out vec4 outColor;

layout(set = 1, binding = 0) uniform sampler2D particleTexture;

void main() {
    vec4 sampled = texture(particleTexture, inUV) * inColor;
    if (sampled.a <= 0.0001) {
        discard;
    }
    outColor = sampled;
}
