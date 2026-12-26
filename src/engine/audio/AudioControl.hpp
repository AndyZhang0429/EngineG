#ifndef ENGINE_AUDIO_AUDIOCONTROL_HPP
#define ENGINE_AUDIO_AUDIOCONTROL_HPP

#include <string>

// Global audio controls exposed through Engine::audio(). Implemented by
// AudioSystem. All methods are safe to call before audio initialization and
// from the logic thread; they never block on the audio service thread.
class AudioControl {
    public:
        virtual ~AudioControl() = default;

        // False when no OpenAL device (including the Null fallback) could be
        // opened. Every control remains a safe no-op in that state.
        virtual bool available() const = 0;

        virtual float masterVolume() const = 0;
        virtual bool muted() const = 0;
        virtual void setMasterVolume(float volume) = 0;
        virtual void setMuted(bool muted) = 0;

        // Runtime overrides for buses defined in the pipeline. Setting a gain
        // replaces the pipeline's authored gain for the lifetime of the
        // engine; muting is independent and multiplies the effective gain by 0.
        virtual void setBusGain(const std::string& name, float gain) = 0;
        virtual void setBusMuted(const std::string& name, bool muted) = 0;
        virtual float busGain(const std::string& name) const = 0;
        virtual bool busMuted(const std::string& name) const = 0;

        // "off", "low", "medium" or "high".
        virtual void setAcousticsQuality(const std::string& quality) = 0;
        virtual std::string acousticsQuality() const = 0;

        // Number of primary voices currently producing sound (0 when audio is
        // disabled). Used by editor Audio Preview status displays.
        virtual int activeVoiceCount() const{
            return 0;
        }
};

#endif
