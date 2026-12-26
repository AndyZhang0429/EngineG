#ifndef OBJECT_PROPERTIES_AUDIOSOURCECONTROL_HPP
#define OBJECT_PROPERTIES_AUDIOSOURCECONTROL_HPP

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace engineg::audio_detail {

enum class AudioSourceCommandType : std::uint8_t {
    None,
    Play,
    Pause,
    Stop,
    Seek,
    SetClip
};

struct AudioSourceCommand {
    AudioSourceCommandType type = AudioSourceCommandType::None;
    double seconds = 0.0;
    std::string clip;
};

// Shared between an audio property component (logic thread) and AudioSystem
// (audio service thread). Authored fields stay public on the property; runtime
// values and transport requests cross the thread boundary through this object.
class AudioSourceRuntime {
    public:
        void push(AudioSourceCommandType type, double seconds = 0.0,
                  const std::string& clip = std::string()){
            std::lock_guard<std::mutex> lock(mutex_);
            AudioSourceCommand command;
            command.type = type;
            command.seconds = seconds;
            command.clip = clip;
            commands_.push_back(std::move(command));
        }

        std::vector<AudioSourceCommand> consume(){
            std::lock_guard<std::mutex> lock(mutex_);
            std::vector<AudioSourceCommand> result;
            result.swap(commands_);
            return result;
        }

        void setRuntime(bool playing, bool paused, bool finished,
                        double time, double duration){
            playing_.store(playing, std::memory_order_relaxed);
            paused_.store(paused, std::memory_order_relaxed);
            finished_.store(finished, std::memory_order_relaxed);
            time_.store(time, std::memory_order_relaxed);
            duration_.store(duration, std::memory_order_relaxed);
        }

        bool playing() const{
            return playing_.load(std::memory_order_relaxed);
        }

        bool paused() const{
            return paused_.load(std::memory_order_relaxed);
        }

        bool finished() const{
            return finished_.load(std::memory_order_relaxed);
        }

        double time() const{
            return time_.load(std::memory_order_relaxed);
        }

        double duration() const{
            return duration_.load(std::memory_order_relaxed);
        }

    private:
        mutable std::mutex mutex_;
        std::vector<AudioSourceCommand> commands_;
        std::atomic<bool> playing_{false};
        std::atomic<bool> paused_{false};
        std::atomic<bool> finished_{false};
        std::atomic<double> time_{0.0};
        std::atomic<double> duration_{0.0};
};

} // namespace engineg::audio_detail

#endif
