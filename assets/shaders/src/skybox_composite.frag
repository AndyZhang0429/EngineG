#version 450

layout(set = 0, binding = 0) uniform sampler2D skyboxLayer;

layout(push_constant) uniform SkyboxCompositePush {
    vec4 clearColor;
    float factor;
    int op;
    int channel;
    int pad;
} composite;

layout(location = 0) in vec2 fragTexCoord;
layout(location = 0) out vec4 outColor;

void main() {
    vec4 layer = texture(skyboxLayer, fragTexCoord);
    vec4 base = composite.clearColor;
    float outAlpha = layer.a + base.a * (1.0 - layer.a);
    vec3 outRgb = vec3(0.0);
    if(outAlpha > 1.0e-6) {
        outRgb = (
            layer.rgb * layer.a +
            base.rgb * base.a * (1.0 - layer.a)
        ) / outAlpha;
    }
    outColor = vec4(outRgb, outAlpha);
}
