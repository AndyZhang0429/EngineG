#include "AudioPipeline.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace {

using json = nlohmann::ordered_json;

struct ParamRule {
    double minimum = -1.0e9;
    double maximum = 1.0e9;
};

using ParamRules = std::map<std::string, ParamRule>;

std::string lowerCopy(std::string value){
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c){
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

const std::unordered_map<std::string, ParamRules>& effectRules(){
    static const std::unordered_map<std::string, ParamRules> rules = {
        {"reverb", {
            {"room", {0.0, 1.0}},
            {"damping", {0.0, 1.0}},
            {"wet", {0.0, 1.0}},
            {"decayTime", {0.1, 20.0}},
            {"decayHFRatio", {0.1, 2.0}},
            {"decayLFRatio", {0.1, 2.0}},
            {"density", {0.0, 1.0}},
            {"diffusion", {0.0, 1.0}},
            {"gain", {0.0, 1.0}},
            {"gainHF", {0.0, 1.0}},
            {"gainLF", {0.0, 1.0}},
            {"reflectionsGain", {0.0, 3.16}},
            {"reflectionsDelay", {0.0, 0.3}},
            {"lateReverbGain", {0.0, 10.0}},
            {"lateReverbDelay", {0.0, 0.1}},
            {"airAbsorptionGainHF", {0.892, 1.0}},
            {"roomRolloffFactor", {0.0, 10.0}},
            {"decayHFLimit", {0.0, 1.0}},
            {"echoTime", {0.0, 0.1}},
            {"echoDepth", {0.0, 1.0}},
            {"modulationTime", {0.0, 10.0}},
            {"modulationDepth", {0.0, 1.0}},
            {"hfReference", {1000.0, 20000.0}},
            {"lfReference", {20.0, 1000.0}}
        }},
        {"echo", {
            {"delay", {0.0, 0.207}},
            {"lrDelay", {0.0, 0.404}},
            {"damping", {0.0, 0.99}},
            {"feedback", {0.0, 1.0}},
            {"spread", {-1.0, 1.0}},
            {"wet", {0.0, 1.0}}
        }},
        {"chorus", {
            {"waveform", {0.0, 1.0}},
            {"phase", {-180.0, 180.0}},
            {"rate", {0.0, 10.0}},
            {"depth", {0.0, 1.0}},
            {"feedback", {-1.0, 1.0}},
            {"delay", {0.0, 0.016}},
            {"wet", {0.0, 1.0}}
        }},
        {"flanger", {
            {"waveform", {0.0, 1.0}},
            {"phase", {-180.0, 180.0}},
            {"rate", {0.0, 10.0}},
            {"depth", {0.0, 1.0}},
            {"feedback", {-1.0, 1.0}},
            {"delay", {0.0, 0.004}},
            {"wet", {0.0, 1.0}}
        }},
        {"compressor", {
            {"enabled", {0.0, 1.0}},
            {"on", {0.0, 1.0}},
            {"makeup", {0.0, 4.0}},
            {"wet", {0.0, 1.0}}
        }},
        {"equalizer", {
            {"lowGain", {0.126, 7.943}},
            {"lowCutoff", {50.0, 800.0}},
            {"mid1Gain", {0.126, 7.943}},
            {"mid1Center", {100.0, 8000.0}},
            {"mid1Width", {0.01, 1.0}},
            {"mid2Gain", {0.126, 7.943}},
            {"mid2Center", {100.0, 8000.0}},
            {"mid2Width", {0.01, 1.0}},
            {"highGain", {0.126, 7.943}},
            {"highCutoff", {4000.0, 16000.0}},
            {"wet", {0.0, 1.0}}
        }},
        {"distortion", {
            {"edge", {0.0, 1.0}},
            {"gain", {0.01, 1.0}},
            {"lowpassCutoff", {80.0, 24000.0}},
            {"eqCenter", {80.0, 24000.0}},
            {"eqBandwidth", {80.0, 24000.0}},
            {"wet", {0.0, 1.0}}
        }},
        {"ringmodulator", {
            {"frequency", {0.0, 8000.0}},
            {"highpassCutoff", {0.0, 24000.0}},
            {"waveform", {0.0, 1.0}},
            {"wet", {0.0, 1.0}}
        }},
        {"autowah", {
            {"attackTime", {0.0, 1.0}},
            {"releaseTime", {0.0, 1.0}},
            {"resonance", {2.0, 1000.0}},
            {"peakGain", {0.0, 1.0}},
            {"wet", {0.0, 1.0}}
        }}
    };
    return rules;
}

const std::unordered_map<std::string, ParamRules>& filterRules(){
    static const std::unordered_map<std::string, ParamRules> rules = {
        {"lowpass", {{"gain", {0.0, 1.0}}, {"gainHF", {0.0, 1.0}},
                     {"frequency", {10.0, 24000.0}}}},
        {"highpass", {{"gain", {0.0, 1.0}}, {"gainLF", {0.0, 1.0}},
                      {"frequency", {10.0, 24000.0}}}},
        {"bandpass", {{"gain", {0.0, 1.0}}, {"gainLF", {0.0, 1.0}},
                      {"gainHF", {0.0, 1.0}},
                      {"frequency", {10.0, 24000.0}}}}
    };
    return rules;
}

void addDiagnostic(
    std::vector<AudioPipelineDiagnostic>& diagnostics,
    AudioDiagnosticSeverity severity,
    const std::string& path,
    const std::string& message
){
    diagnostics.push_back(AudioPipelineDiagnostic{severity, path, message});
}

bool readNumber(
    const json& object,
    const char* key,
    const std::string& path,
    double& value,
    std::vector<AudioPipelineDiagnostic>& diagnostics
){
    if(!object.contains(key)){
        return true;
    }
    const json& field = object.at(key);
    if(!field.is_number() || !std::isfinite(field.get<double>())){
        addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, path, "must be a finite number");
        return false;
    }
    value = field.get<double>();
    return true;
}

