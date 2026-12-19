#version 450

layout(set = 0, binding = 0) uniform sampler2D positiveX;
layout(set = 0, binding = 1) uniform sampler2D negativeX;
layout(set = 0, binding = 2) uniform sampler2D positiveY;
layout(set = 0, binding = 3) uniform sampler2D negativeY;
layout(set = 0, binding = 4) uniform sampler2D positiveZ;
layout(set = 0, binding = 5) uniform sampler2D negativeZ;

layout(location = 0) in vec3 vDirection;
layout(location = 0) out vec4 outColor;

void main() {
    vec3 direction = normalize(vDirection);
    vec3 absolute = abs(direction);
    vec2 uv = vec2(0.0);
    vec4 color = vec4(0.0);

    if(absolute.x >= absolute.y && absolute.x >= absolute.z) {
        float scale = max(absolute.x, 1.0e-6);
        if(direction.x >= 0.0) {
            uv = vec2(
                0.5 + 0.5 * direction.z / scale,
                0.5 - 0.5 * direction.y / scale
            );
            color = texture(positiveX, uv);
        }else{
            uv = vec2(
                0.5 - 0.5 * direction.z / scale,
                0.5 - 0.5 * direction.y / scale
            );
            color = texture(negativeX, uv);
        }
    }else if(absolute.y >= absolute.z) {
        float scale = max(absolute.y, 1.0e-6);
        if(direction.y >= 0.0) {
            uv = vec2(
                0.5 + 0.5 * direction.x / scale,
                0.5 - 0.5 * direction.z / scale
            );
            color = texture(positiveY, uv);
        }else{
            uv = vec2(
                0.5 + 0.5 * direction.x / scale,
                0.5 + 0.5 * direction.z / scale
            );
            color = texture(negativeY, uv);
        }
    }else{
        float scale = max(absolute.z, 1.0e-6);
        if(direction.z >= 0.0) {
            uv = vec2(
                0.5 - 0.5 * direction.x / scale,
                0.5 - 0.5 * direction.y / scale
            );
            color = texture(positiveZ, uv);
        }else{
            uv = vec2(
                0.5 + 0.5 * direction.x / scale,
                0.5 - 0.5 * direction.y / scale
            );
            color = texture(negativeZ, uv);
        }
    }

    outColor = color;
}
