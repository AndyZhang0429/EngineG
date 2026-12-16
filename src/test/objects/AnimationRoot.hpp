#ifndef TEST_OBJECTS_ANIMATIONROOT_HPP
#define TEST_OBJECTS_ANIMATIONROOT_HPP

#include <engine/objects/BasicObject.hpp>
#include <engine/objects/properties/AnimatorProp.hpp>
#include <engine/objects/properties/Camera.hpp>
#include <engine/objects/properties/Light.hpp>
#include <engine/objects/properties/Mesh.hpp>
#include <engine/objects/properties/Shader.hpp>

#include "ArmSwingBehavior.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>

class AnimationCamera : public BasicObject, registerProperty(CameraProp) {
};

class AnimationLight : public BasicObject, registerProperty(LightProp) {
};

class AnimationModel :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp),
    registerProperty(AnimatorProp) {
    public:
        AnimationModel(){
            armSwing.setOwner(this);
            registerBehavior(&armSwing);
        }

    private:
        ArmSwingBehavior armSwing;
};

class AnimationRoot : public BasicObject {
    public:
        AnimationCamera camera;
        AnimationLight keyLight;
        AnimationLight fillLight;
        AnimationModel model;

        explicit AnimationRoot(
            const std::string& modelPath,
            const std::string& requestedClip = std::string()
        ){
            const_children.push_back(&camera);
            const_children.push_back(&keyLight);
            const_children.push_back(&fillLight);
            const_children.push_back(&model);

            model.shader.configFile = "mesh.json";
            model.mesh.loadModel(modelPath);
            model.mesh.color = {1.0, 1.0, 1.0};

            if(!requestedClip.empty()){
                model.clip = requestedClip;
            }else if(!model.mesh.clips.empty()){
                model.clip = model.mesh.clips.front().name;
            }

            if(!model.clip.empty()){
                model.loop = true;
                model.autoplay = true;
            }

            configureCamera(model.mesh);
            configureLights();
        }

    private:
        void configureCamera(const Mesh& mesh){
            if(mesh.vertices.empty()){
                throw std::runtime_error("model contains no vertices");
            }

            glm::dvec3 minimum(std::numeric_limits<double>::max());
            glm::dvec3 maximum(std::numeric_limits<double>::lowest());

            for(const Vec3& vertex : mesh.vertices){
                minimum = glm::min(minimum, glm::dvec3(vertex.x, vertex.y, vertex.z));
                maximum = glm::max(maximum, glm::dvec3(vertex.x, vertex.y, vertex.z));
            }

            const glm::dvec3 center = (minimum + maximum) * 0.5;
            const double radius = std::max(glm::length(maximum - minimum) * 0.5, 0.01);
            const double fov = 0.8726646259971648; // 50 degrees
            const double distance = radius / std::sin(fov * 0.5) * 1.15;
            const glm::dvec3 direction = glm::normalize(glm::dvec3(0.25, 0.12, 1.0));
            const glm::dvec3 eye = center + direction * distance;
            const glm::mat4 view = glm::lookAt(
                glm::vec3(eye),
                glm::vec3(center),
                glm::vec3(0.0f, 1.0f, 0.0f)
            );
            const glm::quat orientation = glm::quat_cast(glm::inverse(view));

            camera.transform.translate = {eye.x, eye.y, eye.z};
            camera.transform.rotate = {
                static_cast<double>(orientation.x),
                static_cast<double>(orientation.y),
                static_cast<double>(orientation.z),
                static_cast<double>(orientation.w)
            };
            camera.camera.fov = fov;
            camera.camera.nearPlane = std::max(0.01, distance - radius * 3.0);
            camera.camera.farPlane = std::max(100.0, distance + radius * 6.0);
        }

        void configureLights(){
            // Soft two-light setup: neutral key from the front and slightly
            // above the subject, cool fill from the opposite front side.
            keyLight.light.color = {1.0, 0.96, 0.92};
            keyLight.light.intensity = 1.8;
            aimDirectionalLight(keyLight, glm::normalize(glm::vec3(0.45f, 0.55f, 1.0f)));

            fillLight.light.color = {0.78, 0.85, 1.0};
            fillLight.light.intensity = 0.4;
            aimDirectionalLight(fillLight, glm::normalize(glm::vec3(-0.75f, 0.20f, 0.65f)));
        }

        static void aimDirectionalLight(AnimationLight& target, const glm::vec3& toLight){
            const glm::vec3 lightZ(0.0f, 0.0f, 1.0f);
            const glm::vec3 lightAxis = glm::cross(lightZ, toLight);
            const float lightAxisLength = glm::length(lightAxis);
            const float lightAngle = std::acos(
                glm::clamp(glm::dot(lightZ, toLight), -1.0f, 1.0f)
            );
            const glm::quat orientation = lightAxisLength > 1.0e-6f
                ? glm::angleAxis(lightAngle, lightAxis / lightAxisLength)
                : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);

            target.light.type = LightType::Directional;
            target.transform.rotate = {
                static_cast<double>(orientation.x),
                static_cast<double>(orientation.y),
                static_cast<double>(orientation.z),
                static_cast<double>(orientation.w)
            };
        }
};

#endif
