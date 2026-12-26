#include "AudioSystem.hpp"

#include "AudioAcoustics.hpp"
#include "AudioGraphMixer.hpp"
#include "../objects/properties/AudioEmitterProp.hpp"
#include "../objects/properties/AudioSource2DProp.hpp"

#define MA_NO_DEVICE_IO
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

#ifndef AL_ALEXT_PROTOTYPES
#define AL_ALEXT_PROTOTYPES
#endif
#ifndef ALC_ALEXT_PROTOTYPES
#define ALC_ALEXT_PROTOTYPES
#endif
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>
#include <AL/efx.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

constexpr int kEngineSampleRate = 48000;
constexpr int kChannels = 2;
constexpr ma_uint64 kChunkFrames = 8192;
constexpr int kQueueDepth = 4;
constexpr int kMaxAuxiliarySends = 8;
constexpr int kMaxReflectionVoices = 8;
constexpr double kMaxReflectionClipSeconds = 15.0;
constexpr const char* kAcousticSlotKey = "__acoustic_tail__";

using Clock = std::chrono::steady_clock;
using Command = engineg::audio_detail::AudioSourceCommand;
using CommandType = engineg::audio_detail::AudioSourceCommandType;

std::string lowerCopy(std::string value){
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c){
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

bool safeRelativePath(const std::string& raw, std::filesystem::path& normalized){
    if(raw.empty()){
        return false;
    }
    std::string text = raw;
    std::replace(text.begin(), text.end(), '\\', '/');
    if(text.front() == '/'){
        return false;
    }
    if(text.size() >= 2 && text[1] == ':' &&
       std::isalpha(static_cast<unsigned char>(text[0]))){
        return false;
    }
    std::filesystem::path path(text);
    if(path.is_absolute()){
        return false;
    }
    path = path.lexically_normal();
    if(path.empty()){
        return false;
    }
    for(const std::filesystem::path& component : path){
        if(component == ".."){
            return false;
        }
    }
    normalized = path;
    return true;
}

bool isRegularFile(const std::filesystem::path& path){
    std::error_code error;
    return std::filesystem::is_regular_file(path, error);
}

std::filesystem::path defaultAssetRoot(){
    std::error_code error;
    const std::filesystem::path assets = std::filesystem::current_path(error) / "Assets";
    if(!error && std::filesystem::is_directory(assets, error)){
        return assets;
    }
    return std::filesystem::current_path(error);
}

void forceNullOpenALBackend(){
    // OpenAL Soft selects its null backend through ALSOFT_DRIVERS; the backend
    // list is read before the first device is opened.
#if defined(_WIN32)
    _putenv_s("ALSOFT_DRIVERS", "null");
#else
    setenv("ALSOFT_DRIVERS", "null", 1);
#endif
}

float clampValue(float value, float minimum, float maximum){
    if(!std::isfinite(value)){
        return minimum;
    }
    return std::clamp(value, minimum, maximum);
}

float smoothAlpha(double elapsedSeconds, double timeConstant){
    if(elapsedSeconds <= 0.0 || timeConstant <= 0.0){
        return 1.0f;
    }
    return static_cast<float>(1.0 - std::exp(-elapsedSeconds / timeConstant));
}

float distanceGainFor(const AudioSourceDesc& desc, float distance){
    const float minimum = std::max(desc.minDistance, 1.0e-3f);
    float maximum = std::max(desc.maxDistance, minimum + 1.0e-3f);
    if(distance <= minimum){
        return 1.0f;
    }
    if(distance >= maximum){
        return 0.0f;
    }
    const float rolloff = std::max(desc.rolloff, 0.0f);
    float gain = 1.0f;
    switch(desc.attenuationModel){
        case 1: {
            gain = 1.0f - rolloff * (distance - minimum) / (maximum - minimum);
            break;
        }
        case 2: {
            gain = rolloff <= 0.0f ? 1.0f : std::pow(distance / minimum, -rolloff);
            break;
        }
        default: {
            gain = rolloff <= 0.0f ? 1.0f : minimum / (minimum + rolloff * (distance - minimum));
            break;
        }
    }
    return clampValue(gain, 0.0f, 1.0f);
}

float vecDistance(const std::array<float, 3>& left, const std::array<float, 3>& right){
    const float x = left[0] - right[0];
    const float y = left[1] - right[1];
    const float z = left[2] - right[2];
    return std::sqrt(x * x + y * y + z * z);
}

ALenum filterTypeFor(const std::string& type){
    switch(lowerCopy(type)[0]){
        default: break;
    }
    const std::string normalized = lowerCopy(type);
    if(normalized == "lowpass"){
        return AL_FILTER_LOWPASS;
    }
    if(normalized == "highpass"){
        return AL_FILTER_HIGHPASS;
    }
    if(normalized == "bandpass"){
        return AL_FILTER_BANDPASS;
    }
    return AL_FILTER_NULL;
}

bool isFilterEffect(const std::string& type){
    return filterTypeFor(type) != AL_FILTER_NULL;
}

float paramOr(const AudioEffectConfig& effect, const char* key, float fallback){
    const auto it = effect.params.find(key);
    return it == effect.params.end() ? fallback : static_cast<float>(it->second);
}

bool applyFilterConfig(ALuint filter, const AudioEffectConfig& effect, bool& efxOk){
    const ALenum type = filterTypeFor(effect.type);
    if(type == AL_FILTER_NULL || filter == 0){
        return false;
    }
    alFilteri(filter, AL_FILTER_TYPE, static_cast<ALint>(type));
    if(alGetError() != AL_NO_ERROR){
        efxOk = false;
        return false;
    }
    const std::string normalized = lowerCopy(effect.type);
    if(normalized == "lowpass"){
        alFilterf(filter, AL_LOWPASS_GAIN, clampValue(paramOr(effect, "gain", 1.0f), 0.0f, 1.0f));
        alFilterf(filter, AL_LOWPASS_GAINHF,
                   clampValue(paramOr(effect, "gainHF", 1.0f), 0.0f, 1.0f));
    }else if(normalized == "highpass"){
        alFilterf(filter, AL_HIGHPASS_GAIN, clampValue(paramOr(effect, "gain", 1.0f), 0.0f, 1.0f));
        alFilterf(filter, AL_HIGHPASS_GAINLF,
                   clampValue(paramOr(effect, "gainLF", 1.0f), 0.0f, 1.0f));
    }else if(normalized == "bandpass"){
        alFilterf(filter, AL_BANDPASS_GAIN, clampValue(paramOr(effect, "gain", 1.0f), 0.0f, 1.0f));
        alFilterf(filter, AL_BANDPASS_GAINLF,
                   clampValue(paramOr(effect, "gainLF", 1.0f), 0.0f, 1.0f));
        alFilterf(filter, AL_BANDPASS_GAINHF,
                   clampValue(paramOr(effect, "gainHF", 1.0f), 0.0f, 1.0f));
    }
    (void)efxOk;
    return true;
}

// Returns the slot gain multiplier contributed by a non-filter effect (wet /
// makeup), applying only EFX effect parameters. Filter buses are configured by
// applyFilterConfig instead.
float applyEffectConfig(ALuint effect, const AudioEffectConfig& config){
    if(effect == 0){
        return 1.0f;
    }
    const std::string type = lowerCopy(config.type);
    float wet = clampValue(paramOr(config, "wet", 1.0f), 0.0f, 1.0f);
    if(type == "reverb"){
        const ALenum previousError = alGetError();
        (void)previousError;
        alEffecti(effect, AL_EFFECT_TYPE, AL_EFFECT_EAXREVERB);
        const float room = paramOr(config, "room", -1.0f);
        const float damping = paramOr(config, "damping", -1.0f);
        float density = 1.0f;
        float diffusion = 1.0f;
        float decayTime = 1.5f;
        float decayHFRatio = 1.0f;
        float gainHF = 1.0f;
        float reflectionsGain = 1.0f;
        float lateReverbGain = 1.0f;
        float gain = 1.0f;
        if(room >= 0.0f){
            density = clampValue(0.35f + 0.65f * room, 0.0f, 1.0f);
            diffusion = clampValue(0.35f + 0.65f * room, 0.0f, 1.0f);
            reflectionsGain = clampValue(0.5f + 0.9f * room, 0.0f, 3.16f);
            lateReverbGain = clampValue(0.5f + 1.2f * room, 0.0f, 10.0f);
        }
        if(damping >= 0.0f){
            decayHFRatio = clampValue(1.0f - 0.85f * damping, 0.1f, 2.0f);
            gainHF = clampValue(1.0f - 0.8f * damping, 0.0f, 1.0f);
        }
        if(config.params.count("density")) density = clampValue(paramOr(config, "density", density), 0.0f, 1.0f);
        if(config.params.count("diffusion")) diffusion = clampValue(paramOr(config, "diffusion", diffusion), 0.0f, 1.0f);
        if(config.params.count("decayTime")) decayTime = clampValue(paramOr(config, "decayTime", decayTime), 0.1f, 20.0f);
        if(config.params.count("decayHFRatio")) decayHFRatio = clampValue(paramOr(config, "decayHFRatio", decayHFRatio), 0.1f, 2.0f);
        if(config.params.count("gain")) gain = clampValue(paramOr(config, "gain", gain), 0.0f, 1.0f);
        if(config.params.count("gainHF")) gainHF = clampValue(paramOr(config, "gainHF", gainHF), 0.0f, 1.0f);
        if(config.params.count("reflectionsGain")) reflectionsGain = clampValue(paramOr(config, "reflectionsGain", reflectionsGain), 0.0f, 3.16f);
        if(config.params.count("lateReverbGain")) lateReverbGain = clampValue(paramOr(config, "lateReverbGain", lateReverbGain), 0.0f, 10.0f);
        alEffectf(effect, AL_EAXREVERB_DENSITY, density);
        alEffectf(effect, AL_EAXREVERB_DIFFUSION, diffusion);
        alEffectf(effect, AL_EAXREVERB_GAIN, gain);
        alEffectf(effect, AL_EAXREVERB_GAINHF, gainHF);
        alEffectf(effect, AL_EAXREVERB_GAINLF, clampValue(paramOr(config, "gainLF", 1.0f), 0.0f, 1.0f));
        alEffectf(effect, AL_EAXREVERB_DECAY_TIME, decayTime);
        alEffectf(effect, AL_EAXREVERB_DECAY_HFRATIO, decayHFRatio);
        alEffectf(effect, AL_EAXREVERB_DECAY_LFRATIO, clampValue(paramOr(config, "decayLFRatio", 1.0f), 0.1f, 2.0f));
        alEffectf(effect, AL_EAXREVERB_REFLECTIONS_GAIN, reflectionsGain);
        alEffectf(effect, AL_EAXREVERB_REFLECTIONS_DELAY, clampValue(paramOr(config, "reflectionsDelay", 0.0f), 0.0f, 0.3f));
        alEffectf(effect, AL_EAXREVERB_LATE_REVERB_GAIN, lateReverbGain);
        alEffectf(effect, AL_EAXREVERB_LATE_REVERB_DELAY, clampValue(paramOr(config, "lateReverbDelay", 0.0f), 0.0f, 0.1f));
        alEffectf(effect, AL_EAXREVERB_AIR_ABSORPTION_GAINHF, clampValue(paramOr(config, "airAbsorptionGainHF", 1.0f), 0.892f, 1.0f));
        alEffectf(effect, AL_EAXREVERB_ROOM_ROLLOFF_FACTOR, clampValue(paramOr(config, "roomRolloffFactor", 0.0f), 0.0f, 10.0f));
        alEffecti(effect, AL_EAXREVERB_DECAY_HFLIMIT, paramOr(config, "decayHFLimit", 1.0f) > 0.5f ? AL_TRUE : AL_FALSE);
        alEffectf(effect, AL_EAXREVERB_ECHO_TIME, clampValue(paramOr(config, "echoTime", 0.25f), 0.0f, 0.1f));
        alEffectf(effect, AL_EAXREVERB_ECHO_DEPTH, clampValue(paramOr(config, "echoDepth", 0.0f), 0.0f, 1.0f));
        alEffectf(effect, AL_EAXREVERB_MODULATION_TIME, clampValue(paramOr(config, "modulationTime", 0.25f), 0.0f, 10.0f));
        alEffectf(effect, AL_EAXREVERB_MODULATION_DEPTH, clampValue(paramOr(config, "modulationDepth", 0.0f), 0.0f, 1.0f));
        alEffectf(effect, AL_EAXREVERB_HFREFERENCE, clampValue(paramOr(config, "hfReference", 5000.0f), 1000.0f, 20000.0f));
        alEffectf(effect, AL_EAXREVERB_LFREFERENCE, clampValue(paramOr(config, "lfReference", 250.0f), 20.0f, 1000.0f));
    }else if(type == "echo"){
        alEffecti(effect, AL_EFFECT_TYPE, AL_EFFECT_ECHO);
        alEffectf(effect, AL_ECHO_DELAY, clampValue(paramOr(config, "delay", 0.1f), 0.0f, 0.207f));
        alEffectf(effect, AL_ECHO_LRDELAY, clampValue(paramOr(config, "lrDelay", 0.1f), 0.0f, 0.404f));
        alEffectf(effect, AL_ECHO_DAMPING, clampValue(paramOr(config, "damping", 0.5f), 0.0f, 0.99f));
        alEffectf(effect, AL_ECHO_FEEDBACK, clampValue(paramOr(config, "feedback", 0.5f), 0.0f, 1.0f));
        alEffectf(effect, AL_ECHO_SPREAD, clampValue(paramOr(config, "spread", -1.0f), -1.0f, 1.0f));
    }else if(type == "chorus" || type == "flanger"){
        const bool chorus = type == "chorus";
        alEffecti(effect, AL_EFFECT_TYPE, chorus ? AL_EFFECT_CHORUS : AL_EFFECT_FLANGER);
        const bool waveform = paramOr(config, "waveform", 0.0f) > 0.5f;
        if(chorus){
            alEffecti(effect, AL_CHORUS_WAVEFORM, waveform ? AL_CHORUS_MAX_WAVEFORM : AL_CHORUS_MIN_WAVEFORM);
            alEffectf(effect, AL_CHORUS_PHASE, clampValue(paramOr(config, "phase", 90.0f), -180.0f, 180.0f));
            alEffectf(effect, AL_CHORUS_RATE, clampValue(paramOr(config, "rate", 1.1f), 0.0f, 10.0f));
            alEffectf(effect, AL_CHORUS_DEPTH, clampValue(paramOr(config, "depth", 0.1f), 0.0f, 1.0f));
            alEffectf(effect, AL_CHORUS_FEEDBACK, clampValue(paramOr(config, "feedback", 0.25f), -1.0f, 1.0f));
            alEffectf(effect, AL_CHORUS_DELAY, clampValue(paramOr(config, "delay", 0.016f), 0.0f, 0.016f));
        }else{
            alEffecti(effect, AL_FLANGER_WAVEFORM, waveform ? AL_FLANGER_MAX_WAVEFORM : AL_FLANGER_MIN_WAVEFORM);
            alEffectf(effect, AL_FLANGER_PHASE, clampValue(paramOr(config, "phase", 0.0f), -180.0f, 180.0f));
            alEffectf(effect, AL_FLANGER_RATE, clampValue(paramOr(config, "rate", 0.27f), 0.0f, 10.0f));
            alEffectf(effect, AL_FLANGER_DEPTH, clampValue(paramOr(config, "depth", 1.0f), 0.0f, 1.0f));
            alEffectf(effect, AL_FLANGER_FEEDBACK, clampValue(paramOr(config, "feedback", 0.0f), -1.0f, 1.0f));
            alEffectf(effect, AL_FLANGER_DELAY, clampValue(paramOr(config, "delay", 0.002f), 0.0f, 0.004f));
        }
    }else if(type == "compressor"){
        alEffecti(effect, AL_EFFECT_TYPE, AL_EFFECT_COMPRESSOR);
        const bool enabled = paramOr(config, "enabled", paramOr(config, "on", 1.0f)) > 0.5f;
        alEffecti(effect, AL_COMPRESSOR_ONOFF, enabled ? AL_TRUE : AL_FALSE);
        wet *= clampValue(paramOr(config, "makeup", 1.0f), 0.0f, 4.0f);
    }else if(type == "equalizer"){
        alEffecti(effect, AL_EFFECT_TYPE, AL_EFFECT_EQUALIZER);
        alEffectf(effect, AL_EQUALIZER_LOW_GAIN, clampValue(paramOr(config, "lowGain", 1.0f), 0.126f, 7.943f));
        alEffectf(effect, AL_EQUALIZER_LOW_CUTOFF, clampValue(paramOr(config, "lowCutoff", 200.0f), 50.0f, 800.0f));
        alEffectf(effect, AL_EQUALIZER_MID1_GAIN, clampValue(paramOr(config, "mid1Gain", 1.0f), 0.126f, 7.943f));
        alEffectf(effect, AL_EQUALIZER_MID1_CENTER, clampValue(paramOr(config, "mid1Center", 500.0f), 100.0f, 8000.0f));
        alEffectf(effect, AL_EQUALIZER_MID1_WIDTH, clampValue(paramOr(config, "mid1Width", 1.0f), 0.01f, 1.0f));
        alEffectf(effect, AL_EQUALIZER_MID2_GAIN, clampValue(paramOr(config, "mid2Gain", 1.0f), 0.126f, 7.943f));
        alEffectf(effect, AL_EQUALIZER_MID2_CENTER, clampValue(paramOr(config, "mid2Center", 3000.0f), 100.0f, 8000.0f));
        alEffectf(effect, AL_EQUALIZER_MID2_WIDTH, clampValue(paramOr(config, "mid2Width", 1.0f), 0.01f, 1.0f));
        alEffectf(effect, AL_EQUALIZER_HIGH_GAIN, clampValue(paramOr(config, "highGain", 1.0f), 0.126f, 7.943f));
        alEffectf(effect, AL_EQUALIZER_HIGH_CUTOFF, clampValue(paramOr(config, "highCutoff", 6000.0f), 4000.0f, 16000.0f));
    }else if(type == "distortion"){
        alEffecti(effect, AL_EFFECT_TYPE, AL_EFFECT_DISTORTION);
        alEffectf(effect, AL_DISTORTION_EDGE, clampValue(paramOr(config, "edge", 0.2f), 0.0f, 1.0f));
        alEffectf(effect, AL_DISTORTION_GAIN, clampValue(paramOr(config, "gain", 0.05f), 0.01f, 1.0f));
        alEffectf(effect, AL_DISTORTION_LOWPASS_CUTOFF, clampValue(paramOr(config, "lowpassCutoff", 8000.0f), 80.0f, 24000.0f));
        alEffectf(effect, AL_DISTORTION_EQCENTER, clampValue(paramOr(config, "eqCenter", 3600.0f), 80.0f, 24000.0f));
        alEffectf(effect, AL_DISTORTION_EQBANDWIDTH, clampValue(paramOr(config, "eqBandwidth", 3600.0f), 80.0f, 24000.0f));
    }else if(type == "ringmodulator"){
        alEffecti(effect, AL_EFFECT_TYPE, AL_EFFECT_RING_MODULATOR);
        alEffectf(effect, AL_RING_MODULATOR_FREQUENCY, clampValue(paramOr(config, "frequency", 440.0f), 0.0f, 8000.0f));
        alEffectf(effect, AL_RING_MODULATOR_HIGHPASS_CUTOFF, clampValue(paramOr(config, "highpassCutoff", 800.0f), 0.0f, 24000.0f));
        const bool waveform = paramOr(config, "waveform", 0.0f) > 0.5f;
        alEffecti(effect, AL_RING_MODULATOR_WAVEFORM, waveform ? AL_RING_MODULATOR_SAWTOOTH : AL_RING_MODULATOR_SINUSOID);
    }else if(type == "autowah"){
        alEffecti(effect, AL_EFFECT_TYPE, AL_EFFECT_AUTOWAH);
        alEffectf(effect, AL_AUTOWAH_ATTACK_TIME, clampValue(paramOr(config, "attackTime", 0.06f), 0.0f, 1.0f));
        alEffectf(effect, AL_AUTOWAH_RELEASE_TIME, clampValue(paramOr(config, "releaseTime", 0.6f), 0.0f, 1.0f));
        alEffectf(effect, AL_AUTOWAH_RESONANCE, clampValue(paramOr(config, "resonance", 1000.0f), 2.0f, 1000.0f));
        alEffectf(effect, AL_AUTOWAH_PEAK_GAIN, clampValue(paramOr(config, "peakGain", 1.0f), 0.0f, 1.0f));
    }
    while(alGetError() != AL_NO_ERROR){
    }
    return wet;
}

} // namespace

