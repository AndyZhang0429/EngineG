#ifndef OBJECT_PROPERTIES_AUDIOEMITTERPROP_HPP
#define OBJECT_PROPERTIES_AUDIOEMITTERPROP_HPP

#include "AudioSourceControl.hpp"

#include <string>

class AudioSystem;

// 3D sound emitter component. Authored fields are initialized by generated
// object classes; transport methods are consumed by the engine's audio
// service thread on the next audio block.
class AudioEmitterProp {
    public:
        enum class AttenuationModel {
            Inverse,
            Linear,
            Exponential
        };

        // Authored fields.
        std::string clip;
        bool autoplay = true;
        bool loop = true;
        float volume = 1.0f;
        float pitch = 1.0f;
        std::string bus = "SFX";
        AttenuationModel attenuationModel = AttenuationModel::Inverse;
        float minDistance = 1.0f;
        float maxDistance = 100.0f;
        float rolloff = 1.0f;
        float innerAngle = 360.0f;
        float outerAngle = 360.0f;
        float outerGain = 1.0f;
        float doppler = 1.0f;
        bool occlusion = true;
        bool reflections = true;

        // Runtime state (read-only for scripts).
        bool playing() const{
            return runtime_.playing();
        }

        bool paused() const{
            return runtime_.paused();
        }

        double time() const{
            return runtime_.time();
        }

        double duration() const{
            return runtime_.duration();
        }

        bool finished() const{
            return runtime_.finished();
        }

        // Transport commands are consumed by the next audio block.
        void play();
        void pause();
        void stop();
        void seek(double seconds);
        void setClip(const std::string& path);

    private:
        friend class AudioSystem;
        engineg::audio_detail::AudioSourceRuntime runtime_;
};

#endif