bool readBool(
    const json& object,
    const char* key,
    const std::string& path,
    bool& value,
    std::vector<AudioPipelineDiagnostic>& diagnostics
){
    if(!object.contains(key)){
        return true;
    }
    const json& field = object.at(key);
    if(!field.is_boolean()){
        addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, path, "must be a boolean");
        return false;
    }
    value = field.get<bool>();
    return true;
}

void rejectUnknown(
    const json& object,
    const std::set<std::string>& allowed,
    const std::string& prefix,
    std::vector<AudioPipelineDiagnostic>& diagnostics
){
    for(auto it = object.begin(); it != object.end(); ++it){
        if(allowed.count(it.key()) == 0){
            addDiagnostic(
                diagnostics,
                AudioDiagnosticSeverity::Error,
                prefix.empty() ? it.key() : prefix + "." + it.key(),
                "unknown field"
            );
        }
    }
}

std::string joinPath(const std::string& prefix, const std::string& key){
    return prefix.empty() ? key : prefix + "." + key;
}

AudioPipeline parsePipelineDocument(
    const json& root,
    std::vector<AudioPipelineDiagnostic>& diagnostics
){
    AudioPipeline pipeline;
    if(!root.is_object()){
        addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "", "root must be a JSON object");
        return pipeline;
    }
    rejectUnknown(
        root,
        {"format", "version", "sampleRate", "maxVoices", "acoustics", "doppler", "buses"},
        "",
        diagnostics
    );
    if(root.contains("buses")){
        // Legacy bus mixing is gone. Accept and drop the field so existing
        // projects still open; routing now comes exclusively from the audio
        // graph stored in engine.json.
        addDiagnostic(
            diagnostics,
            AudioDiagnosticSeverity::Warning,
            "buses",
            "legacy audio buses are ignored; routing uses the audio graph"
        );
    }

    if(!root.contains("format") || !root.at("format").is_string()){
        addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "format", "must be a string");
    }else{
        pipeline.format = root.at("format").get<std::string>();
    }
    if(!root.contains("version") || !root.at("version").is_number_integer()){
        addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "version", "must be an integer");
    }else{
        pipeline.version = root.at("version").get<int>();
    }
    if(root.contains("sampleRate")){
        if(!root.at("sampleRate").is_number_integer()){
            addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "sampleRate", "must be an integer");
        }else{
            pipeline.sampleRate = root.at("sampleRate").get<int>();
        }
    }
    if(root.contains("maxVoices")){
        if(!root.at("maxVoices").is_number_integer()){
            addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "maxVoices", "must be an integer");
        }else{
            pipeline.maxVoices = root.at("maxVoices").get<int>();
        }
    }

    if(root.contains("acoustics")){
        const json& acoustics = root.at("acoustics");
        if(!acoustics.is_object()){
            addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "acoustics", "must be an object");
        }else{
            rejectUnknown(
                acoustics,
                {"quality", "maxDistance", "hrtf"},
                "acoustics",
                diagnostics
            );
            if(acoustics.contains("quality")){
                if(!acoustics.at("quality").is_string()){
                    addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "acoustics.quality", "must be a string");
                }else{
                    pipeline.acoustics.quality = acoustics.at("quality").get<std::string>();
                }
            }
            readNumber(acoustics, "maxDistance", "acoustics.maxDistance",
                       pipeline.acoustics.maxDistance, diagnostics);
            readBool(acoustics, "hrtf", "acoustics.hrtf",
                     pipeline.acoustics.hrtf, diagnostics);
        }
    }

    if(root.contains("doppler")){
        const json& doppler = root.at("doppler");
        if(!doppler.is_object()){
            addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "doppler", "must be an object");
        }else{
            rejectUnknown(
                doppler,
                {"enabled", "speedOfSound", "metersPerUnit", "maxShift"},
                "doppler",
                diagnostics
            );
            readBool(doppler, "enabled", "doppler.enabled", pipeline.doppler.enabled, diagnostics);
            readNumber(doppler, "speedOfSound", "doppler.speedOfSound",
                       pipeline.doppler.speedOfSound, diagnostics);
            readNumber(doppler, "metersPerUnit", "doppler.metersPerUnit",
                       pipeline.doppler.metersPerUnit, diagnostics);
            readNumber(doppler, "maxShift", "doppler.maxShift",
                       pipeline.doppler.maxShift, diagnostics);
        }
    }

    return pipeline;
}

} // namespace