engineg::audio_detail::AudioSourceRuntime& AudioSystem::runtimeFor(
    const void* owner,
    bool spatial
){
    if(spatial){
        AudioEmitterProp* prop = const_cast<AudioEmitterProp*>(
            static_cast<const AudioEmitterProp*>(owner)
        );
        return prop->runtime_;
    }
    AudioSource2DProp* prop = const_cast<AudioSource2DProp*>(
        static_cast<const AudioSource2DProp*>(owner)
    );
    return prop->runtime_;
}

struct AudioSystem::Impl {
    explicit Impl(AudioSystem* owner) : self(owner){}
    ~Impl(){
        stop();
    }

    struct QueueEntry {
        int slot = 0;
        ma_uint64 frames = 0;
    };

    struct TapVoice {
        enum class Phase : std::uint8_t {
            Idle,
            Waiting,
            Playing,
            Paused,
            Finished
        };
        ALuint source = 0;
        ALuint buffer = 0;
        double delaySeconds = 0.0;
        std::array<float, 3> direction = {0.0f, 0.0f, 1.0f};
        float gainTarget = 0.0f;
        float smoothGain = 0.0f;
        double pendingStart = 0.0;
        std::uint64_t syncedSerial = std::numeric_limits<std::uint64_t>::max();
        bool loopApplied = true;
        Phase phase = Phase::Idle;
    };

    struct Voice {
        const void* owner = nullptr;
        const void* object = nullptr;
        bool spatial = true;
        AudioSourceDesc desc;
        std::string requestedClip;
        bool clipInitialized = false;

        // Decoded clip and OpenAL resources (service thread only).
        ma_decoder decoder{};
        bool decoderOpen = false;
        bool clipFailed = false;
        bool decoderAtEnd = false;
        std::filesystem::path resolvedRelativePath;
        std::filesystem::path resolvedPath;
        std::uint64_t totalFrames = 0;
        double duration = 0.0;
        ALuint source = 0;
        std::array<ALuint, kQueueDepth> buffers{};
        bool buffersAllocated = false;
        std::array<int, kQueueDepth> freeSlots{};
        int freeSlotCount = 0;
        std::deque<QueueEntry> queue;
        std::vector<int16_t> scratch;
        ALuint occlusionFilter = 0;

        // Transport state.
        bool intentPlay = false;
        bool pausedByUser = false;
        bool finished = false;
        bool loopApplied = true;
        // True while a stopped source holds buffers that were queued ahead of
        // playback. OpenAL Soft reports those as "processed" on a stopped
        // source, so they must not be unqueued before the source is started.
        bool awaitingStart = false;
        std::uint64_t seekBaseFrames = 0;
        std::uint64_t processedFrames = 0;
        bool prepared = false;

        // Spatial smoothing.
        float smoothBaseGain = 0.0f;
        float smoothOcclusionGain = 1.0f;
        float smoothOcclusionHf = 1.0f;
        float smoothOcclusionCutoff = 20000.0f;
        bool hasOcclusionSample = false;
        std::array<float, 3> velocity = {0.0f, 0.0f, 0.0f};
        std::array<float, 3> previousPosition = {0.0f, 0.0f, 0.0f};
        bool hasPreviousPosition = false;
        std::uint64_t velocityEpoch = 0;
        float lastCullPriority = 0.0f;
        bool culled = false;

        // Early reflection tap sources and the full decoded PCM shared by
        // their static buffers (service thread only).
        std::vector<TapVoice> reflectionTaps;
        std::vector<int16_t> fullPcm;
        ma_uint64 fullPcmFrames = 0;
        bool fullPcmLoaded = false;
        bool fullPcmUnavailable = false;
        AudioGraphMixer graphMixer;
        std::string graphSignature;
        std::uint64_t transportSerial = 0;
    };

    struct SendRoute {
        int sourceBus = -1;
        int targetBus = -1;
        ALuint effect = 0;
        ALuint slot = 0;
        ALuint filter = 0;
        float inputGain = 1.0f;
        bool includeTargetChain = true;
        float wet = 1.0f;
        float lastSlotGain = -1.0f;
    };

    struct BusRuntime {
        const AudioBusConfig* config = nullptr;
        int parent = -1;
        bool hasFilter = false;
        bool hasEffect = false;
        AudioEffectConfig filterConfig;
        AudioEffectConfig effectConfig;
        ALuint filterId = 0;
        float wet = 1.0f;
        ALuint directFilterId = 0;
    };

    struct ControlState {
        float masterVolume = 0.85f;
        bool muted = false;
        std::string quality;
    };

    AudioSystem* self = nullptr;

    // Configuration.
    EngineAudioProperties properties;
    AudioPipeline pipeline;
    // Runtime copy of the authored pipeline plus synthetic per-source route
    // buses generated from the audio node graph.
    std::vector<AudioBusConfig> runtimeBuses;
    std::vector<AudioGraphRoute> graphRoutes;
    std::unordered_map<const void*, std::size_t> graphRouteByOwner;
    AudioGraph pendingAudioGraph;
    std::mutex audioGraphMutex;
    bool audioGraphDirty = true;
    EngineProperties engineProperties;
    std::filesystem::path assetRoot;
    std::string startupWarning;
    EngineAudioProperties startupProperties;

    // Control state (logic thread writes, service/worker reads under mutex).
    mutable std::mutex controlMutex;
    float masterVolume = 0.85f;
    bool muted = false;
    std::string qualityOverride;

    // Snapshot channel.
    std::mutex snapshotMutex;
    AudioSceneSnapshot pendingScene;
    bool hasPendingScene = false;
    double pendingDeltaSeconds = 0.0;
    std::atomic<bool> wake{false};
    std::mutex waitMutex;
    std::condition_variable waitCv;

    // Acoustic worker channel.
    std::mutex acousticJobMutex;
    AudioSceneSnapshot acousticJob;
    bool hasAcousticJob = false;
    std::string acousticJobQuality;
    double acousticJobMaxDistance = 100.0;
    double acousticJobSpeedOfSound = 343.0;
    double acousticJobMetersPerUnit = 1.0;
    std::condition_variable acousticJobCv;
    std::mutex responseMutex;
    AcousticResponse acousticResponse;
    std::atomic<bool> acousticBusy{false};
    std::atomic<std::uint64_t> acousticCycles{0};

    // Threads and device.
    std::thread acousticThread;
    std::thread serviceThread;
    std::atomic<bool> running{false};
    std::atomic<bool> available{false};
    std::atomic<bool> stopRequested{false};
    std::atomic<bool> paused{false};
    ALCdevice* device = nullptr;
    ALCcontext* context = nullptr;
    bool efx = false;
    int maxSends = 0;

    // Service-thread state.
    AudioSceneSnapshot currentScene;
    std::uint64_t currentEpoch = 0;
    std::vector<std::unique_ptr<Voice>> voices;
    std::vector<BusRuntime> buses;
    std::unordered_map<std::string, std::size_t> busIndex;
    std::vector<SendRoute> routes;
    std::vector<std::vector<std::size_t>> routesBySourceBus;
    std::vector<std::size_t> routesByExplicitSource;
    ALuint tailEffect = 0;
    ALuint tailSlot = 0;
    float tailSlotGain = -1.0f;
    float tailDecay = -1.0f;
    float tailDamping = -1.0f;
    float tailDiffusion = -1.0f;
    float tailHf = -1.0f;
    std::vector<float> chainGains;
    AcousticResponse activeResponse;
    bool warnedNoRecorder = false;
    std::unordered_set<std::string> warned;
    std::array<float, 3> lastListenerPosition = {0.0f, 0.0f, 0.0f};
    std::array<float, 3> listenerVelocity = {0.0f, 0.0f, 0.0f};
    bool hasPreviousListener = false;
    std::uint64_t listenerEpoch = 0;

    // Stats.
    mutable std::mutex statsMutex;
    AudioSystemStats stats;
    std::uint64_t acousticTriangles = 0;

    void warnOnce(const std::string& key, const std::string& message){
        if(warned.insert(key).second){
            std::fprintf(stderr, "[audio] %s\n", message.c_str());
        }
    }

    ControlState readControl() const{
        ControlState state;
        std::lock_guard<std::mutex> lock(controlMutex);
        state.masterVolume = masterVolume;
        state.muted = muted;
        state.quality = qualityOverride;
        return state;
    }

    float effectiveBusGain(std::size_t index) const{
        if(index >= buses.size() || buses[index].config == nullptr){
            return 1.0f;
        }
        return clampValue(static_cast<float>(buses[index].config->gain), 0.0f, 4.0f);
    }

    void computeChainGains(){
        chainGains.assign(buses.size(), 1.0f);
        std::vector<int> state(buses.size(), 0);
        const auto resolve = [&](auto&& selfResolve, std::size_t index) -> float {
            if(index >= buses.size()){
                return 1.0f;
            }
            if(state[index] == 2){
                return chainGains[index];
            }
            if(state[index] == 1){
                return 1.0f;
            }
            state[index] = 1;
            float parentGain = 1.0f;
            const int parent = buses[index].parent;
            if(parent >= 0){
                parentGain = selfResolve(selfResolve, static_cast<std::size_t>(parent));
            }
            const float result = effectiveBusGain(index) * parentGain;
            chainGains[index] = clampValue(result, 0.0f, 16.0f);
            state[index] = 2;
            return chainGains[index];
        };
        for(std::size_t index = 0; index < buses.size(); ++index){
            resolve(resolve, index);
        }
    }

