#ifndef ENGINE_AUDIO_AUDIOSYSTEM_HPP
#define ENGINE_AUDIO_AUDIOSYSTEM_HPP

#include "AudioControl.hpp"
#include "AudioGraph.hpp"
#include "AudioPipeline.hpp"
#include "../EngineProperties.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace engineg::audio_detail {
class AudioSourceRuntime;
}

// Value snapshots published by Engine::update() on the logic thread and
// consumed by AudioSystem. The audio service and acoustic workers never read
// scene objects.
struct AudioSourceDesc {
    // Identity of the owning property component (AudioEmitterProp or
    // AudioSource2DProp). Used as the voice key.
    const void* owner = nullptr;
    // Identity of the owning scene object, used for acoustic self-exclusion.
    const void* object = nullptr;
    bool spatial = true;

    std::string clip;
    bool autoplay = true;
    bool loop = true;
    float volume = 1.0f;
    float pitch = 1.0f;
    float pan = 0.0f;

    // Runtime-only routing resolved from the project audio graph. 2D sources
    // without a path to a channel are muted; 3D emitters keep their spatial
    // direct path and leave graphBus empty.
    bool graphMuted = false;
    int graphChannelMask = 3;
    std::string graphBus;
    std::vector<AudioGraphPath> graphPaths;

    // 3D emitter fields (ignored for 2D sources).
    int attenuationModel = 0; // 0 inverse, 1 linear, 2 exponential
    float minDistance = 1.0f;
    float maxDistance = 100.0f;
    float rolloff = 1.0f;
    float innerAngle = 360.0f;
    float outerAngle = 360.0f;
    float outerGain = 1.0f;
    float doppler = 1.0f;
    bool occlusion = true;
    bool reflections = true;

    std::array<float, 3> position = {0.0f, 0.0f, 0.0f};
    // Emitter axis is the owning object's local -Z, like cameras and lights.
    std::array<float, 3> forward = {0.0f, 0.0f, -1.0f};
    std::array<float, 3> up = {0.0f, 1.0f, 0.0f};
};

struct AudioListenerDesc {
    bool valid = false;
    const void* object = nullptr;
    std::array<float, 3> position = {0.0f, 0.0f, 0.0f};
    std::array<float, 3> forward = {0.0f, 0.0f, -1.0f};
    std::array<float, 3> up = {0.0f, 1.0f, 0.0f};
};

// One triangle of acoustic geometry in world space. All triangles belonging
// to the same acoustic component share object and material values.
struct AudioAcousticTriangle {
    const void* object = nullptr;
    std::array<float, 3> p0 = {0.0f, 0.0f, 0.0f};
    std::array<float, 3> p1 = {0.0f, 0.0f, 0.0f};
    std::array<float, 3> p2 = {0.0f, 0.0f, 0.0f};
    std::array<float, 3> absorption = {0.0f, 0.0f, 0.0f};
    std::array<float, 3> transmission = {0.0f, 0.0f, 0.0f};
    float scattering = 0.0f;
};

struct AudioSceneSnapshot {
    // Changes when Engine swaps scene roots or reloads scene assets. Audio
    // velocities are reset when the epoch changes.
    std::uint64_t epoch = 0;
    AudioListenerDesc listener;
    std::vector<AudioSourceDesc> sources;
    std::vector<AudioAcousticTriangle> triangles;
};

struct AudioSystemStats {
    bool available = false;
    bool efx = false;
    int maxAuxiliarySends = 0;
    int configuredMaxVoices = 0;
    int sources = 0;
    int playingVoices = 0;
    int activeVoices = 0;
    int reflectionVoices = 0;
    int acousticTriangles = 0;
    std::uint64_t acousticCycles = 0;
    bool acousticBusy = false;
};

// Audio part of Engine. OpenAL Soft renders and mixes; miniaudio decodes clips
// to 48 kHz stereo PCM. All OpenAL state lives on the service thread.
class AudioSystem final : public AudioControl {
    public:
        AudioSystem();
        ~AudioSystem() override;

        AudioSystem(const AudioSystem&) = delete;
        AudioSystem& operator=(const AudioSystem&) = delete;

        // Applies the authored pipeline (falling back to the built-in pipeline
        // with a warning when it is absent or invalid) and initializes OpenAL.
        // Returns false when audio is disabled (for example when no device can
        // be opened); this is not an error for the engine.
        bool start(
            const EngineAudioProperties& properties,
            const std::filesystem::path& assetRoot,
            const std::string& deviceName = std::string(),
            const AudioPipeline* authoredPipeline = nullptr
        );
        void stop();
        bool running() const;

        // Warning from the most recent start(), empty when nothing degraded.
        const std::string& startupWarning() const;

        // Pipeline currently in use (authored data, independent of runtime
        // master volume and bus overrides).
        const AudioPipeline& pipeline() const;

        // Project audio node graph (sources -> processing nodes -> L/R).
        // An empty link list keeps the legacy bus routing active.
        void setAudioGraph(const AudioGraph& graph);

        // Publishes a value snapshot. deltaSeconds comes from Engine::update.
        bool updateScene(const AudioSceneSnapshot& snapshot, double deltaSeconds);

        // Suspends/resumes playback without destroying voices (Engine pause).
        void setPaused(bool paused);
        bool isPaused() const;

        AudioSystemStats stats() const;

        bool available() const override;
        float masterVolume() const override;
        bool muted() const override;
        void setMasterVolume(float volume) override;
        void setMuted(bool muted) override;
        void setAcousticsQuality(const std::string& quality) override;
        std::string acousticsQuality() const override;
        int activeVoiceCount() const override;

    private:
        // Gives the audio service thread access to a property's transport
        // queue and runtime atomics without exposing them publicly.
        static engineg::audio_detail::AudioSourceRuntime& runtimeFor(
            const void* owner,
            bool spatial
        );

        struct Impl;
        std::unique_ptr<Impl> impl_;
};

#endif
