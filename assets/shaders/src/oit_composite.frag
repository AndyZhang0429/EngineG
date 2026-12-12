#version 450

layout(location = 0) in vec2 fragTexCoord;

layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform sampler2D accumTexture;
layout(set = 0, binding = 1) uniform sampler2D revealTexture;

void main() {
    vec4 accumulated = texture(accumTexture, fragTexCoord);
    float revealage = texture(revealTexture, fragTexCoord).r;
    vec3 color = accumulated.rgb / max(accumulated.a, 1.0e-4);

    outColor = vec4(color, 1.0 - revealage);
}