    // OpenAL Soft scales both listener and source velocity terms by the
    // source's AL_DOPPLER_FACTOR. Pick the largest factor <= requested whose
    // predicted pitch shift stays inside the pipeline's configured maxShift.
    float limitedDopplerFactor(
        float requested,
        const std::array<float, 3>& directionToSource,
        const std::array<float, 3>& sourceVelocity
    ) const{
        if(!pipeline.doppler.enabled){
            return 0.0f;
        }
        requested = clampValue(requested, 0.0f, 2.0f);
        if(requested <= 0.0f){
            return 0.0f;
        }
        const double speed = pipeline.doppler.speedOfSound /
            std::max(pipeline.doppler.metersPerUnit, 1.0e-6);
        if(!(speed > 1.0)){
            return 0.0f;
        }
        const double listenerAlong =
            static_cast<double>(listenerVelocity[0]) * directionToSource[0] +
            static_cast<double>(listenerVelocity[1]) * directionToSource[1] +
            static_cast<double>(listenerVelocity[2]) * directionToSource[2];
        const double sourceAlong =
            static_cast<double>(sourceVelocity[0]) * directionToSource[0] +
            static_cast<double>(sourceVelocity[1]) * directionToSource[1] +
            static_cast<double>(sourceVelocity[2]) * directionToSource[2];
        const double denominator = speed + static_cast<double>(requested) * sourceAlong;
        if(!(denominator > 1.0e-3)){
            return 0.0f;
        }
        const double rawShift =
            (speed + static_cast<double>(requested) * listenerAlong) / denominator;
        const double limit = std::clamp(pipeline.doppler.maxShift, 0.0, 0.999);
        const double maximum = 1.0 + limit;
        const double minimum = 1.0 - limit;
        if(rawShift >= minimum && rawShift <= maximum){
            return requested;
        }
        const double target = rawShift > maximum ? maximum : minimum;
        const double solveDenominator = listenerAlong - target * sourceAlong;
        double factor = std::fabs(solveDenominator) > 1.0e-6
            ? speed * (target - 1.0) / solveDenominator
            : 0.0;
        if(!std::isfinite(factor) || factor < 0.0){
            factor = 0.0;
        }
        factor = std::min(factor, static_cast<double>(requested));
        return static_cast<float>(factor);
    }

    void clearAlError() const{
        while(alGetError() != AL_NO_ERROR){
        }
    }

    // ---- Clip decoding and transport helpers (service thread only) --------

    void closeDecoder(Voice& voice){
        if(voice.decoderOpen){
            ma_decoder_uninit(&voice.decoder);
            voice.decoderOpen = false;
        }
    }

    void detachBuffers(Voice& voice){
        if(voice.source == 0){
            voice.queue.clear();
            voice.freeSlotCount = 0;
            return;
        }
        alSourceStop(voice.source);
        ALint queued = 0;
        alGetSourcei(voice.source, AL_BUFFERS_QUEUED, &queued);
        for(ALint index = 0; index < queued; ++index){
            ALuint buffer = 0;
            alSourceUnqueueBuffers(voice.source, 1, &buffer);
        }
        clearAlError();
        voice.queue.clear();
        if(voice.buffersAllocated){
            for(int index = 0; index < kQueueDepth; ++index){
                voice.freeSlots[static_cast<std::size_t>(index)] = index;
            }
            voice.freeSlotCount = kQueueDepth;
        }else{
            voice.freeSlotCount = 0;
        }
    }

    bool ensureSource(Voice& voice){
        if(voice.source != 0){
            return true;
        }
        clearAlError();
        ALuint source = 0;
        alGenSources(1, &source);
        if(alGetError() != AL_NO_ERROR || source == 0){
            warnOnce("source-limit", "OpenAL could not create a source; voice skipped");
            clearAlError();
            return false;
        }
        std::array<ALuint, kQueueDepth> bufferNames{};
        alGenBuffers(kQueueDepth, bufferNames.data());
        if(alGetError() != AL_NO_ERROR){
            alDeleteSources(1, &source);
            clearAlError();
            warnOnce("buffer-limit", "OpenAL could not create streaming buffers; voice muted");
            return false;
        }
        voice.source = source;
        voice.buffers = bufferNames;
        voice.buffersAllocated = true;
        voice.freeSlotCount = kQueueDepth;
        for(int index = 0; index < kQueueDepth; ++index){
            voice.freeSlots[static_cast<std::size_t>(index)] = index;
        }
        alSourcef(voice.source, AL_GAIN, 0.0f);
        alSourcef(voice.source, AL_PITCH, 1.0f);
        alSourcei(voice.source, AL_LOOPING, AL_FALSE);
        alSourcei(voice.source, AL_SOURCE_RELATIVE, AL_FALSE);
        alSource3f(voice.source, AL_POSITION, 0.0f, 0.0f, 0.0f);
        alSource3f(voice.source, AL_VELOCITY, 0.0f, 0.0f, 0.0f);
        alSource3f(voice.source, AL_DIRECTION, 0.0f, 0.0f, -1.0f);
        alSourcef(voice.source, AL_CONE_INNER_ANGLE, 360.0f);
        alSourcef(voice.source, AL_CONE_OUTER_ANGLE, 360.0f);
        alSourcef(voice.source, AL_CONE_OUTER_GAIN, 1.0f);
        alSourcef(voice.source, AL_ROLLOFF_FACTOR, 0.0f);
        alSourcef(voice.source, AL_REFERENCE_DISTANCE, 1.0f);
        alSourcef(voice.source, AL_DOPPLER_FACTOR, 0.0f);
        if(efx && maxSends > 0){
            for(int index = 0; index < maxSends; ++index){
                alSource3i(
                    voice.source,
                    AL_AUXILIARY_SEND_FILTER,
                    AL_EFFECTSLOT_NULL,
                    index,
                    AL_FILTER_NULL
                );
            }
        }
        clearAlError();
        return true;
    }

    void releaseSource(Voice& voice){
        releaseTapVoices(voice);
        if(voice.source == 0){
            voice.awaitingStart = false;
            return;
        }
        alSourceStop(voice.source);
        alSourcei(voice.source, AL_BUFFER, 0);
        alDeleteSources(1, &voice.source);
        voice.source = 0;
        if(voice.buffersAllocated){
            alDeleteBuffers(kQueueDepth, voice.buffers.data());
            voice.buffers.fill(0);
            voice.buffersAllocated = false;
        }
        if(voice.occlusionFilter != 0){
            alDeleteFilters(1, &voice.occlusionFilter);
            voice.occlusionFilter = 0;
        }
        voice.queue.clear();
        voice.freeSlotCount = 0;
        voice.awaitingStart = false;
        clearAlError();
    }

    void releaseTapVoice(TapVoice& tap){
        if(tap.source != 0){
            alSourceStop(tap.source);
            alSourcei(tap.source, AL_BUFFER, 0);
            alDeleteSources(1, &tap.source);
            tap.source = 0;
        }
        if(tap.buffer != 0){
            alDeleteBuffers(1, &tap.buffer);
            tap.buffer = 0;
        }
    }

    void releaseTapVoices(Voice& voice){
        for(TapVoice& tap : voice.reflectionTaps){
            releaseTapVoice(tap);
        }
        voice.reflectionTaps.clear();
    }

    void applySendsToSource(
        ALuint source,
        int bus,
        bool enabled,
        bool includeTail,
        bool tailEnabled
    ){
        if(!efx || maxSends <= 0 || source == 0){
            return;
        }
        std::vector<std::pair<ALuint, ALuint>> sends;
        if(enabled){
            if(bus >= 0 &&
               static_cast<std::size_t>(bus) < routesBySourceBus.size()){
                for(const std::size_t routeIndex :
                    routesBySourceBus[static_cast<std::size_t>(bus)]){
                    if(routeIndex >= routes.size()){
                        continue;
                    }
                    const SendRoute& route = routes[routeIndex];
                    if(route.slot != 0){
                        sends.emplace_back(route.slot, route.filter);
                    }
                }
            }
            if(includeTail && tailEnabled && tailSlot != 0){
                sends.emplace_back(tailSlot, 0);
            }
        }
        if(static_cast<int>(sends.size()) > maxSends){
            sends.resize(static_cast<std::size_t>(maxSends));
        }
        for(int index = 0; index < maxSends; ++index){
            const ALuint slot = index < static_cast<int>(sends.size())
                ? sends[static_cast<std::size_t>(index)].first
                : AL_EFFECTSLOT_NULL;
            const ALuint sendFilter = index < static_cast<int>(sends.size())
                ? sends[static_cast<std::size_t>(index)].second
                : AL_FILTER_NULL;
            alSource3i(
                source,
                AL_AUXILIARY_SEND_FILTER,
                static_cast<ALint>(slot),
                index,
                static_cast<ALint>(sendFilter)
            );
        }
    }

    bool ensureFullPcm(Voice& voice){
        if(voice.fullPcmLoaded){
            return !voice.fullPcm.empty();
        }
        voice.fullPcmLoaded = true;
        if(voice.fullPcmUnavailable || voice.resolvedPath.empty()){
            return false;
        }
        if(voice.duration > kMaxReflectionClipSeconds){
            voice.fullPcmUnavailable = true;
            warnOnce(
                "reflection-clip-long:" + voice.requestedClip,
                "audio clip is longer than 15 seconds; early reflection tap "
                "sources are skipped for \"" + voice.requestedClip + "\""
            );
            return false;
        }
        ma_decoder_config config = ma_decoder_config_init(
            ma_format_s16,
            kChannels,
            kEngineSampleRate
        );
        ma_decoder decoder{};
        const std::string path = voice.resolvedPath.u8string();
        if(ma_decoder_init_file(path.c_str(), &config, &decoder) != MA_SUCCESS){
            voice.fullPcmUnavailable = true;
            return false;
        }
        const ma_uint64 maximumFrames =
            static_cast<ma_uint64>(kMaxReflectionClipSeconds * kEngineSampleRate);
        std::vector<int16_t> pcm;
        if(voice.totalFrames > 0){
            pcm.reserve(static_cast<std::size_t>(
                std::min(voice.totalFrames, maximumFrames) * kChannels));
        }
        std::vector<int16_t> chunk(static_cast<std::size_t>(kChunkFrames) * kChannels);
        while(true){
            ma_uint64 framesRead = 0;
            const ma_result result = ma_decoder_read_pcm_frames(
                &decoder,
                chunk.data(),
                kChunkFrames,
                &framesRead
            );
            if(framesRead > 0){
                pcm.insert(
                    pcm.end(),
                    chunk.begin(),
                    chunk.begin() + static_cast<std::ptrdiff_t>(framesRead * kChannels)
                );
            }
            if(result != MA_SUCCESS || framesRead == 0){
                break;
            }
            if(pcm.size() / kChannels >= maximumFrames){
                pcm.clear();
                break;
            }
        }
        ma_decoder_uninit(&decoder);
        if(pcm.empty()){
            voice.fullPcmUnavailable = true;
            return false;
        }
        voice.fullPcm = std::move(pcm);
        voice.fullPcmFrames = voice.fullPcm.size() / kChannels;
        return true;
    }

    void resyncTapVoice(
        Voice& voice,
        TapVoice& tap,
        double primaryTime,
        ALint primaryState
    ){
        if(tap.source == 0){
            return;
        }
        alSourceStop(tap.source);
        tap.pendingStart = 0.0;
        tap.phase = TapVoice::Phase::Idle;
        tap.syncedSerial = voice.transportSerial;
        const double duration = voice.duration;
        if(duration <= 0.0 ||
           (primaryState != AL_PLAYING && primaryState != AL_PAUSED)){
            return;
        }
        if(voice.desc.loop){
            double offset = std::fmod(primaryTime - tap.delaySeconds, duration);
            if(offset < 0.0){
                offset += duration;
            }
            alSourcef(tap.source, AL_SEC_OFFSET, static_cast<ALfloat>(offset));
            alSourcePlay(tap.source);
            if(primaryState == AL_PAUSED){
                alSourcePause(tap.source);
                tap.phase = TapVoice::Phase::Paused;
            }else{
                tap.phase = TapVoice::Phase::Playing;
            }
            return;
        }
        const double contentTime = primaryTime - tap.delaySeconds;
        if(contentTime >= duration - 0.001){
            tap.phase = TapVoice::Phase::Finished;
        }else if(contentTime < 0.0){
            tap.pendingStart = -contentTime;
            tap.phase = TapVoice::Phase::Waiting;
            alSourcef(tap.source, AL_SEC_OFFSET, 0.0f);
        }else{
            alSourcef(tap.source, AL_SEC_OFFSET, static_cast<ALfloat>(contentTime));
            alSourcePlay(tap.source);
            if(primaryState == AL_PAUSED){
                alSourcePause(tap.source);
                tap.phase = TapVoice::Phase::Paused;
            }else{
                tap.phase = TapVoice::Phase::Playing;
            }
        }
    }

