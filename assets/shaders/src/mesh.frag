#version 450

layout(location = 0) in vec3 fragNormal;
layout(location = 1) in vec3 fragWorldPosition;
layout(location = 2) in vec2 fragTexCoord;

#ifdef OIT
layout(location = 0) out vec4 outAccum;
layout(location = 1) out float outReveal;
#else
layout(location = 0) out vec4 outColor;
#endif

// Must match kMaxLights in Engine.cpp.
const int MAX_LIGHTS = 8;
const float PI = 3.14159265359;

struct Light {
    vec4 positionOrDirection;
    vec4 colorAndIntensity;
    vec4 params;
};

layout(set = 0, binding = 0) uniform CameraUniform {
    mat4 viewProjection;
    vec4 cameraPosition;
    vec4 skyboxAmbient;
} camera;

layout(std140, set = 0, binding = 1) uniform LightUniform {
    vec4 lightCount;
    Light lights[MAX_LIGHTS];
} lightData;

// Must match kMaxTextures in Engine.cpp. The three texture arrays share one
// sampler so material slots do not consume a separate sampler per slot.
layout(set = 0, binding = 2) uniform texture2D albedoTextures[32];
layout(set = 0, binding = 3) uniform texture2D normalTextures[32];
layout(set = 0, binding = 4) uniform texture2D ormTextures[32];
layout(set = 0, binding = 5) uniform sampler materialSampler;

layout(push_constant) uniform ObjectUniform {
    mat4 model;
    vec4 color;
    ivec4 material;
    vec4 materialParams;
    vec4 reflectionColor;
} object;

float distributionGGX(vec3 normal, vec3 halfDirection, float roughness) {
    float alpha = roughness * roughness;
    float alphaSquared = alpha * alpha;
    float normalDotHalf = max(dot(normal, halfDirection), 0.0);
    float denominator = normalDotHalf * normalDotHalf * (alphaSquared - 1.0) + 1.0;
    return alphaSquared / max(PI * denominator * denominator, 1.0e-6);
}

float geometrySchlickGGX(float normalDotDirection, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return normalDotDirection / max(normalDotDirection * (1.0 - k) + k, 1.0e-6);
}

float geometrySmith(vec3 normal, vec3 viewDirection, vec3 lightDirection, float roughness) {
    float normalDotView = max(dot(normal, viewDirection), 0.0);
    float normalDotLight = max(dot(normal, lightDirection), 0.0);
    return geometrySchlickGGX(normalDotView, roughness) *
           geometrySchlickGGX(normalDotLight, roughness);
}

