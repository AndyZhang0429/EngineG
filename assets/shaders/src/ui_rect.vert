#version 450

layout(push_constant) uniform RectPush {
    vec4 rect;
    vec4 color;
    // Texture coordinates at the top-left and bottom-right corners.
    vec4 uv;
} push;

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec2 outUV;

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
    outUV = mix(push.uv.xy, push.uv.zw, unit);
}