    void updateTapVoices(
        Voice& voice,
        int bus,
        float baseLevel,
        bool culled,
        bool listenerValid,
        bool tailEnabled,
        double elapsedWall,
        const std::string& quality
    ){
        const bool mediumQuality = quality == "medium" || quality == "high";
        const AcousticEmitterResponse* response = nullptr;
        if(voice.spatial && mediumQuality && voice.desc.reflections &&
           voice.decoderOpen){
            const auto it = activeResponse.emitters.find(voice.owner);
            if(it != activeResponse.emitters.end() && !it->second.taps.empty()){
                response = &it->second;
            }
        }
        if(response == nullptr || !ensureFullPcm(voice)){
            releaseTapVoices(voice);
            return;
        }
        const std::vector<AcousticTap>& taps = response->taps;
        const std::size_t desired = std::min(
            taps.size(),
            static_cast<std::size_t>(kMaxReflectionVoices)
        );
        while(voice.reflectionTaps.size() > desired){
            releaseTapVoice(voice.reflectionTaps.back());
            voice.reflectionTaps.pop_back();
        }
        while(voice.reflectionTaps.size() < desired){
            TapVoice tap;
            alGenSources(1, &tap.source);
            if(alGetError() != AL_NO_ERROR || tap.source == 0){
                clearAlError();
                warnOnce("reflection-voice-limit",
                         "OpenAL could not create an early reflection tap source");
                break;
            }
            alGenBuffers(1, &tap.buffer);
            if(alGetError() != AL_NO_ERROR || tap.buffer == 0){
                alDeleteSources(1, &tap.source);
                tap.source = 0;
                clearAlError();
                break;
            }
            alBufferData(
                tap.buffer,
                AL_FORMAT_STEREO16,
                voice.fullPcm.data(),
                static_cast<ALsizei>(voice.fullPcm.size() * sizeof(int16_t)),
                kEngineSampleRate
            );
            if(alGetError() != AL_NO_ERROR){
                releaseTapVoice(tap);
                clearAlError();
                break;
            }
            alSourcei(tap.source, AL_BUFFER, static_cast<ALint>(tap.buffer));
            alSourcei(tap.source, AL_LOOPING, voice.desc.loop ? AL_TRUE : AL_FALSE);
            alSourcei(tap.source, AL_SOURCE_RELATIVE, AL_FALSE);
            alSourcef(tap.source, AL_GAIN, 0.0f);
            alSourcef(tap.source, AL_PITCH, clampValue(voice.desc.pitch, 0.01f, 16.0f));
            alSource3f(tap.source, AL_VELOCITY, 0.0f, 0.0f, 0.0f);
            alSourcef(tap.source, AL_ROLLOFF_FACTOR, 0.0f);
            alSourcef(tap.source, AL_CONE_INNER_ANGLE, 360.0f);
            alSourcef(tap.source, AL_CONE_OUTER_ANGLE, 360.0f);
            alSourcef(tap.source, AL_CONE_OUTER_GAIN, 1.0f);
            tap.loopApplied = voice.desc.loop;
            tap.delaySeconds = taps[voice.reflectionTaps.size()].delaySeconds;
            tap.syncedSerial = std::numeric_limits<std::uint64_t>::max();
            voice.reflectionTaps.push_back(tap);
        }
        if(voice.reflectionTaps.empty()){
            return;
        }

        ALint primaryState = AL_STOPPED;
        alGetSourcei(voice.source, AL_SOURCE_STATE, &primaryState);
        const double primaryTime = currentVoiceTime(voice);
        const std::array<float, 3>& listenerPosition = currentScene.listener.position;
        const float placementDistance = std::max(
            1.0f,
            vecDistance(voice.desc.position, listenerPosition)
        );
        const float fadeAlpha = smoothAlpha(elapsedWall, 0.015);
        for(std::size_t index = 0; index < voice.reflectionTaps.size(); ++index){
            TapVoice& tap = voice.reflectionTaps[index];
            const AcousticTap& tapData = taps[index];
            if(tap.source == 0){
                continue;
            }
            if(tap.loopApplied != voice.desc.loop){
                tap.loopApplied = voice.desc.loop;
                alSourcei(tap.source, AL_LOOPING, tap.loopApplied ? AL_TRUE : AL_FALSE);
                tap.syncedSerial = std::numeric_limits<std::uint64_t>::max();
            }
            if(std::fabs(tapData.delaySeconds - tap.delaySeconds) > 0.03){
                tap.delaySeconds = tapData.delaySeconds;
                tap.syncedSerial = std::numeric_limits<std::uint64_t>::max();
            }
            tap.direction = tapData.direction;
            alSource3f(
                tap.source,
                AL_POSITION,
                listenerPosition[0] + tap.direction[0] * placementDistance,
                listenerPosition[1] + tap.direction[1] * placementDistance,
                listenerPosition[2] + tap.direction[2] * placementDistance
            );
            alSource3f(
                tap.source,
                AL_DIRECTION,
                -tap.direction[0],
                -tap.direction[1],
                -tap.direction[2]
            );
            alSourcef(tap.source, AL_PITCH, clampValue(voice.desc.pitch, 0.01f, 16.0f));
            float tapDopplerFactor = 0.0f;
            if(listenerValid && pipeline.doppler.enabled){
                const std::array<float, 3> zeroVelocity = {0.0f, 0.0f, 0.0f};
                tapDopplerFactor = limitedDopplerFactor(
                    clampValue(voice.desc.doppler, 0.0f, 2.0f),
                    tap.direction,
                    zeroVelocity
                );
            }
            alSourcef(tap.source, AL_DOPPLER_FACTOR, tapDopplerFactor);
            const float target = (culled || !listenerValid)
                ? 0.0f
                : clampValue(
                    std::max(baseLevel, 0.0f) * tapData.gain,
                    0.0f,
                    16.0f
                );
            tap.gainTarget = target;
            tap.smoothGain += (target - tap.smoothGain) * fadeAlpha;
            if(std::fabs(target - tap.smoothGain) < 1.0e-4f){
                tap.smoothGain = target;
            }
            alSourcef(tap.source, AL_GAIN, clampValue(tap.smoothGain, 0.0f, 16.0f));
            applySendsToSource(
                tap.source,
                bus,
                !culled && listenerValid,
                tailEnabled,
                tailEnabled
            );

            if(tap.syncedSerial != voice.transportSerial){
                resyncTapVoice(voice, tap, primaryTime, primaryState);
                continue;
            }
            if(primaryState == AL_PLAYING){
                if(tap.phase == TapVoice::Phase::Waiting){
                    tap.pendingStart -= elapsedWall;
                    if(tap.pendingStart <= 0.0){
                        tap.pendingStart = 0.0;
                        alSourcePlay(tap.source);
                        tap.phase = TapVoice::Phase::Playing;
                    }
                }else if(tap.phase == TapVoice::Phase::Paused){
                    alSourcePlay(tap.source);
                    tap.phase = TapVoice::Phase::Playing;
                }else if(tap.phase == TapVoice::Phase::Playing){
                    ALint tapState = AL_STOPPED;
                    alGetSourcei(tap.source, AL_SOURCE_STATE, &tapState);
                    if(tapState == AL_STOPPED){
                        if(tap.loopApplied){
                            alSourcePlay(tap.source);
                        }else{
                            tap.phase = TapVoice::Phase::Finished;
                        }
                    }else if(tapState == AL_PAUSED){
                        alSourcePlay(tap.source);
                    }
                }
            }else if(primaryState == AL_PAUSED){
                if(tap.phase == TapVoice::Phase::Playing){
                    ALint tapState = AL_STOPPED;
                    alGetSourcei(tap.source, AL_SOURCE_STATE, &tapState);
                    if(tapState == AL_PLAYING){
                        alSourcePause(tap.source);
                        tap.phase = TapVoice::Phase::Paused;
                    }
                }
            }else{
                ALint tapState = AL_STOPPED;
                alGetSourcei(tap.source, AL_SOURCE_STATE, &tapState);
                if(tapState == AL_PLAYING || tapState == AL_PAUSED){
                    alSourceStop(tap.source);
                }
            }
        }
        clearAlError();
    }

    bool seekDecoder(Voice& voice, std::uint64_t frame){
        if(!voice.decoderOpen){
            return false;
        }
        if(ma_decoder_seek_to_pcm_frame(&voice.decoder, frame) == MA_SUCCESS){
            return true;
        }
        // Some codecs only allow rewinding reliably after a fresh decoder.
        closeDecoder(voice);
        if(voice.resolvedPath.empty()){
            return false;
        }
        ma_decoder_config config = ma_decoder_config_init(
            ma_format_s16,
            kChannels,
            kEngineSampleRate
        );
        const std::string utf8Path = voice.resolvedPath.u8string();
        if(ma_decoder_init_file(utf8Path.c_str(), &config, &voice.decoder) != MA_SUCCESS){
            voice.decoderAtEnd = true;
            return false;
        }
        voice.decoderOpen = true;
        if(ma_decoder_seek_to_pcm_frame(&voice.decoder, frame) == MA_SUCCESS){
            return true;
        }
        voice.decoderAtEnd = true;
        return false;
    }

    // Builds the per-voice software graph processor whenever the authored
    // graph path set changes. OpenAL only receives the mixed stereo result.
    void refreshVoiceGraph(Voice& voice){
        std::string signature;
        for(const AudioGraphPath& path : voice.desc.graphPaths){
            signature += "path;";
            signature += std::to_string(path.outputChannel);
            signature += ";";
            for(const AudioEffectConfig& effect : path.effects){
                signature += effect.type;
                signature += ";";
                for(const auto& parameter : effect.params){
                    signature += parameter.first;
                    signature += "=";
                    signature += std::to_string(parameter.second);
                    signature += ";";
                }
                signature += "curve;";
                for(const AudioEqPoint& point : effect.curve){
                    signature += std::to_string(point.frequency);
                    signature += ",";
                    signature += std::to_string(point.gainDb);
                    signature += ";";
                }
            }
        }
        if(signature == voice.graphSignature){
            return;
        }
        voice.graphSignature = std::move(signature);
        voice.graphMixer.configure(voice.desc.graphPaths);
    }

    bool fillQueue(Voice& voice){
        if(!voice.decoderOpen || voice.source == 0){
            return false;
        }
        if(!voice.desc.spatial){
            refreshVoiceGraph(voice);
        }
        int guard = 0;
        while(static_cast<int>(voice.queue.size()) < kQueueDepth && voice.freeSlotCount > 0){
            if(voice.decoderAtEnd){
                if(voice.desc.loop && voice.totalFrames > 0){
                    if(!seekDecoder(voice, 0)){
                        voice.decoderAtEnd = true;
                        break;
                    }
                    voice.decoderAtEnd = false;
                }else{
                    break;
                }
            }
            const int slot = voice.freeSlots[static_cast<std::size_t>(voice.freeSlotCount - 1)];
            ma_uint64 framesRead = 0;
            const ma_result result = ma_decoder_read_pcm_frames(
                &voice.decoder,
                voice.scratch.data(),
                kChunkFrames,
                &framesRead
            );
            if(result != MA_SUCCESS || framesRead == 0){
                voice.decoderAtEnd = true;
                if(voice.desc.loop && voice.totalFrames > 0 && guard < 2){
                    ++guard;
                    if(seekDecoder(voice, 0)){
                        voice.decoderAtEnd = false;
                        continue;
                    }
                }
                break;
            }
            if(!voice.desc.spatial){
                voice.graphMixer.process(voice.scratch.data(), framesRead);
                const float pan = clampValue(voice.desc.pan, -1.0f, 1.0f);
                if(pan != 0.0f){
                    const double leftGain = pan > 0.0f ? 1.0 - pan : 1.0;
                    const double rightGain = pan < 0.0f ? 1.0 + pan : 1.0;
                    for(ma_uint64 frame = 0; frame < framesRead; ++frame){
                        voice.scratch[frame * 2] = static_cast<int16_t>(
                            std::lrint(voice.scratch[frame * 2] * leftGain)
                        );
                        voice.scratch[frame * 2 + 1] = static_cast<int16_t>(
                            std::lrint(voice.scratch[frame * 2 + 1] * rightGain)
                        );
                    }
                }
            }
            ALuint buffer = voice.buffers[static_cast<std::size_t>(slot)];
            alBufferData(
                buffer,
                AL_FORMAT_STEREO16,
                voice.scratch.data(),
                static_cast<ALsizei>(framesRead * kChannels * sizeof(int16_t)),
                kEngineSampleRate
            );
            alSourceQueueBuffers(voice.source, 1, &buffer);
            if(alGetError() != AL_NO_ERROR){
                clearAlError();
                break;
            }
            voice.queue.push_back(QueueEntry{slot, framesRead});
            --voice.freeSlotCount;
            if(voice.totalFrames == 0 && framesRead > 0){
                voice.totalFrames = framesRead;
                voice.duration = static_cast<double>(framesRead) / kEngineSampleRate;
            }
        }
        clearAlError();
        return !voice.queue.empty();
    }

    void resetQueueToFrame(Voice& voice, std::uint64_t frame){
        if(!voice.decoderOpen || voice.source == 0){
            return;
        }
        ++voice.transportSerial;
        alSourceStop(voice.source);
        detachBuffers(voice);
        std::uint64_t target = frame;
        if(voice.totalFrames > 0 && target > voice.totalFrames){
            target = voice.totalFrames;
        }
        if(!seekDecoder(voice, target)){
            target = 0;
            if(!seekDecoder(voice, 0)){
                voice.decoderAtEnd = true;
                return;
            }
        }
        voice.seekBaseFrames = target;
        voice.processedFrames = 0;
        voice.decoderAtEnd = false;
        voice.finished = false;
        voice.prepared = false;
        voice.awaitingStart = false;
        if(fillQueue(voice)){
            voice.prepared = true;
            voice.awaitingStart = true;
        }
    }

    bool openClip(Voice& voice, const std::string& relativeClip){
        closeDecoder(voice);
        if(voice.source != 0){
            releaseSource(voice);
        }
        voice.clipFailed = false;
        voice.decoderAtEnd = false;
        voice.totalFrames = 0;
        voice.duration = 0.0;
        voice.prepared = false;
        voice.finished = false;
        voice.awaitingStart = false;
        voice.fullPcm.clear();
        voice.fullPcmFrames = 0;
        voice.fullPcmLoaded = false;
        voice.fullPcmUnavailable = false;

        if(relativeClip.empty()){
            voice.clipFailed = false;
            return false;
        }
        if(!safeRelativePath(relativeClip, voice.resolvedRelativePath)){
            voice.clipFailed = true;
            warnOnce("clip-path:" + relativeClip,
                     "audio clip path escapes Assets/Audio: " + relativeClip);
            return false;
        }
        std::filesystem::path resolved;
        const std::filesystem::path inAudio = assetRoot / "Audio" / voice.resolvedRelativePath;
        const std::filesystem::path direct = assetRoot / voice.resolvedRelativePath;
        if(isRegularFile(inAudio)){
            resolved = inAudio;
        }else if(isRegularFile(direct)){
            resolved = direct;
        }else{
            voice.clipFailed = true;
            warnOnce("clip-missing:" + relativeClip,
                     "audio clip not found: " + relativeClip);
            return false;
        }
        voice.resolvedPath = resolved;
        ma_decoder_config config = ma_decoder_config_init(
            ma_format_s16,
            kChannels,
            kEngineSampleRate
        );
        const std::string utf8Path = resolved.u8string();
        if(ma_decoder_init_file(utf8Path.c_str(), &config, &voice.decoder) != MA_SUCCESS){
            voice.clipFailed = true;
            warnOnce("clip-decode:" + relativeClip,
                     "audio clip could not be decoded: " + relativeClip);
            return false;
        }
        voice.decoderOpen = true;
        ma_uint64 length = 0;
        if(ma_decoder_get_length_in_pcm_frames(&voice.decoder, &length) == MA_SUCCESS){
            voice.totalFrames = length;
        }
        voice.duration = static_cast<double>(voice.totalFrames) / kEngineSampleRate;
        if(!ensureSource(voice)){
            closeDecoder(voice);
            voice.clipFailed = true;
            return false;
        }
        voice.scratch.resize(static_cast<std::size_t>(kChunkFrames) * kChannels);
        voice.velocity = {0.0f, 0.0f, 0.0f};
        voice.hasPreviousPosition = false;
        voice.hasOcclusionSample = false;
        return true;
    }

    void reloadClip(Voice& voice, const std::string& relativeClip, bool startIfPossible){
        const bool wasPrepared = voice.prepared;
        (void)wasPrepared;
        voice.requestedClip = relativeClip;
        voice.clipInitialized = true;
        const bool opened = openClip(voice, relativeClip);
        voice.intentPlay = false;
        voice.pausedByUser = false;
        voice.finished = false;
        if(!opened){
            return;
        }
        resetQueueToFrame(voice, 0);
        if(startIfPossible && !voice.queue.empty()){
            voice.intentPlay = true;
        }
    }

