// Optional windowed sample/demo executable (ENGINEG_BUILD_SAMPLES=ON).
//   engineg_samples                         built-in 3D/2D sample scene
//   engineg_samples sample | test           same sample scene
//   engineg_samples animation <model> [clip] skeletal animation demo
#include <engine/Engine.hpp>

#include "objects/AnimationRoot.hpp"
#include "objects/TestRoot.hpp"
#include "objects/TestRoot2D.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <functional>
#include <string>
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

void runEngine(Engine& engine){
    std::thread renderThread(renderFrameLoop, std::ref(engine));
    logicFrameLoop(engine);
    renderThread.join();
}

void printUsage(const char* executable){
    std::fprintf(
        stderr,
        "usage: %s [sample | test | animation <model> [clip]]\n"
        "  (no arguments)             run the built-in 3D/2D sample scene\n"
        "  sample | test              run the built-in 3D/2D sample scene\n"
        "  animation <model> [clip]   run the skeletal animation demo\n",
        executable != nullptr ? executable : "engineg_samples"
    );
}

int runSample(){
    TestRoot root;
    TestRoot2D root2D;
    root.camera.pipe = &root2D.cameraPipe;

    Engine engine(&root, &root2D, 1280, 720, "EngineG - Samples");
    runEngine(engine);
    return EXIT_SUCCESS;
}

int runAnimation(const std::string& modelPath, const std::string& clip){
    AnimationRoot root(modelPath, clip);
    Engine engine(&root, 1280, 720, "EngineG - Animation Demo");
    runEngine(engine);
    return EXIT_SUCCESS;
}

int main(int argc, char** argv){
    try{
        if(argc == 1){
            return runSample();
        }

        const std::string mode = argv[1];
        if(mode == "sample" || mode == "test"){
            if(argc != 2){
                printUsage(argv[0]);
                return EXIT_FAILURE;
            }
            return runSample();
        }
        if(mode == "animation"){
            if(argc < 3 || argc > 4){
                printUsage(argv[0]);
                return EXIT_FAILURE;
            }
            return runAnimation(
                argv[2],
                argc >= 4 ? argv[3] : std::string{}
            );
        }

        printUsage(argv[0]);
        return EXIT_FAILURE;
    }catch(const std::exception& exception){
        std::fprintf(stderr, "engineg_samples: %s\n", exception.what());
        return EXIT_FAILURE;
    }
}
