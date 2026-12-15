#include "LogicFpsBehavior.hpp"

#include <cstdio>

void LogicFpsBehavior::onUpdate(double deltaSeconds){
    elapsedSeconds_ += deltaSeconds;
    ++updateCount_;

    if(elapsedSeconds_ < 1.0){
        return;
    }

    std::printf("logic: %d fps\n", updateCount_);
    std::fflush(stdout);

    elapsedSeconds_ -= 1.0;
    updateCount_ = 0;
}