    void unloadClip(Voice& voice){
        closeDecoder(voice);
        releaseSource(voice);
        voice.requestedClip.clear();
        voice.clipInitialized = true;
        voice.clipFailed = false;
        voice.decoderAtEnd = false;
        voice.totalFrames = 0;
        voice.duration = 0.0;
        voice.prepared = false;
        voice.intentPlay = false;
        voice.pausedByUser = false;
        voice.finished = false;
        voice.seekBaseFrames = 0;
        voice.processedFrames = 0;
        voice.awaitingStart = false;
    }

    // ---- Pipeline compilation (service thread) ----------------------------

    void destroyPipelineResources(){
        for(SendRoute& route : routes){
            if(route.slot != 0){
                alAuxiliaryEffectSloti(route.slot, AL_EFFECTSLOT_EFFECT, AL_EFFECT_NULL);
                alDeleteAuxiliaryEffectSlots(1, &route.slot);
                route.slot = 0;
            }
            if(route.effect != 0){
                alDeleteEffects(1, &route.effect);
                route.effect = 0;
            }
        }
        routes.clear();
        routesBySourceBus.clear();
        for(BusRuntime& bus : buses){
            if(bus.filterId != 0){
                alDeleteFilters(1, &bus.filterId);
                bus.filterId = 0;
            }
        }
        if(tailSlot != 0){
            alAuxiliaryEffectSloti(tailSlot, AL_EFFECTSLOT_EFFECT, AL_EFFECT_NULL);
            alDeleteAuxiliaryEffectSlots(1, &tailSlot);
            tailSlot = 0;
        }
        if(tailEffect != 0){
            alDeleteEffects(1, &tailEffect);
            tailEffect = 0;
        }
        clearAlError();
    }

    ALuint createEffectSlot(ALuint& effect, const AudioEffectConfig& config, ALuint* filterOut = nullptr){
        (void)filterOut;
        effect = 0;
        ALuint slot = 0;
        alGenEffects(1, &effect);
        if(alGetError() != AL_NO_ERROR || effect == 0){
            clearAlError();
            return 0;
        }
        alEffecti(effect, AL_EFFECT_TYPE, AL_EFFECT_NULL);
        while(alGetError() != AL_NO_ERROR){
        }
        (void)config;
        alGenAuxiliaryEffectSlots(1, &slot);
        if(alGetError() != AL_NO_ERROR || slot == 0){
            if(slot != 0){
                alDeleteAuxiliaryEffectSlots(1, &slot);
            }
            alDeleteEffects(1, &effect);
            effect = 0;
            clearAlError();
            return 0;
        }
        return slot;
    }

    void compilePipeline(){
        destroyPipelineResources();
        buses.clear();
        busIndex.clear();
        routesBySourceBus.assign(runtimeBuses.size(), {});
        chainGains.assign(runtimeBuses.size(), 1.0f);
        if(context == nullptr){
            return;
        }

        buses.resize(runtimeBuses.size());
        for(std::size_t index = 0; index < runtimeBuses.size(); ++index){
            BusRuntime& runtime = buses[index];
            runtime.config = &runtimeBuses[index];
            runtime.hasFilter = false;
            runtime.hasEffect = false;
            runtime.filterId = 0;
            runtime.wet = 1.0f;
            busIndex[runtimeBuses[index].name] = index;
            for(const AudioEffectConfig& effect : runtimeBuses[index].effects){
                // Equalizer is an insert effect and runs on decoded PCM.
                if(lowerCopy(effect.type) == "equalizer"){
                    continue;
                }
                if(isFilterEffect(effect.type)){
                    runtime.hasFilter = true;
                    runtime.filterConfig = effect;
                }else{
                    runtime.hasEffect = true;
                    runtime.effectConfig = effect;
                }
            }
        }
        for(std::size_t index = 0; index < buses.size(); ++index){
            buses[index].parent = buses[index].config->parent == "Master"
                ? -1
                : (busIndex.count(buses[index].config->parent) != 0
                    ? static_cast<int>(busIndex[buses[index].config->parent])
                    : -1);
        }
        if(!efx){
            return;
        }

        // Shared filters per bus (used as source direct filters and send
        // filters).
        for(BusRuntime& bus : buses){
            if(bus.hasFilter){
                ALuint filter = 0;
                alGenFilters(1, &filter);
                if(alGetError() == AL_NO_ERROR && filter != 0){
                    if(applyFilterConfig(filter, bus.filterConfig, efx)){
                        bus.filterId = filter;
                    }else{
                        alDeleteFilters(1, &filter);
                    }
                }
                clearAlError();
            }
        }
        // Nearest filter along each bus route is the source direct filter.
        for(std::size_t index = 0; index < buses.size(); ++index){
            int current = static_cast<int>(index);
            ALuint filterId = 0;
            std::unordered_set<int> seen;
            while(current >= 0 && seen.insert(current).second){
                if(buses[current].hasFilter && buses[current].filterId != 0){
                    filterId = buses[current].filterId;
                    break;
                }
                current = buses[current].parent;
            }
            buses[index].directFilterId = filterId;
        }

        // Bus effect slots and routes.
        const int sendLimit = efx ? std::max(maxSends, 0) : 0;
        for(std::size_t sourceIndex = 0; sourceIndex < buses.size(); ++sourceIndex){
            const AudioBusConfig& sourceBus = *buses[sourceIndex].config;
            std::vector<std::size_t> routeIndices;
            int createdForBus = 0;
            const auto addRoute = [&](int targetIndex, float inputGain, bool includeTargetChain,
                                      bool ancestor) -> bool {
                if(targetIndex < 0 || static_cast<std::size_t>(targetIndex) >= buses.size()){
                    return false;
                }
                BusRuntime& target = buses[static_cast<std::size_t>(targetIndex)];
                if(!target.hasEffect){
                    return false;
                }
                if(createdForBus >= sendLimit){
                    warnOnce(
                        "send-limit:" + sourceBus.name,
                        "bus \"" + sourceBus.name + "\" exceeds AL_MAX_AUXILIARY_SENDS; extra sends are dropped"
                    );
                    return false;
                }
                SendRoute route;
                route.sourceBus = static_cast<int>(sourceIndex);
                route.targetBus = targetIndex;
                route.inputGain = inputGain;
                route.includeTargetChain = includeTargetChain;
                route.filter = includeTargetChain ? target.filterId : 0;
                route.slot = createEffectSlot(route.effect, target.effectConfig);
                if(route.slot == 0 || route.effect == 0){
                    return false;
                }
                if(!ancestor){
                    // The same effect configuration is used on every route;
                    // reapply after the type was reset by createEffectSlot.
                }
                const float wet = applyEffectConfig(route.effect, target.effectConfig);
                route.wet = wet;
                if(alGetError() != AL_NO_ERROR){
                    clearAlError();
                }
                alAuxiliaryEffectSloti(route.slot, AL_EFFECTSLOT_EFFECT, static_cast<ALint>(route.effect));
                if(alGetError() != AL_NO_ERROR){
                    alDeleteAuxiliaryEffectSlots(1, &route.slot);
                    alDeleteEffects(1, &route.effect);
                    clearAlError();
                    return false;
                }
                route.lastSlotGain = -1.0f;
                const std::size_t routeIndex = routes.size();
                routes.push_back(route);
                routeIndices.push_back(routeIndex);
                ++createdForBus;
                return true;
            };

            // Ancestor effects (including this bus's own effect) receive the
            // source output; their target-chain gain is already part of the
            // source's dry gain, so only the wet gain is applied again.
            int current = static_cast<int>(sourceIndex);
            std::unordered_set<int> seen;
            while(current >= 0 && seen.insert(current).second){
                if(buses[static_cast<std::size_t>(current)].hasEffect){
                    addRoute(current, 1.0f, false, true);
                }
                current = buses[static_cast<std::size_t>(current)].parent;
            }
            // Explicit sends.
            for(const AudioSendConfig& send : sourceBus.sends){
                const auto targetIt = busIndex.find(send.bus);
                if(targetIt == busIndex.end() || targetIt->second >= buses.size()){
                    warnOnce(
                        "send-missing:" + sourceBus.name + "->" + send.bus,
                        "audio send target bus \"" + send.bus + "\" does not exist; send skipped"
                    );
                    continue;
                }
                if(!buses[targetIt->second].hasEffect){
                    warnOnce(
                        "send-no-effect:" + sourceBus.name + "->" + send.bus,
                        "bus \"" + send.bus + "\" has no EFX effect; send from \"" +
                        sourceBus.name + "\" skipped"
                    );
                    continue;
                }
                addRoute(static_cast<int>(targetIt->second),
                         clampValue(static_cast<float>(send.gain), 0.0f, 4.0f),
                         true, false);
            }
            routesBySourceBus[sourceIndex] = std::move(routeIndices);
        }
        clearAlError();
    }

    bool ensureTailSlot(){
        if(!efx){
            return false;
        }
        if(tailSlot != 0 && tailEffect != 0){
            return true;
        }
        alGenEffects(1, &tailEffect);
        if(alGetError() != AL_NO_ERROR || tailEffect == 0){
            tailEffect = 0;
            clearAlError();
            return false;
        }
        alEffecti(tailEffect, AL_EFFECT_TYPE, AL_EFFECT_EAXREVERB);
        alGenAuxiliaryEffectSlots(1, &tailSlot);
        if(alGetError() != AL_NO_ERROR || tailSlot == 0){
            if(tailSlot != 0){
                alDeleteAuxiliaryEffectSlots(1, &tailSlot);
            }
            tailSlot = 0;
            alDeleteEffects(1, &tailEffect);
            tailEffect = 0;
            clearAlError();
            return false;
        }
        alAuxiliaryEffectSloti(tailSlot, AL_EFFECTSLOT_EFFECT, static_cast<ALint>(tailEffect));
        clearAlError();
        tailSlotGain = -1.0f;
        tailDecay = -1.0f;
        tailDamping = -1.0f;
        tailDiffusion = -1.0f;
        tailHf = -1.0f;
        return true;
    }

    void updateTailSlot(const AcousticTailResponse& tail, float master, bool muted, bool enabled){
        if(!efx){
            return;
        }
        if(!enabled){
            if(tailSlot != 0 && tailSlotGain != 0.0f){
                alAuxiliaryEffectSlotf(tailSlot, AL_EFFECTSLOT_GAIN, 0.0f);
                tailSlotGain = 0.0f;
            }
            return;
        }
        if(!tail.valid){
            if(tailSlot != 0 && tailSlotGain != 0.0f){
                alAuxiliaryEffectSlotf(tailSlot, AL_EFFECTSLOT_GAIN, 0.0f);
                tailSlotGain = 0.0f;
            }
            return;
        }
        if(!ensureTailSlot()){
            return;
        }
        const float decay = clampValue(tail.decaySeconds, 0.2f, 10.0f);
        const float damping = clampValue(tail.damping, 0.0f, 1.0f);
        const float diffusion = clampValue(tail.diffusion, 0.0f, 1.0f);
        const float hf = clampValue(tail.hfGain, 0.05f, 1.0f);
        if(std::fabs(decay - tailDecay) > 0.01f){
            alEffectf(tailEffect, AL_EAXREVERB_DECAY_TIME, decay);
            tailDecay = decay;
        }
        if(std::fabs(damping - tailDamping) > 0.01f){
            alEffectf(tailEffect, AL_EAXREVERB_DECAY_HFRATIO,
                      clampValue(1.0f - 0.6f * damping, 0.2f, 1.0f));
            alEffectf(tailEffect, AL_EAXREVERB_GAINHF, hf);
            tailDamping = damping;
        }
        if(std::fabs(diffusion - tailDiffusion) > 0.01f){
            alEffectf(tailEffect, AL_EAXREVERB_DENSITY,
                      clampValue(0.3f + 0.7f * diffusion, 0.0f, 1.0f));
            alEffectf(tailEffect, AL_EAXREVERB_DIFFUSION, diffusion);
            tailDiffusion = diffusion;
        }
        if(std::fabs(hf - tailHf) > 0.01f){
            alEffectf(tailEffect, AL_EAXREVERB_GAINHF, hf);
            tailHf = hf;
        }
        const float masterGain = muted ? 0.0f : clampValue(master, 0.0f, 1.0f);
        const float gain = clampValue(tail.gain, 0.0f, 1.0f) * masterGain;
        if(std::fabs(gain - tailSlotGain) > 0.001f){
            alAuxiliaryEffectSlotf(tailSlot, AL_EFFECTSLOT_GAIN, gain);
            tailSlotGain = gain;
        }
        clearAlError();
    }

    // ---- Acoustic worker ---------------------------------------------------

    void acousticMain(){
        while(true){
            AudioSceneSnapshot job;
            std::string quality;
            double maxDistance = 100.0;
            double speedOfSound = 343.0;
            double metersPerUnit = 1.0;
            {
                std::unique_lock<std::mutex> lock(acousticJobMutex);
                acousticJobCv.wait(lock, [&]{
                    return stopRequested.load(std::memory_order_acquire) || hasAcousticJob;
                });
                if(stopRequested.load(std::memory_order_acquire)){
                    break;
                }
                job = std::move(acousticJob);
                quality = acousticJobQuality;
                maxDistance = acousticJobMaxDistance;
                speedOfSound = acousticJobSpeedOfSound;
                metersPerUnit = acousticJobMetersPerUnit;
                hasAcousticJob = false;
            }
            acousticBusy.store(true, std::memory_order_release);
            const std::uint64_t cycle = acousticCycles.fetch_add(1, std::memory_order_relaxed);
            AcousticTracer tracer;
            AcousticResponse result = tracer.compute(
                job,
                quality,
                maxDistance,
                speedOfSound,
                metersPerUnit,
                cycle
            );
            {
                std::lock_guard<std::mutex> lock(responseMutex);
                acousticResponse = std::move(result);
            }
            acousticBusy.store(false, std::memory_order_release);
        }
    }

    void postAcousticJob(const ControlState& control){
        if(control.quality == "off"){
            return;
        }
        bool needsAcoustics = false;
        for(const AudioSourceDesc& source : currentScene.sources){
            if(source.spatial && (source.occlusion || source.reflections) &&
               !source.clip.empty()){
                needsAcoustics = true;
                break;
            }
        }
        if(!needsAcoustics){
            return;
        }
        std::lock_guard<std::mutex> lock(acousticJobMutex);
        acousticJob = currentScene;
        acousticJobQuality = control.quality;
        acousticJobMaxDistance = pipeline.acoustics.maxDistance;
        acousticJobSpeedOfSound = pipeline.doppler.speedOfSound;
        acousticJobMetersPerUnit = pipeline.doppler.metersPerUnit;
        hasAcousticJob = true;
        acousticJobCv.notify_one();
    }

    // ---- Voice discovery / command handling --------------------------------

    Voice* findVoice(const void* owner) const{
        for(const std::unique_ptr<Voice>& voice : voices){
            if(voice->owner == owner){
                return voice.get();
            }
        }
        return nullptr;
    }

