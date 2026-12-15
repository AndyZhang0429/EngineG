#version 450

layout(push_constant) uniform RectPush {
    vec4 rect;
    vec4 color;
} push;

layout(location = 0) out vec4 outColor;

void main() {
    vec2 corners[6] = vec2[](
        vec2(0.0, 0.0),
        vec2(1.0, 0.0),
        vec2(1.0, 1.0),
        vec2(0.0, 0.0),
        vec2(1.0, 1.0),
        vec2(0.0, 1.0)
    );

    vec2 unit = corners[gl_VertexIndex];
    vec2 normalized = push.rect.xy + unit * push.rect.zw;
    gl_Position = vec4(normalized * 2.0 - 1.0, 0.0, 1.0);
    outColor = push.color;
}
