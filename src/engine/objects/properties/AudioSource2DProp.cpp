#include "AudioSource2DProp.hpp"

void AudioSource2DProp::play(){
    runtime_.push(engineg::audio_detail::AudioSourceCommandType::Play);
}

void AudioSource2DProp::pause(){
    runtime_.push(engineg::audio_detail::AudioSourceCommandType::Pause);
}

void AudioSource2DProp::stop(){
    runtime_.push(engineg::audio_detail::AudioSourceCommandType::Stop);
}

void AudioSource2DProp::seek(double seconds){
    runtime_.push(engineg::audio_detail::AudioSourceCommandType::Seek, seconds);
}

void AudioSource2DProp::setClip(const std::string& path){
    clip = path;
    runtime_.push(engineg::audio_detail::AudioSourceCommandType::SetClip, 0.0, path);
}
