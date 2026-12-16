#include <engine/Engine.hpp>

#include "objects/AnimationRoot.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <functional>
#include <thread>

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

int main(int argc, char** argv){
    if(argc < 2){
        std::fprintf(stderr, "usage: animation_demo <model> [clip]\n");
        return EXIT_FAILURE;
    }

    try{
        AnimationRoot root(argv[1], argc >= 3 ? argv[2] : "");

        Engine engine(&root, 1280, 720, "EngineG - Animation Demo");

        std::thread renderThread(renderFrameLoop, std::ref(engine));
        logicFrameLoop(engine);
        renderThread.join();
    }catch(const std::exception& exception){
        std::fprintf(stderr, "animation_demo: %s\n", exception.what());
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
