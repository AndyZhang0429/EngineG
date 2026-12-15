#include <engine/Engine.hpp>

#include "objects/TestRoot.hpp"
#include "objects/TestRoot2D.hpp"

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
    double accumulator = 0.0;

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
        }

        if(steps == maxCatchUpSteps){
            accumulator = 0.0;
        }

        const auto sleepTime = std::chrono::duration<double>(
            std::max(0.0, fixedDelta - accumulator)
        );
        std::this_thread::sleep_for(sleepTime);
    }
}

void renderFrameLoop(Engine& engine){
    while(!engine.shouldClose()){
        engine.render();
    }
}

int main(){
    try{
        TestRoot root;
        TestRoot2D root2D;
        root.camera.pipe = &root2D.cameraPipe;

        Engine engine(&root, &root2D, 1280, 720, "EngineG - Test");

        std::thread renderThread(renderFrameLoop, std::ref(engine));
        logicFrameLoop(engine);
        renderThread.join();
    }catch(const std::exception& exception){
        std::fprintf(stderr, "test: %s\n", exception.what());
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
