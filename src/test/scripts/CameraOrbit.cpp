#include "CameraOrbit.hpp"

#include <engine/objects/BasicObject.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cmath>

namespace {

constexpr double kCenterX = 0.0;
constexpr double kCenterY = 0.10;
constexpr double kCenterZ = 0.10;
constexpr double kAngularSpeed = 0.35;

} // namespace

void CameraOrbit::onStart(){
    TransformProp* transform = dynamic_cast<TransformProp*>(owner());

    if(transform == nullptr){
        return;
    }

    const double dx = transform->transform.translate.x - kCenterX;
    const double dz = transform->transform.translate.z - kCenterZ;
    orbitRadius_ = std::sqrt(dx * dx + dz * dz);
    orbitHeight_ = transform->transform.translate.y - kCenterY;
    orbitAngle_ = std::atan2(dz, dx);
}

void CameraOrbit::onUpdate(double deltaSeconds){
    TransformProp* transform = dynamic_cast<TransformProp*>(owner());

    if(transform == nullptr){
        return;
    }

    orbitAngle_ += deltaSeconds * kAngularSpeed;

    const glm::dvec3 center(kCenterX, kCenterY, kCenterZ);
    const glm::dvec3 eye(
        center.x + std::cos(orbitAngle_) * orbitRadius_,
        center.y + orbitHeight_,
        center.z + std::sin(orbitAngle_) * orbitRadius_
    );

    const glm::mat4 view = glm::lookAt(
        glm::vec3(eye),
        glm::vec3(center),
        glm::vec3(0.0f, 1.0f, 0.0f)
    );
    const glm::quat orientation = glm::quat_cast(glm::inverse(view));

    transform->transform.translate = {eye.x, eye.y, eye.z};
    transform->transform.rotate = {
        static_cast<double>(orientation.x),
        static_cast<double>(orientation.y),
        static_cast<double>(orientation.z),
        static_cast<double>(orientation.w)
    };
}
