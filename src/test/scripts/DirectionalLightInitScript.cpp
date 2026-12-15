#include "DirectionalLightInitScript.hpp"

#include <engine/objects/BasicObject.hpp>
#include <engine/objects/properties/Light.hpp>

#include <algorithm>
#include <cmath>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

void DirectionalLightInitScript::onInit(){
    if(owner() == nullptr){
        return;
    }

    LightProp* lightProp = dynamic_cast<LightProp*>(owner());

    if(lightProp == nullptr){
        return;
    }

    lightProp->light.type = LightType::Directional;
    lightProp->light.color = {0.65, 0.78, 1.0};
    lightProp->light.intensity = 3.0;

    const glm::vec3 toLight = glm::normalize(glm::vec3(0.35f, 0.85f, 0.45f));
    const glm::vec3 lightZ(0.0f, 0.0f, 1.0f);
    const glm::vec3 lightAxis = glm::cross(lightZ, toLight);
    const float lightAxisLength = glm::length(lightAxis);
    const float lightAngle = std::acos(
        glm::clamp(glm::dot(lightZ, toLight), -1.0f, 1.0f)
    );
    const glm::quat lightOrientation = lightAxisLength > 1.0e-6f
        ? glm::angleAxis(lightAngle, lightAxis / lightAxisLength)
        : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);

    owner()->transform.rotate = {
        static_cast<double>(lightOrientation.x),
        static_cast<double>(lightOrientation.y),
        static_cast<double>(lightOrientation.z),
        static_cast<double>(lightOrientation.w)
    };
}
