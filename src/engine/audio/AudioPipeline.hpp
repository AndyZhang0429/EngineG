#ifndef ENGINE_AUDIO_AUDIOPIPELINE_HPP
#define ENGINE_AUDIO_AUDIOPIPELINE_HPP

#include <filesystem>
#include <map>
#include <string>
#include <vector>

// Authored global audio pipeline settings (stored in the project engine state).
// This header deliberately has no OpenAL dependency so the editor can validate
// pipelines without loading the runtime.
struct AudioEqPoint {
    double frequency = 1000.0;
    double gainDb = 0.0;
};

struct AudioEffectConfig {
    std::string type;
    // Numeric and boolean parameters. Waveform is stored as 0 (sine) or
    // 1 (triangle). Parameter ranges are validated by validateAudioPipeline().
    std::map<std::string, double> params;
    // Authored EQ control points for equalizer nodes. The editor's curve is
    // applied directly when present instead of the fitted EFX band parameters.
    std::vector<AudioEqPoint> curve;
};

struct AudioSendConfig {
    std::string bus;
    double gain = 1.0;
};

struct AudioBusConfig {
    std::string name;
    std::string parent = "Master";
    double gain = 1.0;
    std::vector<AudioEffectConfig> effects;
    std::vector<AudioSendConfig> sends;
};

struct AudioAcousticsConfig {
    std::string quality = "medium";
    double maxDistance = 100.0;
    // Optional OpenAL Soft HRTF binaural rendering (ALC_SOFT_HRTF).
    bool hrtf = false;
};

struct AudioDopplerConfig {
    bool enabled = true;
    double speedOfSound = 343.0;
    double metersPerUnit = 1.0;
    double maxShift = 0.5;
};

struct AudioPipeline {
    std::string format = "engineg.audiopipeline";
    int version = 1;
    int sampleRate = 48000;
    int maxVoices = 64;
    AudioAcousticsConfig acoustics;
    AudioDopplerConfig doppler;

    static AudioPipeline builtinDefault();
};

enum class AudioDiagnosticSeverity {
    Warning,
    Error
};

struct AudioPipelineDiagnostic {
    AudioDiagnosticSeverity severity = AudioDiagnosticSeverity::Error;
    std::string path;
    std::string message;
};

bool parseAudioPipeline(
    const std::string& text,
    AudioPipeline& pipeline,
    std::vector<AudioPipelineDiagnostic>& diagnostics,
    const std::string& location = "Audio/pipeline.json"
);

bool loadAudioPipelineFile(
    const std::filesystem::path& path,
    AudioPipeline& pipeline,
    std::vector<AudioPipelineDiagnostic>& diagnostics,
    const std::string& location = "Audio/pipeline.json"
);

std::vector<AudioPipelineDiagnostic> validateAudioPipeline(
    const AudioPipeline& pipeline
);

// Deterministic JSON representation accepted by parseAudioPipeline(). Fields
// are written explicitly so the editor can round-trip edited pipelines.
std::string serializeAudioPipeline(const AudioPipeline& pipeline);

// Validates one effect node configuration (type, parameter names/ranges and
// OpenAL EFX compatibility warnings). Used by the audio graph editor data.
std::vector<AudioPipelineDiagnostic> validateAudioEffectConfig(
    const AudioEffectConfig& effect,
    const std::string& path
);

#endif