    void removeVoice(std::size_t index){
        Voice& voice = *voices[index];
        closeDecoder(voice);
        releaseSource(voice);
        if(engineg::audio_detail::AudioSourceRuntime* runtime = runtimePtr(voice)){
            runtime->setRuntime(false, false, false, 0.0, 0.0);
        }
        voices.erase(voices.begin() + static_cast<std::ptrdiff_t>(index));
    }

    engineg::audio_detail::AudioSourceRuntime* runtimePtr(const Voice& voice) const{
        if(voice.owner == nullptr){
            return nullptr;
        }
        return &AudioSystem::runtimeFor(voice.owner, voice.spatial);
    }

    Voice& createVoice(const AudioSourceDesc& desc){
        auto voice = std::make_unique<Voice>();
        voice->owner = desc.owner;
        voice->object = desc.object;
        voice->spatial = desc.spatial;
        voice->desc = desc;
        voice->scratch.resize(static_cast<std::size_t>(kChunkFrames) * kChannels);
        Voice& reference = *voice;
        voices.push_back(std::move(voice));
        return reference;
    }

    void applyDescriptorClip(Voice& voice, const AudioSourceDesc& desc){
        if(!voice.clipInitialized || desc.clip != voice.requestedClip){
            const bool wasIntent = voice.intentPlay;
            const bool startIf = desc.autoplay || wasIntent;
            reloadClip(voice, desc.clip, startIf);
        }
    }

    void applyCommands(Voice& voice, const std::vector<Command>& commands){
        for(const Command& command : commands){
            ++voice.transportSerial;
            switch(command.type){
                case CommandType::Play: {
                    if(!voice.decoderOpen || voice.queue.empty()){
                        if(voice.decoderAtEnd || voice.finished){
                            resetQueueToFrame(voice, 0);
                        }
                    }
                    if(voice.decoderOpen && !voice.queue.empty()){
                        if(voice.finished){
                            resetQueueToFrame(voice, 0);
                        }
                        voice.finished = false;
                        voice.pausedByUser = false;
                        voice.intentPlay = true;
                    }
                    break;
                }
                case CommandType::Pause: {
                    if(voice.intentPlay && !voice.finished){
                        voice.pausedByUser = true;
                    }
                    break;
                }
                case CommandType::Stop: {
                    voice.intentPlay = false;
                    voice.pausedByUser = false;
                    voice.finished = false;
                    if(voice.decoderOpen){
                        resetQueueToFrame(voice, 0);
                    }
                    if(voice.source != 0){
                        alSourceStop(voice.source);
                    }
                    break;
                }
                case CommandType::Seek: {
                    if(!voice.decoderOpen){
                        break;
                    }
                    const bool active = voice.intentPlay;
                    const bool wasPaused = voice.pausedByUser;
                    double seconds = command.seconds;
                    if(!std::isfinite(seconds) || seconds < 0.0){
                        seconds = 0.0;
                    }
                    std::uint64_t frame = static_cast<std::uint64_t>(
                        seconds * static_cast<double>(kEngineSampleRate)
                    );
                    if(voice.totalFrames > 0 && frame > voice.totalFrames){
                        frame = voice.totalFrames;
                    }
                    voice.finished = false;
                    voice.intentPlay = false;
                    resetQueueToFrame(voice, frame);
                    voice.intentPlay = active;
                    voice.pausedByUser = wasPaused;
                    break;
                }
                case CommandType::SetClip: {
                    const std::string& path = command.clip;
                    if(path.empty()){
                        unloadClip(voice);
                        break;
                    }
                    const bool startIf = voice.desc.autoplay || voice.intentPlay;
                    voice.desc.clip = path;
                    // setClip always restarts from the beginning, even when
                    // the path is unchanged.
                    reloadClip(voice, path, startIf);
                    break;
                }
                case CommandType::None:
                    break;
            }
        }
    }

    void consumeCommands(Voice& voice){
        engineg::audio_detail::AudioSourceRuntime* runtime = runtimePtr(voice);
        if(runtime == nullptr){
            return;
        }
        const std::vector<Command> commands = runtime->consume();
        if(!commands.empty()){
            applyCommands(voice, commands);
        }
    }

    // Unqueues finished buffers and fills the queue again. Returns true when
    // the queue holds data.
    bool refillAndUnqueue(Voice& voice, bool& ended){
        ended = false;
        if(!voice.decoderOpen || voice.source == 0){
            return false;
        }
        ALint processed = 0;
        alGetSourcei(voice.source, AL_BUFFERS_PROCESSED, &processed);
        ALint stateBefore = AL_STOPPED;
        alGetSourcei(voice.source, AL_SOURCE_STATE, &stateBefore);
        const bool preparedButStopped = voice.awaitingStart &&
            (stateBefore == AL_STOPPED || stateBefore == AL_INITIAL);
        while(!preparedButStopped && processed > 0 && !voice.queue.empty()){
            ALuint buffer = 0;
            alSourceUnqueueBuffers(voice.source, 1, &buffer);
            if(alGetError() != AL_NO_ERROR){
                clearAlError();
                break;
            }
            const QueueEntry entry = voice.queue.front();
            voice.queue.pop_front();
            voice.processedFrames += entry.frames;
            voice.freeSlots[static_cast<std::size_t>(voice.freeSlotCount)] = entry.slot;
            ++voice.freeSlotCount;
            --processed;
        }
        fillQueue(voice);
        if(!voice.desc.loop && voice.decoderAtEnd && voice.queue.empty()){
            ALint state = AL_STOPPED;
            alGetSourcei(voice.source, AL_SOURCE_STATE, &state);
            if(state != AL_PLAYING){
                ended = true;
            }
        }
        return !voice.queue.empty();
    }

    double currentVoiceTime(const Voice& voice) const{
        if(voice.finished){
            return voice.duration;
        }
        if(!voice.decoderOpen){
            return 0.0;
        }
        double time = static_cast<double>(voice.seekBaseFrames + voice.processedFrames) /
            static_cast<double>(kEngineSampleRate);
        if(voice.source != 0){
            ALint state = AL_STOPPED;
            alGetSourcei(voice.source, AL_SOURCE_STATE, &state);
            if(state == AL_PLAYING || state == AL_PAUSED){
                ALfloat offset = 0.0f;
                alGetSourcef(voice.source, AL_SEC_OFFSET, &offset);
                if(std::isfinite(offset) && offset >= 0.0f){
                    time += offset;
                }
            }
        }
        if(voice.desc.loop && voice.totalFrames > 0 && voice.duration > 0.0){
            time = std::fmod(time, voice.duration);
            if(time < 0.0){
                time += voice.duration;
            }
        }else if(!voice.desc.loop && voice.duration > 0.0){
            time = std::min(time, voice.duration);
        }
        return time;
    }

    // Applies play/pause/stop state to the OpenAL source after commands and
    // queue refills.
    void syncTransport(Voice& voice, bool servicePaused, bool ended){
        if(voice.source == 0 || !voice.decoderOpen){
            return;
        }
        ALint state = AL_STOPPED;
        alGetSourcei(voice.source, AL_SOURCE_STATE, &state);
        if(ended){
            alSourceStop(voice.source);
            voice.finished = true;
            voice.intentPlay = false;
            voice.pausedByUser = false;
            return;
        }
        if(!voice.intentPlay){
            if(state == AL_PLAYING || state == AL_PAUSED){
                alSourceStop(voice.source);
            }
            return;
        }
        if(voice.finished){
            voice.intentPlay = false;
            return;
        }
        const bool pausedNow = voice.pausedByUser || servicePaused;
        const bool stoppedLike = state == AL_STOPPED || state == AL_INITIAL;
        if(pausedNow){
            if(state == AL_PLAYING){
                alSourcePause(voice.source);
            }else if(stoppedLike && !voice.queue.empty()){
                // A freshly prepared source has no AL_PAUSED state yet.
                alSourcePlay(voice.source);
                voice.awaitingStart = false;
                alSourcePause(voice.source);
            }
            return;
        }
        if(stoppedLike){
            if(!voice.queue.empty()){
                alSourcePlay(voice.source);
                voice.awaitingStart = false;
            }else{
                voice.finished = true;
                voice.intentPlay = false;
                voice.pausedByUser = false;
            }
        }else if(state == AL_PAUSED){
            alSourcePlay(voice.source);
            voice.awaitingStart = false;
        }
    }

    // ---- Per-frame processing (service thread) ------------------------------

