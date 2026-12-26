#include "AudioEmitterProp.hpp"

void AudioEmitterProp::play(){
    runtime_.push(engineg::audio_detail::AudioSourceCommandType::Play);
}

void AudioEmitterProp::pause(){
    runtime_.push(engineg::audio_detail::AudioSourceCommandType::Pause);
}

void AudioEmitterProp::stop(){
    runtime_.push(engineg::audio_detail::AudioSourceCommandType::Stop);
}

void AudioEmitterProp::seek(double seconds){
    runtime_.push(engineg::audio_detail::AudioSourceCommandType::Seek, seconds);
}

void AudioEmitterProp::setClip(const std::string& path){
    clip = path;
    runtime_.push(engineg::audio_detail::AudioSourceCommandType::SetClip, 0.0, path);
}