std::vector<AudioPipelineDiagnostic> validateAudioEffectConfig(
    const AudioEffectConfig& effect,
    const std::string& path
){
    std::vector<AudioPipelineDiagnostic> diagnostics;
    const std::string type = lowerCopy(effect.type);
    const auto filterIt = filterRules().find(type);
    const auto effectIt = effectRules().find(type);
    if(filterIt == filterRules().end() && effectIt == effectRules().end()){
        addDiagnostic(
            diagnostics,
            AudioDiagnosticSeverity::Error,
            path + ".effect",
            "unsupported OpenAL EFX effect type \"" + effect.type + "\""
        );
        return diagnostics;
    }
    const ParamRules& rules = filterIt != filterRules().end()
        ? filterIt->second
        : effectIt->second;
    for(const auto& parameter : effect.params){
        const auto ruleIt = rules.find(parameter.first);
        if(ruleIt == rules.end()){
            addDiagnostic(
                diagnostics,
                AudioDiagnosticSeverity::Error,
                joinPath(path + ".params", parameter.first),
                "unsupported parameter for effect \"" + effect.type + "\""
            );
            continue;
        }
        const double value = parameter.second;
        if(!std::isfinite(value) ||
           value < ruleIt->second.minimum ||
           value > ruleIt->second.maximum){
            std::ostringstream message;
            message << "must be in [" << ruleIt->second.minimum
                    << ", " << ruleIt->second.maximum << "]";
            addDiagnostic(
                diagnostics,
                AudioDiagnosticSeverity::Error,
                joinPath(path + ".params", parameter.first),
                message.str()
            );
        }
    }
    if(filterIt != filterRules().end() &&
       effect.params.count("frequency") != 0){
        addDiagnostic(
            diagnostics,
            AudioDiagnosticSeverity::Warning,
            path + ".params.frequency",
            "classic OpenAL EFX filters expose gain parameters only; "
            "frequency is retained as a design hint"
        );
    }
    if(filterIt == filterRules().end() &&
       (type == "chorus" || type == "flanger" ||
        type == "ringmodulator") &&
       effect.params.count("waveform") != 0 &&
       effect.params.at("waveform") != 0.0 &&
       effect.params.at("waveform") != 1.0){
        addDiagnostic(
            diagnostics,
            AudioDiagnosticSeverity::Error,
            path + ".params.waveform",
            "must be 0, 1, \"sine\", or \"triangle\""
        );
    }
    return diagnostics;
}

AudioPipeline AudioPipeline::builtinDefault(){
    AudioPipeline pipeline;
    return pipeline;
}

