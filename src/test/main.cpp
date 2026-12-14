#include <engine/Engine.hpp>

#include "objects/TestRoot.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <functional>
#include <thread>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

void logicFrameLoop(Engine& engine){
    constexpr double fixedDelta = 1.0 / 60.0;
    constexpr int maxCatchUpSteps = 8;

    auto previous = std::chrono::steady_clock::now();
    auto nextReport = previous + std::chrono::seconds(1);
    double accumulator = 0.0;
    int updatesThisSecond = 0;

    while(!engine.shouldClose()){
        const auto now = std::chrono::steady_clock::now();
        double frameSeconds = std::chrono::duration<double>(now - previous).count();
        previous = now;
        frameSeconds = std::min(frameSeconds, 0.25);
        accumulator += frameSeconds;

        int steps = 0;

        while(accumulator >= fixedDelta && steps < maxCatchUpSteps){
            engine.update(fixedDelta);
            accumulator -= fixedDelta;
            ++steps;
            ++updatesThisSecond;
        }

        if(steps == maxCatchUpSteps){
            accumulator = 0.0;
        }

        engine.updateScene([]{
            // Scene mutations for this logical frame belong here.
        });

        if(now >= nextReport){
            std::printf("logic: %d fps\n", updatesThisSecond);
            std::fflush(stdout);
            updatesThisSecond = 0;
            nextReport = now + std::chrono::seconds(1);
        }

        const auto sleepTime = std::chrono::duration<double>(
            std::max(0.0, fixedDelta - accumulator)
        );
        std::this_thread::sleep_for(sleepTime);
    }
}

void renderFrameLoop(Engine& engine){
    while(!engine.shouldClose()){
        const auto renderStart = std::chrono::steady_clock::now();
        engine.render();
        const auto renderEnd = std::chrono::steady_clock::now();

        const double renderMilliseconds =
            std::chrono::duration<double, std::milli>(renderEnd - renderStart).count();
        std::printf("render: %.3f ms\n", renderMilliseconds);
        std::fflush(stdout);
    }
}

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
        root.light.transform.translate = {2.2, 3.2, -2.6};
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

        root.modelObject.mesh.loadModel(
            std::getenv("ENGINEG_MODEL") != nullptr
                ? std::getenv("ENGINEG_MODEL")
                : "table_scene/table_scene.egm"
        );
        root.modelObject.transform.translate = {0.0, 0.0, 0.0};
        root.modelObject.transform.rotate = {0.0, 0.0, 0.0, 1.0};
        root.modelObject.transform.scale = {1.0, 1.0, 1.0};
        root.modelObject.mesh.color = {1.0, 1.0, 1.0};

        Engine engine(&root, 1280, 720, "EngineG - Test");
        // Set ENGINEG_RASTER=1 to render with the deterministic raster pipeline,
        // which makes A/B comparisons of two models pixel exact.
        engine.setRayTracingEnabled(std::getenv("ENGINEG_RASTER") == nullptr);

        std::thread renderThread(renderFrameLoop, std::ref(engine));
        logicFrameLoop(engine);
        renderThread.join();
    }catch(const std::exception& exception){
        std::fprintf(stderr, "test: %s\n", exception.what());
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
