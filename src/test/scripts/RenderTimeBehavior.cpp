#include "RenderTimeBehavior.hpp"

#include <cstdio>

void RenderTimeBehavior::onRender(){
    const auto now = std::chrono::steady_clock::now();

    if(hasPreviousRender_){
        const double renderMilliseconds =
            std::chrono::duration<double, std::milli>(now - previousRender_).count();
        std::printf("render: %.3f ms\n", renderMilliseconds);
        std::fflush(stdout);
    }

    previousRender_ = now;
    hasPreviousRender_ = true;
}
