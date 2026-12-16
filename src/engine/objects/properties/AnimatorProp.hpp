#ifndef OBJECT_PROPERTIES_ANIMATORPROP_HPP
#define OBJECT_PROPERTIES_ANIMATORPROP_HPP

#include <cstdint>
#include <string>

class AnimationRuntime;

// Playback controller for a skinned mesh. The engine advances it once per
// logic step after the owning object's behaviors have run. Scripts control
// playback through the public fields and transport methods; they never sample
// clips or build skinning matrices themselves.
class AnimatorProp {
    public:
        // Authored controls.
        std::string clip;          // Empty means rest pose.
        float speed = 1.0f;        // 1 = normal, 0 = no time advance, negative = reverse.
        bool loop = true;
        bool autoplay = true;      // Start playing on bind / clip switch.

        // Runtime state (read-only for scripts).
        double time() const{
            return time_;
        }

        double duration() const{
            return duration_;
        }

        bool playing() const{
            return playing_;
        }

        bool finished() const{
            return finished_;
        }

        // Transport commands are consumed by the next animation step.
        void play(const std::string& clipName = std::string());
        void pause();
        void stop();
        void seek(double seconds);

    private:
        friend class AnimationRuntime;

        enum class Command : uint8_t {
            None,
            Play,
            Pause,
            Stop
        };

        Command command_ = Command::None;
        bool seekPending_ = false;
        double seekTime_ = 0.0;
        double time_ = 0.0;
        double duration_ = 0.0;
        bool playing_ = false;
        bool finished_ = false;
        bool stopped_ = true;
};

#endif
