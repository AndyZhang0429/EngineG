#version 450

layout(location = 0) in vec2 fragTexCoord;
layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform sampler2D textureA;
layout(set = 0, binding = 1) uniform sampler2D textureB;

layout(push_constant) uniform ImageOpPush {
    vec4 color;
    float factor;
    int op;
    int channel;
} push;

void main() {
    vec4 first = texture(textureA, fragTexCoord);

    if(push.op == 0){
        // Invert RGB, keep alpha.
        outColor = vec4(1.0 - first.rgb, first.a);
    }else if(push.op == 1){
        vec4 second = texture(textureB, fragTexCoord);
        outColor = mix(first, second, push.factor);
    }else if(push.op == 2){
        // Split: each output is a grayscale channel image.
        float value = push.channel == 0 ? first.r
            : push.channel == 1 ? first.g
            : first.b;
        outColor = vec4(vec3(value), 1.0);
    }else if(push.op == 5){
        // Image source assets use stb's OpenGL-style vertical flip; our
        // render targets and full-screen sampling use top-left coordinates.
        outColor = texture(
            textureA,
            vec2(fragTexCoord.x, 1.0 - fragTexCoord.y)
        );
    }else if(push.op == 4){
        outColor = push.color;
    }else{
        // Copy / image display identity.
        outColor = first;
    }
}