    void processFrame(bool newScene, double logicDelta, double elapsedWall){
        const ControlState control = readControl();
        const bool servicePaused = paused.load(std::memory_order_relaxed);
        const std::string quality = control.quality;
        if(!newScene && currentScene.sources.empty() && currentScene.triangles.empty()){
            return;
        }
        computeChainGains();

        // Read and attach the latest acoustic response.
        {
            std::lock_guard<std::mutex> lock(responseMutex);
            activeResponse = acousticResponse;
        }

        const bool listenerValid = currentScene.listener.valid;
        if(newScene){
            if(currentEpoch != currentScene.epoch){
                currentEpoch = currentScene.epoch;
                for(std::unique_ptr<Voice>& voice : voices){
                    voice->hasPreviousPosition = false;
                    voice->velocity = {0.0f, 0.0f, 0.0f};
                }
                hasPreviousListener = false;
                listenerVelocity = {0.0f, 0.0f, 0.0f};
            }
            // Listener state and velocity.
            if(listenerValid){
                const AudioListenerDesc& listener = currentScene.listener;
                alListener3f(AL_POSITION, listener.position[0], listener.position[1], listener.position[2]);
                const ALfloat orientation[6] = {
                    listener.forward[0], listener.forward[1], listener.forward[2],
                    listener.up[0], listener.up[1], listener.up[2]
                };
                alListenerfv(AL_ORIENTATION, orientation);
                std::array<float, 3> velocity = {0.0f, 0.0f, 0.0f};
                if(hasPreviousListener && logicDelta > 1.0e-4 &&
                   listenerEpoch == currentScene.epoch && logicDelta < 0.5){
                    const float inv = static_cast<float>(1.0 / logicDelta);
                    const std::array<float, 3> raw = {
                        (listener.position[0] - lastListenerPosition[0]) * inv,
                        (listener.position[1] - lastListenerPosition[1]) * inv,
                        (listener.position[2] - lastListenerPosition[2]) * inv
                    };
                    const float alpha = smoothAlpha(logicDelta, 0.05);
                    for(std::size_t i = 0; i < 3; ++i){
                        listenerVelocity[i] += (raw[i] - listenerVelocity[i]) * alpha;
                        velocity[i] = listenerVelocity[i];
                    }
                }
                alListener3f(AL_VELOCITY, velocity[0], velocity[1], velocity[2]);
                lastListenerPosition = listener.position;
                listenerEpoch = currentScene.epoch;
                hasPreviousListener = true;
            }else{
                alListener3f(AL_POSITION, 0.0f, 0.0f, 0.0f);
                alListener3f(AL_VELOCITY, 0.0f, 0.0f, 0.0f);
                const ALfloat orientation[6] = {0.0f, 0.0f, -1.0f, 0.0f, 1.0f, 0.0f};
                alListenerfv(AL_ORIENTATION, orientation);
                hasPreviousListener = false;
                listenerVelocity = {0.0f, 0.0f, 0.0f};
            }
            alDistanceModel(AL_NONE);
            alDopplerFactor(pipeline.doppler.enabled ? 1.0f : 0.0f);
            alSpeedOfSound(clampValue(
                static_cast<float>(pipeline.doppler.speedOfSound /
                                   std::max(pipeline.doppler.metersPerUnit, 1.0e-6)),
                1.0f,
                100000.0f
            ));
        }

        // Synchronize the voice set with the current scene.
        for(std::size_t index = 0; index < voices.size();){
            const AudioSourceDesc* stillPresent = nullptr;
            for(const AudioSourceDesc& desc : currentScene.sources){
                if(desc.owner == voices[index]->owner && desc.spatial == voices[index]->spatial){
                    stillPresent = &desc;
                    break;
                }
            }
            if(stillPresent == nullptr){
                removeVoice(index);
            }else{
                ++index;
            }
        }
        for(const AudioSourceDesc& desc : currentScene.sources){
            if(desc.owner == nullptr){
                continue;
            }
            Voice* existing = findVoice(desc.owner);
            if(existing == nullptr || existing->spatial != desc.spatial){
                if(existing != nullptr){
                    const auto it = std::find_if(voices.begin(), voices.end(), [&](const std::unique_ptr<Voice>& v){
                        return v.get() == existing;
                    });
                    if(it != voices.end()){
                        removeVoice(static_cast<std::size_t>(it - voices.begin()));
                    }
                }
                Voice& voice = createVoice(desc);
                applyDescriptorClip(voice, desc);
                if(voice.clipInitialized){
                    // Apply initial autoplay before queued commands override it.
                    if(desc.autoplay && voice.decoderOpen && !voice.queue.empty()){
                        voice.intentPlay = true;
                    }
                    voice.desc = desc;
                    voice.desc.clip = voice.requestedClip;
                }
                continue;
            }
            Voice& voice = *existing;
            const bool clipChanged = !voice.clipInitialized || desc.clip != voice.requestedClip;
            if(clipChanged){
                applyDescriptorClip(voice, desc);
            }
            if(desc.loop != voice.desc.loop && voice.decoderAtEnd && desc.loop){
                // Let the next refill restart the decoder from the beginning.
            }
            voice.desc = desc;
            voice.desc.clip = voice.requestedClip;
        }

        // Commands and transport for every active voice.
        for(std::unique_ptr<Voice>& voicePtr : voices){
            Voice& voice = *voicePtr;
            consumeCommands(voice);
            if(voice.desc.loop != voice.loopApplied){
                voice.loopApplied = voice.desc.loop;
            }
            bool ended = false;
            refillAndUnqueue(voice, ended);
            syncTransport(voice, servicePaused, ended);
        }

        // Update acoustic tail slot before routing sends.
        const bool serviceQualityMedium = quality == "medium" || quality == "high";
        const float masterGain = muted ? 0.0f : clampValue(control.masterVolume, 0.0f, 1.0f);
        updateTailSlot(
            activeResponse.tail,
            masterGain,
            control.muted,
            serviceQualityMedium
        );

        // First pass: compute each voice's desired gain and culling priority.
        std::vector<Voice*> candidates;
        for(std::unique_ptr<Voice>& voicePtr : voices){
            Voice& voice = *voicePtr;
            voice.culled = false;
            voice.lastCullPriority = 0.0f;
            const AudioSourceDesc& desc = voice.desc;
            int bus = resolveBusIndex(effectiveBusName(desc));
            const float chain = bus >= 0 ? chainGains[static_cast<std::size_t>(bus)] : 1.0f;
            float distanceGain = 1.0f;
            if(desc.spatial){
                if(listenerValid){
                    const float distance = vecDistance(desc.position, currentScene.listener.position);
                    distanceGain = distanceGainFor(desc, distance);
                }else{
                    distanceGain = 0.0f;
                }
            }
            float base = std::max(desc.volume, 0.0f) * masterGain * chain * distanceGain;
            if(desc.graphMuted){
                base = 0.0f;
            }
            if(!(desc.spatial) || desc.occlusion == false){
                base *= 1.0f;
            }
            // Occlusion smoothing is updated below, but culling order uses the
            // target occlusion gain from the current acoustic response.
            float occlusionTarget = 1.0f;
            if(desc.spatial && desc.occlusion && serviceQualityMedium){
                const auto it = activeResponse.emitters.find(desc.owner);
                if(it != activeResponse.emitters.end()){
                    occlusionTarget = clampValue(it->second.directGain, 0.0f, 1.0f);
                }
            }
            voice.lastCullPriority = base * occlusionTarget;
            if(voice.intentPlay && !voice.finished){
                candidates.push_back(&voice);
            }
        }
        std::sort(candidates.begin(), candidates.end(), [](const Voice* left, const Voice* right){
            return left->lastCullPriority > right->lastCullPriority;
        });
        const int voiceLimit = std::max(1, pipeline.maxVoices);
        for(std::size_t index = 0; index < candidates.size(); ++index){
            if(index >= static_cast<std::size_t>(voiceLimit)){
                candidates[index]->culled = true;
            }
        }

        int sourcesCount = 0;
        int playingCount = 0;
        int activeCount = 0;
        for(std::unique_ptr<Voice>& voicePtr : voices){
            Voice& voice = *voicePtr;
            const AudioSourceDesc& desc = voice.desc;
            ++sourcesCount;
            const int bus = resolveBusIndex(effectiveBusName(desc));
            const float chain = bus >= 0 ? chainGains[static_cast<std::size_t>(bus)] : 1.0f;
            float distanceGain = 1.0f;
            if(desc.spatial){
                if(listenerValid){
                    distanceGain = distanceGainFor(
                        desc,
                        vecDistance(desc.position, currentScene.listener.position)
                    );
                }else{
                    distanceGain = 0.0f;
                }
            }
            float baseTarget = std::max(desc.volume, 0.0f) * masterGain * chain * distanceGain;
            if(desc.graphMuted){
                baseTarget = 0.0f;
            }

            // Acoustic direct response smoothing.
            const bool acousticActive = desc.spatial && desc.occlusion &&
                quality != "off";
            float targetOcclusionGain = 1.0f;
            float targetOcclusionHf = 1.0f;
            float targetOcclusionCutoff = 20000.0f;
            bool haveOcclusionTarget = false;
            if(acousticActive){
                const auto it = activeResponse.emitters.find(desc.owner);
                if(it != activeResponse.emitters.end()){
                    targetOcclusionGain = clampValue(it->second.directGain, 0.0f, 1.0f);
                    targetOcclusionHf = clampValue(it->second.lowpassHf, 0.0f, 1.0f);
                    targetOcclusionCutoff = clampValue(it->second.cutoffHz, 200.0f, 24000.0f);
                    haveOcclusionTarget = true;
                }else if(!listenerValid || currentScene.triangles.empty()){
                    haveOcclusionTarget = true;
                }
            }
            if(acousticActive && haveOcclusionTarget){
                if(!voice.hasOcclusionSample){
                    voice.smoothOcclusionGain = targetOcclusionGain;
                    voice.smoothOcclusionHf = targetOcclusionHf;
                    voice.smoothOcclusionCutoff = targetOcclusionCutoff;
                    voice.hasOcclusionSample = true;
                }else{
                    const float alpha = smoothAlpha(elapsedWall, 0.12);
                    voice.smoothOcclusionGain += (targetOcclusionGain - voice.smoothOcclusionGain) * alpha;
                    voice.smoothOcclusionHf += (targetOcclusionHf - voice.smoothOcclusionHf) * alpha;
                    voice.smoothOcclusionCutoff += (targetOcclusionCutoff - voice.smoothOcclusionCutoff) * alpha;
                }
            }else{
                voice.hasOcclusionSample = false;
                if(!acousticActive){
                    const float alpha = smoothAlpha(elapsedWall, 0.12);
                    voice.smoothOcclusionGain += (1.0f - voice.smoothOcclusionGain) * alpha;
                    voice.smoothOcclusionHf += (1.0f - voice.smoothOcclusionHf) * alpha;
                    voice.smoothOcclusionCutoff += (20000.0f - voice.smoothOcclusionCutoff) * alpha;
                }
            }
            const bool occlusionActive = desc.spatial && acousticActive &&
                (voice.smoothOcclusionGain < 0.999f || voice.smoothOcclusionHf < 0.999f);
            const float occlusionMultiplier = acousticActive
                ? clampValue(voice.smoothOcclusionGain, 0.0f, 1.0f)
                : 1.0f;
            if(voice.culled){
                baseTarget = 0.0f;
            }
            baseTarget *= occlusionMultiplier;

            // Fade changes over roughly 15 ms.
            const float fadeAlpha = smoothAlpha(elapsedWall, 0.015);
            if(!voice.decoderOpen){
                voice.smoothBaseGain = 0.0f;
            }else{
                voice.smoothBaseGain += (baseTarget - voice.smoothBaseGain) * fadeAlpha;
                if(std::fabs(baseTarget - voice.smoothBaseGain) < 1.0e-4f){
                    voice.smoothBaseGain = baseTarget;
                }
            }

            // Runtime state is published every tick so scripts never observe
            // stale time/duration/playing values.
            const bool runtimePaused = voice.intentPlay &&
                (voice.pausedByUser || servicePaused) && !voice.finished;
            const bool runtimePlaying = voice.intentPlay && !voice.pausedByUser &&
                !servicePaused && !voice.finished && voice.decoderOpen;
            double time = currentVoiceTime(voice);
            double duration = voice.duration;
            if(voice.finished){
                time = duration;
            }
            if(engineg::audio_detail::AudioSourceRuntime* runtime = runtimePtr(voice)){
                runtime->setRuntime(
                    runtimePlaying,
                    runtimePaused,
                    voice.finished,
                    time,
                    duration
                );
            }
            if(runtimePlaying){
                ++playingCount;
                if(!voice.culled){
                    ++activeCount;
                }
            }

            if(voice.source == 0 || !voice.decoderOpen){
                continue;
            }
            ALuint source = voice.source;
            alSourcef(source, AL_GAIN, clampValue(voice.smoothBaseGain, 0.0f, 16.0f));
            alSourcef(source, AL_PITCH, clampValue(desc.pitch, 0.01f, 16.0f));

            if(desc.spatial){
                alSourcei(source, AL_SOURCE_RELATIVE, AL_FALSE);
                alSource3f(source, AL_POSITION, desc.position[0], desc.position[1], desc.position[2]);
                alSource3f(source, AL_DIRECTION, desc.forward[0], desc.forward[1], desc.forward[2]);
                alSourcef(source, AL_CONE_INNER_ANGLE, clampValue(desc.innerAngle, 0.0f, 360.0f));
                alSourcef(source, AL_CONE_OUTER_ANGLE, clampValue(desc.outerAngle, 0.0f, 360.0f));
                alSourcef(source, AL_CONE_OUTER_GAIN, clampValue(desc.outerGain, 0.0f, 1.0f));
                alSourcef(source, AL_ROLLOFF_FACTOR, 0.0f);
                // Velocity for Doppler.
                std::array<float, 3> velocity = voice.velocity;
                if(newScene && logicDelta > 1.0e-4 && logicDelta < 0.5 &&
                   voice.velocityEpoch == currentScene.epoch && voice.hasPreviousPosition){
                    const float inv = static_cast<float>(1.0 / logicDelta);
                    const std::array<float, 3> raw = {
                        (desc.position[0] - voice.previousPosition[0]) * inv,
                        (desc.position[1] - voice.previousPosition[1]) * inv,
                        (desc.position[2] - voice.previousPosition[2]) * inv
                    };
                    const float alpha = smoothAlpha(logicDelta, 0.05);
                    for(std::size_t i = 0; i < 3; ++i){
                        voice.velocity[i] += (raw[i] - voice.velocity[i]) * alpha;
                    }
                    velocity = voice.velocity;
                }
                if(newScene){
                    voice.previousPosition = desc.position;
                    voice.hasPreviousPosition = true;
                    voice.velocityEpoch = currentScene.epoch;
                }
                alSource3f(source, AL_VELOCITY, velocity[0], velocity[1], velocity[2]);
                float dopplerFactor = 0.0f;
                if(listenerValid && pipeline.doppler.enabled){
                    const float dx = desc.position[0] - currentScene.listener.position[0];
                    const float dy = desc.position[1] - currentScene.listener.position[1];
                    const float dz = desc.position[2] - currentScene.listener.position[2];
                    const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
                    if(distance > 1.0e-4f){
                        const std::array<float, 3> toSource = {
                            dx / distance, dy / distance, dz / distance
                        };
                        dopplerFactor = limitedDopplerFactor(
                            clampValue(desc.doppler, 0.0f, 2.0f),
                            toSource,
                            velocity
                        );
                    }
                }
                // OpenAL Soft accepts AL_DOPPLER_FACTOR as a source property,
                // which scales Doppler per emitter while 2D sources keep it 0.
                alSourcef(source, AL_DOPPLER_FACTOR, dopplerFactor);
                if(!listenerValid && voice.intentPlay && voice.decoderOpen){
                    if(!warnedNoRecorder){
                        warnedNoRecorder = true;
                        std::fprintf(stderr,
                                     "[audio] 3D audio is silent because the scene has no recorder\n");
                    }
                }
            }else{
                alSourcei(source, AL_SOURCE_RELATIVE, AL_TRUE);
                // Graph sources already carry their L/R mix and pan in PCM;
                // keep OpenAL playback centered so it only plays the stream.
                float pan = 0.0f;
                const float lateral = pan;
                const float forward = -std::sqrt(std::max(0.0f, 1.0f - lateral * lateral));
                alSource3f(source, AL_POSITION, lateral * 0.5f, 0.0f, forward * 0.5f);
                alSource3f(source, AL_VELOCITY, 0.0f, 0.0f, 0.0f);
                alSource3f(source, AL_DIRECTION, 0.0f, 0.0f, -1.0f);
                alSourcef(source, AL_CONE_INNER_ANGLE, 360.0f);
                alSourcef(source, AL_CONE_OUTER_ANGLE, 360.0f);
                alSourcef(source, AL_CONE_OUTER_GAIN, 1.0f);
                alSourcef(source, AL_ROLLOFF_FACTOR, 0.0f);
                alSourcef(source, AL_DOPPLER_FACTOR, 0.0f);
            }

            // Direct filter.
            if(efx){
                ALuint directFilter = 0;
                if(occlusionActive && serviceQualityMedium){
                    if(voice.occlusionFilter == 0){
                        alGenFilters(1, &voice.occlusionFilter);
                    }
                    if(voice.occlusionFilter != 0){
                        alFilteri(voice.occlusionFilter, AL_FILTER_TYPE, AL_FILTER_LOWPASS);
                        alFilterf(voice.occlusionFilter, AL_LOWPASS_GAIN, 1.0f);
                        alFilterf(
                            voice.occlusionFilter,
                            AL_LOWPASS_GAINHF,
                            clampValue(voice.smoothOcclusionHf, 0.02f, 1.0f)
                        );
                        directFilter = voice.occlusionFilter;
                    }
                }else if(bus >= 0){
                    directFilter = buses[static_cast<std::size_t>(bus)].directFilterId;
                }
                if(quality == "low" && occlusionActive && voice.smoothOcclusionGain < 0.5f){
                    directFilter = 0;
                }
                alSourcei(source, AL_DIRECT_FILTER, static_cast<ALint>(directFilter));
            }

            // Auxiliary sends (bus routes followed by the acoustic tail if a
            // slot is available within AL_MAX_AUXILIARY_SENDS).
            applySendsToSource(
                source,
                bus,
                !voice.culled && (desc.spatial ? listenerValid : true),
                desc.spatial && desc.reflections,
                serviceQualityMedium && activeResponse.tail.valid
            );

            // Early reflection taps are delayed, quieter copies of the clip
            // placed along their arrival direction.
            updateTapVoices(
                voice,
                bus,
                desc.graphMuted
                    ? 0.0f
                    : (std::max(desc.volume, 0.0f) * masterGain * chain),
                voice.culled,
                listenerValid,
                serviceQualityMedium && activeResponse.tail.valid,
                elapsedWall,
                quality
            );
        }

        // Update effect slot gains.
        for(SendRoute& route : routes){
            if(route.slot == 0){
                continue;
            }
            float target = 1.0f;
            if(route.includeTargetChain && route.targetBus >= 0 &&
               static_cast<std::size_t>(route.targetBus) < chainGains.size()){
                target = chainGains[static_cast<std::size_t>(route.targetBus)];
            }
            const float slotGain = clampValue(
                route.wet * route.inputGain * target * masterGain,
                0.0f,
                16.0f
            );
            if(std::fabs(slotGain - route.lastSlotGain) > 0.001f){
                alAuxiliaryEffectSlotf(route.slot, AL_EFFECTSLOT_GAIN, slotGain);
                route.lastSlotGain = slotGain;
            }
        }

        // Publish stats.
        {
            int reflectionVoiceCount = 0;
            for(const std::unique_ptr<Voice>& voice : voices){
                reflectionVoiceCount += static_cast<int>(voice->reflectionTaps.size());
            }
            std::lock_guard<std::mutex> lock(statsMutex);
            stats.available = available.load(std::memory_order_relaxed);
            stats.efx = efx;
            stats.maxAuxiliarySends = maxSends;
            stats.configuredMaxVoices = pipeline.maxVoices;
            stats.sources = sourcesCount;
            stats.playingVoices = playingCount;
            stats.activeVoices = activeCount;
            stats.reflectionVoices = reflectionVoiceCount;
            stats.acousticTriangles = static_cast<int>(acousticTriangles);
            stats.acousticCycles = acousticCycles.load(std::memory_order_relaxed);
            stats.acousticBusy = acousticBusy.load(std::memory_order_acquire);
        }
        clearAlError();
    }

    int resolveBusIndex(const std::string& name){
        if(name.empty() || name == "Master"){
            return -1;
        }
        const auto it = busIndex.find(name);
        if(it == busIndex.end() || it->second >= buses.size()){
            warnOnce(
                "bus-missing:" + name,
                "audio bus \"" + name + "\" is not defined in the pipeline; falling back to Master"
            );
            return -1;
        }
        return static_cast<int>(it->second);
    }

    const std::string& effectiveBusName(const AudioSourceDesc& desc) const{
        return desc.graphBus;
    }

    bool applyPendingAudioGraph(){
        AudioGraph requested;
        {
            std::lock_guard<std::mutex> lock(audioGraphMutex);
            if(!audioGraphDirty){
                return false;
            }
            requested = pendingAudioGraph;
            audioGraphDirty = false;
        }
        AudioGraphRuntime compiled = buildAudioGraphRuntime(pipeline, requested);
        runtimeBuses = std::move(compiled.buses);
        graphRoutes = std::move(compiled.routes);
        graphRouteByOwner.clear();
        for(std::size_t index = 0; index < graphRoutes.size(); ++index){
            if(graphRoutes[index].owner != nullptr){
                graphRouteByOwner[graphRoutes[index].owner] = index;
            }
        }
        return true;
    }

