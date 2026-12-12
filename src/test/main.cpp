#include <engine/Engine.hpp>

#include "objects/TestRoot.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

int main(){
    try{
        TestRoot root(false);
        root.transform.translate = {0.0, 0.0, 0.0};
        root.transform.rotate = {0.0, 0.0, 0.0, 1.0};
        root.transform.scale = {1.0, 1.0, 1.0};

        const glm::vec3 eye(2.4f, 2.1f, 3.6f);
        const glm::vec3 target(0.0f, 0.10f, 0.10f);
        const glm::mat4 view = glm::lookAt(eye, target, glm::vec3(0.0f, 1.0f, 0.0f));
        const glm::quat orientation = glm::quat_cast(glm::inverse(view));

        root.camera.transform.translate = {
            static_cast<double>(eye.x),
            static_cast<double>(eye.y),
            static_cast<double>(eye.z)
        };
        root.camera.transform.rotate = {
            static_cast<double>(orientation.x),
            static_cast<double>(orientation.y),
            static_cast<double>(orientation.z),
            static_cast<double>(orientation.w)
        };

        root.light.light.color = {1.0, 0.82, 0.68};
        root.light.transform.translate = {2.2, 3.2, 2.6};
        root.light.light.intensity = 4.0;
        root.light.light.range = 20.0;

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

        TestLight directionalLight;
        directionalLight.light.type = LightType::Directional;
        directionalLight.light.color = {0.65, 0.78, 1.0};
        directionalLight.light.intensity = 3.0;
        directionalLight.transform.rotate = {
            static_cast<double>(lightOrientation.x),
            static_cast<double>(lightOrientation.y),
            static_cast<double>(lightOrientation.z),
            static_cast<double>(lightOrientation.w)
        };
        root.const_children.push_back(&directionalLight);

        root.modelObject.mesh.loadModel("table_scene/table_scene.obj");
        root.modelObject.transform.translate = {0.0, 0.0, 0.0};
        root.modelObject.transform.rotate = {0.0, 0.0, 0.0, 1.0};
        root.modelObject.transform.scale = {1.0, 1.0, 1.0};
        root.modelObject.mesh.color = {1.0, 1.0, 1.0};

        Engine engine(&root, 1280, 720, "EngineG - Test");

        while(!engine.shouldClose()){
            engine.update();
            engine.render();
        }
    }catch(const std::exception& exception){
        std::fprintf(stderr, "test: %s\n", exception.what());
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
