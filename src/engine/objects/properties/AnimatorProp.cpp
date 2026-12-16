#include "AnimatorProp.hpp"

void AnimatorProp::play(const std::string& clipName){
    if(!clipName.empty()){
        clip = clipName;
    }

    command_ = Command::Play;
}

void AnimatorProp::pause(){
    command_ = Command::Pause;
}

void AnimatorProp::stop(){
    command_ = Command::Stop;
}

void AnimatorProp::seek(double seconds){
    seekPending_ = true;
    seekTime_ = seconds;
}
