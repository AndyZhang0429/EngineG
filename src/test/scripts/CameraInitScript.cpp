#include "CameraInitScript.hpp"

#include <engine/objects/BasicObject.hpp>
#include <engine/objects/properties/Camera.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

void CameraInitScript::onInit(){
    if(owner() == nullptr){
        return;
    }

    CameraProp* cameraProp = dynamic_cast<CameraProp*>(owner());

    if(cameraProp == nullptr){
        return;
    }

    const glm::vec3 eye(2.4f, 2.1f, 3.6f);
    const glm::vec3 target(0.0f, 0.10f, 0.10f);
    const glm::mat4 view = glm::lookAt(eye, target, glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::quat orientation = glm::quat_cast(glm::inverse(view));

    owner()->transform.translate = {
        static_cast<double>(eye.x),
        static_cast<double>(eye.y),
        static_cast<double>(eye.z)
    };
    owner()->transform.rotate = {
        static_cast<double>(orientation.x),
        static_cast<double>(orientation.y),
        static_cast<double>(orientation.z),
        static_cast<double>(orientation.w)
    };

    cameraProp->camera.fov = 1.0471975511965976;
    cameraProp->camera.nearPlane = 0.1;
    cameraProp->camera.farPlane = 100.0;
    cameraProp->camera.rayTracing = false;
}