bool parseAudioPipeline(
    const std::string& text,
    AudioPipeline& pipeline,
    std::vector<AudioPipelineDiagnostic>& diagnostics,
    const std::string& location
){
    diagnostics.clear();
    json root;
    try{
        root = json::parse(text);
    }catch(const std::exception& exception){
        addDiagnostic(
            diagnostics,
            AudioDiagnosticSeverity::Error,
            "",
            std::string("invalid JSON: ") + exception.what()
        );
        (void)location;
        return false;
    }
    AudioPipeline parsed = parsePipelineDocument(root, diagnostics);
    const std::vector<AudioPipelineDiagnostic> semantic = validateAudioPipeline(parsed);
    diagnostics.insert(diagnostics.end(), semantic.begin(), semantic.end());
    pipeline = std::move(parsed);
    return std::none_of(
        diagnostics.begin(),
        diagnostics.end(),
        [](const AudioPipelineDiagnostic& diagnostic){
            return diagnostic.severity == AudioDiagnosticSeverity::Error;
        }
    );
}

bool loadAudioPipelineFile(
    const std::filesystem::path& path,
    AudioPipeline& pipeline,
    std::vector<AudioPipelineDiagnostic>& diagnostics,
    const std::string& location
){
    diagnostics.clear();
    std::ifstream stream(path, std::ios::binary);
    if(!stream){
        addDiagnostic(
            diagnostics,
            AudioDiagnosticSeverity::Warning,
            "",
            "audio pipeline file is missing; using the built-in pipeline"
        );
        (void)location;
        return false;
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    if(!stream.good() && !stream.eof()){
        addDiagnostic(
            diagnostics,
            AudioDiagnosticSeverity::Warning,
            "",
            "audio pipeline file cannot be read; using the built-in pipeline"
        );
        return false;
    }
    return parseAudioPipeline(buffer.str(), pipeline, diagnostics, location);
}

std::vector<AudioPipelineDiagnostic> validateAudioPipeline(const AudioPipeline& pipeline){
    std::vector<AudioPipelineDiagnostic> diagnostics;
    if(pipeline.format != "engineg.audiopipeline"){
        addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "format",
                      "expected \"engineg.audiopipeline\"");
    }
    if(pipeline.version != 1){
        addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "version",
                      "unsupported version " + std::to_string(pipeline.version));
    }
    if(pipeline.sampleRate < 8000 || pipeline.sampleRate > 192000){
        addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "sampleRate",
                      "must be between 8000 and 192000");
    }
    if(pipeline.maxVoices < 1 || pipeline.maxVoices > 1024){
        addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "maxVoices",
                      "must be between 1 and 1024");
    }
    if(pipeline.acoustics.quality != "off" &&
       pipeline.acoustics.quality != "low" &&
       pipeline.acoustics.quality != "medium" &&
       pipeline.acoustics.quality != "high"){
        addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "acoustics.quality",
                      "must be one of \"off\", \"low\", \"medium\", \"high\"");
    }
    if(!(pipeline.acoustics.maxDistance > 0.0) ||
       !std::isfinite(pipeline.acoustics.maxDistance)){
        addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "acoustics.maxDistance",
                      "must be greater than zero");
    }
    if(!(pipeline.doppler.speedOfSound > 0.0) ||
       !std::isfinite(pipeline.doppler.speedOfSound)){
        addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "doppler.speedOfSound",
                      "must be greater than zero");
    }
    if(!(pipeline.doppler.metersPerUnit > 0.0) ||
       !std::isfinite(pipeline.doppler.metersPerUnit)){
        addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "doppler.metersPerUnit",
                      "must be greater than zero");
    }
    if(!(pipeline.doppler.maxShift >= 0.0 && pipeline.doppler.maxShift < 1.0) ||
       !std::isfinite(pipeline.doppler.maxShift)){
        addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "doppler.maxShift",
                      "must be in [0, 1)");
    }

    return diagnostics;
}

std::string serializeAudioPipeline(const AudioPipeline& pipeline){
    json root;
    root["format"] = pipeline.format;
    root["version"] = pipeline.version;
    root["sampleRate"] = pipeline.sampleRate;
    root["maxVoices"] = pipeline.maxVoices;

    json acoustics;
    acoustics["quality"] = pipeline.acoustics.quality;
    acoustics["maxDistance"] = pipeline.acoustics.maxDistance;
    acoustics["hrtf"] = pipeline.acoustics.hrtf;
    root["acoustics"] = std::move(acoustics);

    json doppler;
    doppler["enabled"] = pipeline.doppler.enabled;
    doppler["speedOfSound"] = pipeline.doppler.speedOfSound;
    doppler["metersPerUnit"] = pipeline.doppler.metersPerUnit;
    doppler["maxShift"] = pipeline.doppler.maxShift;
    root["doppler"] = std::move(doppler);

    return root.dump(4, ' ', false) + "\n";
}