    void normalizeGraphRouting(AudioSceneSnapshot& scene) const{
        for(AudioSourceDesc& desc : scene.sources){
            if(desc.spatial){
                desc.graphMuted = false;
                desc.graphChannelMask = 3;
                desc.graphBus.clear();
                desc.graphPaths.clear();
                continue;
            }
            const auto it = graphRouteByOwner.find(desc.owner);
            if(it == graphRouteByOwner.end()){
                desc.graphMuted = true;
                desc.graphChannelMask = 0;
                desc.graphBus.clear();
                desc.graphPaths.clear();
                continue;
            }
            const AudioGraphRoute& route = graphRoutes[it->second];
            desc.graphMuted = route.paths.empty() || route.channelMask == 0;
            desc.graphChannelMask = route.channelMask;
            desc.graphBus.clear();
            desc.graphPaths = route.paths;
        }
    }

    void setAudioGraphConfig(const AudioGraph& graph){
        {
            std::lock_guard<std::mutex> lock(audioGraphMutex);
            if(audioGraphsEqual(pendingAudioGraph, graph)){
                return;
            }
            pendingAudioGraph = graph;
            audioGraphDirty = true;
        }
        wake.store(true, std::memory_order_release);
        waitCv.notify_one();
    }

    void serviceMain(){
        if(!alcMakeContextCurrent(context)){
            std::fprintf(stderr, "[audio] failed to make OpenAL context current\n");
            return;
        }
        alDistanceModel(AL_NONE);
        clearAlError();
        compilePipeline();
        auto previous = Clock::now();
        bool firstFrame = true;
        while(true){
            {
                std::unique_lock<std::mutex> lock(waitMutex);
                waitCv.wait_for(lock, std::chrono::milliseconds(5), [&]{
                    return stopRequested.load(std::memory_order_acquire) ||
                        wake.exchange(false, std::memory_order_acq_rel);
                });
            }
            if(stopRequested.load(std::memory_order_acquire)){
                break;
            }
            if(applyPendingAudioGraph()){
                compilePipeline();
                normalizeGraphRouting(currentScene);
            }
            const auto now = Clock::now();
            double elapsedWall = std::chrono::duration<double>(now - previous).count();
            previous = now;
            if(elapsedWall < 0.0) elapsedWall = 0.0;
            if(elapsedWall > 0.1) elapsedWall = 0.1;

            AudioSceneSnapshot scene;
            double logicDelta = 0.0;
            bool newScene = false;
            {
                std::lock_guard<std::mutex> lock(snapshotMutex);
                if(hasPendingScene){
                    scene = std::move(pendingScene);
                    pendingScene = AudioSceneSnapshot{};
                    logicDelta = pendingDeltaSeconds;
                    pendingDeltaSeconds = 0.0;
                    hasPendingScene = false;
                    newScene = true;
                }
            }
            if(newScene){
                if(scene.epoch != currentEpoch || firstFrame){
                    acousticTriangles = scene.triangles.size();
                }
                currentScene = std::move(scene);
                normalizeGraphRouting(currentScene);
                firstFrame = false;
            }
            if(firstFrame){
                continue;
            }
            if(newScene){
                const ControlState control = readControl();
                if(!paused.load(std::memory_order_relaxed)){
                    postAcousticJob(control);
                }
            }
            processFrame(newScene, logicDelta, elapsedWall);
            // Read acoustic response only after the worker had time; the next
            // tick will use a newly published snapshot.
        }

        for(std::unique_ptr<Voice>& voice : voices){
            closeDecoder(*voice);
            releaseSource(*voice);
        }
        voices.clear();
        destroyPipelineResources();
        alcMakeContextCurrent(nullptr);
    }

    // ---- Lifecycle ---------------------------------------------------------

    void resetRuntimeState(){
        routes.clear();
        routesBySourceBus.clear();
        buses.clear();
        busIndex.clear();
        chainGains.clear();
        tailEffect = 0;
        tailSlot = 0;
        tailSlotGain = -1.0f;
        maxSends = 0;
        efx = false;
        warned.clear();
        warnedNoRecorder = false;
        hasPreviousListener = false;
        listenerEpoch = 0;
        currentScene = AudioSceneSnapshot{};
        currentEpoch = 0;
        acousticResponse = AcousticResponse{};
        activeResponse = AcousticResponse{};
        hasAcousticJob = false;
        hasPendingScene = false;
        runtimeBuses.clear();
        graphRoutes.clear();
        graphRouteByOwner.clear();
        audioGraphDirty = true;
        paused.store(false, std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> lock(statsMutex);
            stats = AudioSystemStats{};
        }
    }

    bool start(
        const EngineAudioProperties& requested,
        const std::filesystem::path& requestedAssetRoot,
        const std::string& requestedDevice,
        const AudioPipeline* authoredPipeline = nullptr
    ){
        stop();
        resetRuntimeState();
        startupWarning.clear();
        properties = requested;
        startupProperties = requested;
        masterVolume = clampValue(requested.masterVolume, 0.0f, 1.0f);
        muted = requested.muted;
        assetRoot = requestedAssetRoot.empty() ? defaultAssetRoot() : requestedAssetRoot;
        assetRoot = assetRoot.lexically_normal();

        // The authored pipeline now travels with the generated EngineState (or
        // the editor preview) instead of a separate file under Assets.
        if(authoredPipeline != nullptr){
            pipeline = *authoredPipeline;
            const std::vector<AudioPipelineDiagnostic> diagnostics =
                validateAudioPipeline(pipeline);
            bool invalid = false;
            for(const AudioPipelineDiagnostic& diagnostic : diagnostics){
                if(diagnostic.severity == AudioDiagnosticSeverity::Error){
                    startupWarning = "audio pipeline is invalid (" +
                        diagnostic.path + ": " + diagnostic.message +
                        "); using the built-in pipeline";
                    invalid = true;
                    break;
                }
            }
            if(invalid){
                pipeline = AudioPipeline::builtinDefault();
            }else{
                for(const AudioPipelineDiagnostic& diagnostic : diagnostics){
                    if(diagnostic.severity == AudioDiagnosticSeverity::Warning){
                        startupWarning =
                            "audio pipeline: " + diagnostic.message;
                        break;
                    }
                }
            }
        }else{
            pipeline = AudioPipeline::builtinDefault();
        }
        qualityOverride = pipeline.acoustics.quality;
        // Resolve pipeline bus names for control getters (available even when
        // the audio device is unavailable).
        busIndex.clear();
        applyPendingAudioGraph();

        const char* envDevice = std::getenv("ENGINEG_AUDIO_DEVICE");
        std::string deviceName = requestedDevice;
        if(deviceName.empty() && envDevice != nullptr){
            deviceName = envDevice;
        }
        const bool explicitNull = lowerCopy(deviceName) == "null";
        if(explicitNull){
            // Convenience for tests/offline tools: "Null" requests OpenAL
            // Soft's null output backend rather than a device of that name.
            forceNullOpenALBackend();
            deviceName.clear();
        }
        auto tryOpen = [&](const char* name) -> bool {
            device = alcOpenDevice(name);
            if(device == nullptr){
                return false;
            }
            const bool hrtfSupported =
                alcIsExtensionPresent(device, "ALC_SOFT_HRTF") == ALC_TRUE;
            if(pipeline.acoustics.hrtf && !hrtfSupported &&
               startupWarning.empty()){
                startupWarning =
                    "HRTF was requested but ALC_SOFT_HRTF is unavailable; "
                    "using standard stereo spatialization";
            }
            ALCint hrtfAttributes[] = {ALC_HRTF_SOFT, ALC_TRUE, 0};
            context = alcCreateContext(
                device,
                (pipeline.acoustics.hrtf && hrtfSupported)
                    ? hrtfAttributes
                    : nullptr
            );
            if(context == nullptr){
                alcCloseDevice(device);
                device = nullptr;
                return false;
            }
            if(!alcMakeContextCurrent(context)){
                alcDestroyContext(context);
                context = nullptr;
                alcCloseDevice(device);
                device = nullptr;
                return false;
            }
            return true;
        };
        bool opened = false;
        if(!deviceName.empty()){
            opened = tryOpen(deviceName.c_str());
        }else{
            opened = tryOpen(nullptr);
        }
        if(!opened && !explicitNull){
            forceNullOpenALBackend();
            opened = tryOpen(nullptr);
            if(!opened){
                // Some OpenAL Soft builds accept the backend name as device.
                opened = tryOpen("Null");
            }
            if(opened){
                if(startupWarning.empty()){
                    startupWarning = "no audio output device; using the OpenAL Null device";
                }
            }
        }
        if(!opened){
            startupWarning = "no OpenAL audio device is available; audio is disabled";
            available.store(false, std::memory_order_release);
            running.store(false, std::memory_order_release);
            return false;
        }
        efx = alcIsExtensionPresent(device, "ALC_EXT_EFX") == ALC_TRUE;
        if(efx){
            ALint sends = 0;
            alcGetIntegerv(device, ALC_MAX_AUXILIARY_SENDS, 1, &sends);
            clearAlError();
            maxSends = std::clamp(static_cast<int>(sends), 0, kMaxAuxiliarySends);
        }
        alDistanceModel(AL_NONE);
        alDopplerFactor(pipeline.doppler.enabled ? 1.0f : 0.0f);
        alSpeedOfSound(clampValue(
            static_cast<float>(pipeline.doppler.speedOfSound /
                               std::max(pipeline.doppler.metersPerUnit, 1.0e-6)),
            1.0f,
            100000.0f
        ));
        clearAlError();
        alcMakeContextCurrent(nullptr);

        stopRequested.store(false, std::memory_order_release);
        running.store(true, std::memory_order_release);
        available.store(true, std::memory_order_release);
        acousticThread = std::thread([this]{
            acousticMain();
        });
        serviceThread = std::thread([this]{
            serviceMain();
        });
        return true;
    }

    void stop(){
        stopRequested.store(true, std::memory_order_release);
        wake.store(true, std::memory_order_release);
        waitCv.notify_all();
        {
            std::lock_guard<std::mutex> lock(acousticJobMutex);
            acousticJobCv.notify_all();
        }
        if(serviceThread.joinable()){
            serviceThread.join();
        }
        if(acousticThread.joinable()){
            acousticThread.join();
        }
        if(context != nullptr){
            alcMakeContextCurrent(nullptr);
            alcDestroyContext(context);
            context = nullptr;
        }
        if(device != nullptr){
            alcCloseDevice(device);
            device = nullptr;
        }
        running.store(false, std::memory_order_release);
        available.store(false, std::memory_order_release);
        resetRuntimeState();
    }

};

// Voice uses two fields that are intentionally kept out of its hot path but
// still need declarations; define them here so the struct above stays focused.

AudioSystem::AudioSystem() : impl_(std::make_unique<Impl>(this)){}

AudioSystem::~AudioSystem(){
    if(impl_){
        impl_->stop();
    }
}

bool AudioSystem::start(
    const EngineAudioProperties& properties,
    const std::filesystem::path& assetRoot,
    const std::string& deviceName,
    const AudioPipeline* authoredPipeline
){
    return impl_->start(properties, assetRoot, deviceName, authoredPipeline);
}

void AudioSystem::stop(){
    if(impl_){
        impl_->stop();
    }
}

bool AudioSystem::running() const{
    return impl_ && impl_->running.load(std::memory_order_acquire);
}

const std::string& AudioSystem::startupWarning() const{
    static const std::string empty;
    return impl_ ? impl_->startupWarning : empty;
}

const AudioPipeline& AudioSystem::pipeline() const{
    return impl_->pipeline;
}

void AudioSystem::setAudioGraph(const AudioGraph& graph){
    if(impl_){
        impl_->setAudioGraphConfig(graph);
    }
}

bool AudioSystem::updateScene(const AudioSceneSnapshot& snapshot, double deltaSeconds){
    if(!impl_ || !impl_->running.load(std::memory_order_acquire)){
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(impl_->snapshotMutex);
        impl_->pendingScene = snapshot;
        impl_->pendingDeltaSeconds = deltaSeconds;
        impl_->hasPendingScene = true;
    }
    impl_->wake.store(true, std::memory_order_release);
    impl_->waitCv.notify_one();
    return true;
}

void AudioSystem::setPaused(bool paused){
    if(!impl_){
        return;
    }
    impl_->paused.store(paused, std::memory_order_release);
    impl_->wake.store(true, std::memory_order_release);
    impl_->waitCv.notify_one();
}

bool AudioSystem::isPaused() const{
    return impl_ && impl_->paused.load(std::memory_order_acquire);
}

AudioSystemStats AudioSystem::stats() const{
    if(!impl_){
        return AudioSystemStats{};
    }
    std::lock_guard<std::mutex> lock(impl_->statsMutex);
    AudioSystemStats result = impl_->stats;
    result.available = impl_->available.load(std::memory_order_acquire);
    result.acousticCycles = impl_->acousticCycles.load(std::memory_order_acquire);
    result.acousticBusy = impl_->acousticBusy.load(std::memory_order_acquire);
    return result;
}

bool AudioSystem::available() const{
    return impl_ && impl_->running.load(std::memory_order_acquire) &&
        impl_->available.load(std::memory_order_acquire);
}

float AudioSystem::masterVolume() const{
    if(!impl_){
        return 0.0f;
    }
    std::lock_guard<std::mutex> lock(impl_->controlMutex);
    return impl_->masterVolume;
}

bool AudioSystem::muted() const{
    if(!impl_){
        return true;
    }
    std::lock_guard<std::mutex> lock(impl_->controlMutex);
    return impl_->muted;
}

void AudioSystem::setMasterVolume(float volume){
    if(!impl_){
        return;
    }
    if(!std::isfinite(volume)){
        return;
    }
    std::lock_guard<std::mutex> lock(impl_->controlMutex);
    impl_->masterVolume = clampValue(volume, 0.0f, 1.0f);
}

void AudioSystem::setMuted(bool value){
    if(!impl_){
        return;
    }
    std::lock_guard<std::mutex> lock(impl_->controlMutex);
    impl_->muted = value;
}

void AudioSystem::setAcousticsQuality(const std::string& quality){
    if(!impl_){
        return;
    }
    const std::string normalized = lowerCopy(quality);
    if(normalized != "off" && normalized != "low" &&
       normalized != "medium" && normalized != "high"){
        return;
    }
    std::lock_guard<std::mutex> lock(impl_->controlMutex);
    impl_->qualityOverride = normalized;
    impl_->wake.store(true, std::memory_order_release);
    impl_->waitCv.notify_one();
}

std::string AudioSystem::acousticsQuality() const{
    if(!impl_){
        return "off";
    }
    std::lock_guard<std::mutex> lock(impl_->controlMutex);
    return impl_->qualityOverride.empty()
        ? impl_->pipeline.acoustics.quality
        : impl_->qualityOverride;
}

int AudioSystem::activeVoiceCount() const{
    return stats().activeVoices;
}
