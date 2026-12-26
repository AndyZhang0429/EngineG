#ifndef OBJECT_PROPERTIES_AUDIOSOURCE2DPROP_HPP
#define OBJECT_PROPERTIES_AUDIOSOURCE2DPROP_HPP

#include "AudioSourceControl.hpp"

#include <string>

class AudioSystem;

// Non-spatialized 2D sound source. It is routed through the project audio node
// graph and shares the voice budget with 3D emitters, but never passes through
// the recorder, acoustics or Doppler.
class AudioSource2DProp {
    public:
        // Authored fields.
        std::string clip;
        bool autoplay = true;
        bool loop = true;
        float volume = 1.0f;
        float pitch = 1.0f;
        float pan = 0.0f;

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