vec3 fresnelSchlick(float cosTheta, vec3 f0) {
    return f0 + (1.0 - f0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

void main() {
    vec4 albedoSample = texture(
        sampler2D(albedoTextures[object.material.x], materialSampler),
        fragTexCoord
    );

    if(object.materialParams.w > 0.0 &&
       albedoSample.a * object.color.a < object.materialParams.w) {
        discard;
    }

    vec3 albedo = albedoSample.rgb * object.color.rgb;
    vec3 geometryNormal = normalize(fragNormal);

    vec3 tangentNormal = texture(
        sampler2D(normalTextures[object.material.y], materialSampler),
        fragTexCoord
    ).xyz * 2.0 - 1.0;
    tangentNormal.xy *= object.materialParams.z;
    tangentNormal = normalize(tangentNormal);

    vec3 dp1 = dFdx(fragWorldPosition);
    vec3 dp2 = dFdy(fragWorldPosition);
    vec2 duv1 = dFdx(fragTexCoord);
    vec2 duv2 = dFdy(fragTexCoord);

    vec3 dp2Perpendicular = cross(dp2, geometryNormal);
    vec3 dp1Perpendicular = cross(geometryNormal, dp1);
    vec3 tangent = dp2Perpendicular * duv1.x + dp1Perpendicular * duv2.x;
    vec3 bitangent = dp2Perpendicular * duv1.y + dp1Perpendicular * duv2.y;
    float tangentLength = max(dot(tangent, tangent), dot(bitangent, bitangent));

    vec3 normal = geometryNormal;

    if(tangentLength > 1.0e-10) {
        float inverseLength = inversesqrt(tangentLength);
        mat3 tbn = mat3(
            tangent * inverseLength,
            bitangent * inverseLength,
            geometryNormal
        );
        normal = normalize(tbn * tangentNormal);
    }

    vec3 orm = texture(
        sampler2D(ormTextures[object.material.z], materialSampler),
        fragTexCoord
    ).rgb;
    float occlusion = orm.r;
    float roughness = clamp(orm.g * object.materialParams.y, 0.04, 1.0);
    float metallic = clamp(orm.b * object.materialParams.x, 0.0, 1.0);

    vec3 viewDirection = normalize(camera.cameraPosition.xyz - fragWorldPosition);
    vec3 f0 = object.reflectionColor.rgb;
    vec3 reflectionDirection = reflect(-viewDirection, normal);
    vec3 environment = camera.skyboxAmbient.rgb;

    float normalDotView = max(dot(normal, viewDirection), 0.0);
    float fresnel = pow(1.0 - normalDotView, 5.0);
    float transparency = 1.0 - clamp(object.color.a, 0.0, 1.0);
    float reflectance = 1.0 - roughness;
    float reflectance2 = reflectance * reflectance;
    reflectance2 *= reflectance2;
    float clearcoat = smoothstep(0.30, 0.04, roughness) *
                      (1.0 - metallic) * (1.0 - 0.5 * transparency);

    vec3 surfaceColor = (
        albedo * (1.0 - metallic) * camera.skyboxAmbient.rgb +
        f0 * environment * reflectance2
    ) * occlusion;
    vec3 highlightColor = environment * fresnel * reflectance2 * 1.5;

    vec3 glassEnvironment = camera.skyboxAmbient.rgb;
    highlightColor += glassEnvironment * transparency *
             (0.25 + 0.75 * fresnel) * reflectance2 * 3.0;

    float studio = pow(
        max(dot(reflectionDirection, normalize(vec3(0.40, 0.80, 0.50))), 0.0),
        64.0
    );
    highlightColor += vec3(1.0) * studio * (0.45 + transparency * 2.5);

    float softboxExponent = mix(8.0, 2.0, roughness);
    float softboxA = pow(
        max(dot(reflectionDirection, normalize(vec3(-0.40, 0.80, -0.50))), 0.0),
        softboxExponent
    );
    float softboxB = pow(
        max(dot(reflectionDirection, normalize(vec3(0.40, 0.80, 0.50))), 0.0),
        softboxExponent
    );
    highlightColor += vec3(1.0, 0.97, 0.92) * (softboxA + softboxB) * reflectance2 *
             (0.35 + 1.1 * metallic + 2.6 * transparency);
    highlightColor += vec3(0.85, 0.93, 1.00) * (softboxA + softboxB) * clearcoat * 0.7;
    highlightColor += environment * clearcoat * 0.15;

    float glassRim = pow(1.0 - normalDotView, 1.5) * (1.0 - clamp(object.color.a, 0.0, 1.0));
    highlightColor += vec3(0.90, 0.95, 1.00) * glassRim * 0.75;
    highlightColor += vec3(0.70, 0.80, 0.95) * transparency * 0.12;

    float glassHighlightA = pow(
        max(dot(normal, normalize(vec3(0.61, 0.38, 0.69))), 0.0),
        24.0
    ) * (1.0 - clamp(object.color.a, 0.0, 1.0));
    float glassHighlightB = pow(
        max(dot(normal, normalize(vec3(-0.70, 0.25, 0.60))), 0.0),
        32.0
    ) * (1.0 - clamp(object.color.a, 0.0, 1.0));
    highlightColor += vec3(1.00, 0.98, 0.95) * glassHighlightA * 2.5;
    highlightColor += vec3(0.85, 0.93, 1.00) * glassHighlightB * 1.6;

    float rim = pow(1.0 - normalDotView, 2.0);
    highlightColor += vec3(0.70, 0.85, 1.00) * rim * reflectance2 *
             (0.10 + 0.25 * metallic + 0.50 * transparency);

    int count = int(lightData.lightCount.x);

    for (int index = 0; index < count; ++index) {
        vec4 positionOrDirection = lightData.lights[index].positionOrDirection;
        vec4 colorAndIntensity = lightData.lights[index].colorAndIntensity;
        vec4 params = lightData.lights[index].params;

        vec3 lightDirection;
        float attenuation = 1.0;

        if (positionOrDirection.w < 0.5) {
            lightDirection = normalize(positionOrDirection.xyz);
        } else {
            vec3 offset = positionOrDirection.xyz - fragWorldPosition;
            float distanceToLight = length(offset);
            lightDirection = offset / max(distanceToLight, 1.0e-4);

            float range = max(params.x, 1.0e-4);
            float falloff = clamp(1.0 - distanceToLight / range, 0.0, 1.0);
            attenuation = falloff * falloff;
        }

        float normalDotLight = max(dot(normal, lightDirection), 0.0);

        if(normalDotLight <= 0.0) {
            continue;
        }

        vec3 halfDirection = normalize(viewDirection + lightDirection);
        float normalDotView = max(dot(normal, viewDirection), 0.0);
        float normalDotHalf = max(dot(normal, halfDirection), 0.0);
        float viewDotHalf = max(dot(viewDirection, halfDirection), 0.0);

        float distribution = distributionGGX(normal, halfDirection, roughness);
        float geometry = geometrySmith(normal, viewDirection, lightDirection, roughness);
        vec3 fresnel = fresnelSchlick(viewDotHalf, f0);

        vec3 specular = (distribution * geometry * fresnel) /
            max(4.0 * normalDotView * normalDotLight, 1.0e-4);

        vec3 diffuse = (vec3(1.0) - fresnel) * (1.0 - metallic) * albedo / PI;
        vec3 radiance = colorAndIntensity.rgb * colorAndIntensity.w * attenuation;

        surfaceColor += diffuse * radiance * normalDotLight;
        highlightColor += specular * radiance * normalDotLight;

        float glossy = pow(
            max(dot(normal, halfDirection), 0.0),
            mix(20.0, 4.0, roughness)
        );
        highlightColor += colorAndIntensity.rgb * radiance * glossy * reflectance2 *
                 (0.6 + 1.2 * metallic + 2.2 * transparency) *
                 (1.0 + 1.5 * clearcoat) * normalDotLight;
    }

    highlightColor *= 0.75 + 0.25 * clamp(object.color.a, 0.0, 1.0);
    float alpha = clamp(object.color.a * albedoSample.a, 0.0, 1.0);

#ifdef OIT
    float weight = clamp(alpha * 8.0, 0.01, 8.0);
    vec3 resolvedColor = surfaceColor + highlightColor;
    outAccum = vec4(resolvedColor * alpha * weight, alpha * weight);
    outReveal = alpha;
#else
    outColor = vec4(surfaceColor * alpha + highlightColor, alpha);
#endif
}
