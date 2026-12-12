#version 450

layout(location = 0) out vec4 outColor;

layout(push_constant) uniform ObjectUniform {
    mat4 model;
    vec4 color;
    ivec4 material;
    vec4 materialParams;
    vec4 reflectionColor;
} object;

void main() {
    outColor = vec4(object.color.rgb * object.color.a, object.color.a);
}
