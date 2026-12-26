#ifndef ENGINE_AUDIO_AUDIOACOUSTICS_HPP
#define ENGINE_AUDIO_AUDIOACOUSTICS_HPP

#include "AudioSystem.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

// One early reflection path for a 3D emitter.
struct AcousticTap {
    double delaySeconds = 0.0;
    float gain = 0.0f;
    std::array<float, 3> direction = {0.0f, 0.0f, 1.0f};
    std::array<float, 3> position = {0.0f, 0.0f, 0.0f};
};

struct AcousticEmitterResponse {
    bool occluded = false;
    // Product of transmission coefficients of every surface crossed by the
    // direct emitter-to-listener segment, per frequency band.
    std::array<float, 3> directTransmission = {1.0f, 1.0f, 1.0f};
    float directGain = 1.0f;
    float lowpassHf = 1.0f;
    float cutoffHz = 20000.0f;
    std::vector<AcousticTap> taps;
};

struct AcousticTailResponse {
    bool valid = false;
    float gain = 0.0f;
    float decaySeconds = 1.5f;
    float damping = 0.5f;
    float diffusion = 0.7f;
    float hfGain = 0.8f;
};

struct AcousticResponse {
    AudioListenerDesc listener;
    std::unordered_map<const void*, AcousticEmitterResponse> emitters;
    AcousticTailResponse tail;
};

// CPU ray tracer for acoustic occlusion, transmission, early reflections and
// tail statistics. It is independent of the renderer and never touches scene
// objects; the caller passes a value snapshot from the audio worker.
class AcousticTracer {
    public:
        AcousticResponse compute(
            const AudioSceneSnapshot& snapshot,
            const std::string& quality,
            double maxDistance,
            double speedOfSound,
            double metersPerUnit,
            std::uint64_t cycle
        );

        // Direct segment transmission used by tests and the tracer itself.
        static std::array<float, 3> segmentTransmission(
            const AudioSceneSnapshot& snapshot,
            const std::array<float, 3>& from,
            const std::array<float, 3>& to,
            const void* excludeObjectA,
            const void* excludeObjectB,
            bool& blocked
        );
};

#endif
