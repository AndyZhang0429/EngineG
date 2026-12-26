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

constexpr int kMaximumAuxiliarySends = 4;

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

bool parseEffectValue(const json& value, double& out){
    if(value.is_boolean()){
        out = value.get<bool>() ? 1.0 : 0.0;
        return true;
    }
    if(value.is_number()){
        out = value.get<double>();
        return std::isfinite(out);
    }
    if(value.is_string() && value.get<std::string>() == "triangle"){
        out = 1.0;
        return true;
    }
    if(value.is_string() && value.get<std::string>() == "sine"){
        out = 0.0;
        return true;
    }
    return false;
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

void parseEffects(
    const json& value,
    const std::string& prefix,
    std::vector<AudioEffectConfig>& effects,
    std::vector<AudioPipelineDiagnostic>& diagnostics
){
    if(!value.is_array()){
        addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, prefix, "must be an array");
        return;
    }
    for(std::size_t index = 0; index < value.size(); ++index){
        const std::string path = prefix + "[" + std::to_string(index) + "]";
        const json& entry = value[index];
        if(!entry.is_object()){
            addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, path, "must be an object");
            continue;
        }
        AudioEffectConfig effect;
        if(!entry.contains("type") || !entry.at("type").is_string()){
            addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, path + ".type", "must be a string");
            continue;
        }
        effect.type = lowerCopy(entry.at("type").get<std::string>());
        const auto typeIt = effectRules().find(effect.type);
        const auto filterIt = filterRules().find(effect.type);
        if(typeIt == effectRules().end() && filterIt == filterRules().end()){
            addDiagnostic(
                diagnostics,
                AudioDiagnosticSeverity::Error,
                path + ".type",
                "unsupported OpenAL EFX effect type '" + effect.type + "'"
            );
            continue;
        }
        for(auto it = entry.begin(); it != entry.end(); ++it){
            if(it.key() == "type"){
                continue;
            }
            double parsed = 0.0;
            const std::string paramPath = joinPath(path, it.key());
            if(!parseEffectValue(it.value(), parsed)){
                addDiagnostic(
                    diagnostics,
                    AudioDiagnosticSeverity::Error,
                    paramPath,
                    "must be a finite number, boolean, or waveform name"
                );
                continue;
            }
            effect.params[it.key()] = parsed;
        }
        effects.push_back(std::move(effect));
    }
}

void parseSends(
    const json& value,
    const std::string& prefix,
    std::vector<AudioSendConfig>& sends,
    std::vector<AudioPipelineDiagnostic>& diagnostics
){
    if(!value.is_array()){
        addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, prefix, "must be an array");
        return;
    }
    for(std::size_t index = 0; index < value.size(); ++index){
        const std::string path = prefix + "[" + std::to_string(index) + "]";
        const json& entry = value[index];
        if(!entry.is_object()){
            addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, path, "must be an object");
            continue;
        }
        rejectUnknown(entry, {"bus", "gain"}, path, diagnostics);
        AudioSendConfig send;
        if(!entry.contains("bus") || !entry.at("bus").is_string()){
            addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, path + ".bus", "must be a string");
        }else{
            send.bus = entry.at("bus").get<std::string>();
        }
        readNumber(entry, "gain", path + ".gain", send.gain, diagnostics);
        sends.push_back(std::move(send));
    }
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

    if(root.contains("buses")){
        const json& buses = root.at("buses");
        if(!buses.is_array()){
            addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "buses", "must be an array");
        }else{
            for(std::size_t index = 0; index < buses.size(); ++index){
                const std::string path = "buses[" + std::to_string(index) + "]";
                const json& entry = buses[index];
                if(!entry.is_object()){
                    addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, path, "must be an object");
                    continue;
                }
                rejectUnknown(entry, {"name", "parent", "gain", "effects", "sends"}, path, diagnostics);
                AudioBusConfig bus;
                if(!entry.contains("name") || !entry.at("name").is_string()){
                    addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, path + ".name", "must be a string");
                }else{
                    bus.name = entry.at("name").get<std::string>();
                }
                if(entry.contains("parent")){
                    if(!entry.at("parent").is_string()){
                        addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, path + ".parent", "must be a string");
                    }else{
                        bus.parent = entry.at("parent").get<std::string>();
                    }
                }
                readNumber(entry, "gain", path + ".gain", bus.gain, diagnostics);
                if(entry.contains("effects")){
                    parseEffects(entry.at("effects"), path + ".effects", bus.effects, diagnostics);
                }
                if(entry.contains("sends")){
                    parseSends(entry.at("sends"), path + ".sends", bus.sends, diagnostics);
                }
                pipeline.buses.push_back(std::move(bus));
            }
        }
    }
    return pipeline;
}

} // namespace

bool isAudioFilterEffect(const std::string& type){
    const std::string normalized = lowerCopy(type);
    return filterRules().count(normalized) != 0;
}

bool isValidAudioBusName(const std::string& name){
    return !name.empty() && name != "Master";
}

AudioPipeline AudioPipeline::builtinDefault(){
    AudioPipeline pipeline;
    for(const char* name : {"SFX", "Music", "Voice", "UI"}){
        AudioBusConfig bus;
        bus.name = name;
        bus.parent = "Master";
        bus.gain = (std::string(name) == "Music") ? 0.70 : 1.0;
        pipeline.buses.push_back(std::move(bus));
    }
    return pipeline;
}

const AudioBusConfig* AudioPipeline::findBus(const std::string& name) const{
    for(const AudioBusConfig& bus : buses){
        if(bus.name == name){
            return &bus;
        }
    }
    return nullptr;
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

    std::unordered_map<std::string, std::size_t> busIndex;
    for(std::size_t index = 0; index < pipeline.buses.size(); ++index){
        const AudioBusConfig& bus = pipeline.buses[index];
        const std::string prefix = "buses[" + std::to_string(index) + "]";
        if(!isValidAudioBusName(bus.name)){
            addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, prefix + ".name",
                          "must be non-empty and must not be \"Master\"");
        }else if(!busIndex.emplace(bus.name, index).second){
            addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, prefix + ".name",
                          "duplicate bus name \"" + bus.name + "\"");
        }
        if(!std::isfinite(bus.gain) || bus.gain < 0.0 || bus.gain > 4.0){
            addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, prefix + ".gain",
                          "must be in [0, 4]");
        }
        if(bus.parent == bus.name && !bus.name.empty()){
            addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, prefix + ".parent",
                          "a bus cannot be its own parent");
        }
        int filterCount = 0;
        int effectCount = 0;
        for(std::size_t effectIndex = 0; effectIndex < bus.effects.size(); ++effectIndex){
            const AudioEffectConfig& effect = bus.effects[effectIndex];
            const std::string effectPath = prefix + ".effects[" + std::to_string(effectIndex) + "]";
            const auto filterIt = filterRules().find(effect.type);
            const auto effectIt = effectRules().find(effect.type);
            if(filterIt == filterRules().end() && effectIt == effectRules().end()){
                addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, effectPath + ".type",
                              "unsupported OpenAL EFX effect type \"" + effect.type + "\"");
                continue;
            }
            const ParamRules& rules = (filterIt != filterRules().end())
                ? filterIt->second : effectIt->second;
            for(const auto& parameter : effect.params){
                const auto ruleIt = rules.find(parameter.first);
                if(ruleIt == rules.end()){
                    addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error,
                                  joinPath(effectPath, parameter.first),
                                  "unsupported parameter for effect \"" + effect.type + "\"");
                    continue;
                }
                const double value = parameter.second;
                if(!std::isfinite(value) ||
                   value < ruleIt->second.minimum ||
                   value > ruleIt->second.maximum){
                    std::ostringstream message;
                    message << "must be in [" << ruleIt->second.minimum
                            << ", " << ruleIt->second.maximum << "]";
                    addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error,
                                  joinPath(effectPath, parameter.first), message.str());
                }
            }
            if(filterIt != filterRules().end()){
                ++filterCount;
                if(effect.params.count("frequency") != 0){
                    addDiagnostic(
                        diagnostics,
                        AudioDiagnosticSeverity::Warning,
                        effectPath + ".frequency",
                        "classic OpenAL EFX filters expose gain parameters only; "
                        "frequency is retained as a design hint"
                    );
                }
            }else{
                ++effectCount;
                if((effect.type == "chorus" || effect.type == "flanger" ||
                    effect.type == "ringmodulator") &&
                   effect.params.count("waveform") != 0 &&
                   effect.params.at("waveform") != 0.0 &&
                   effect.params.at("waveform") != 1.0){
                    addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error,
                                  effectPath + ".waveform", "must be 0, 1, \"sine\", or \"triangle\"");
                }
            }
        }
        if(filterCount > 1){
            addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, prefix + ".effects",
                          "at most one filter effect can be applied to a bus");
        }
        if(effectCount > 1){
            addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, prefix + ".effects",
                          "at most one EFX effect slot can be applied to a bus");
        }
        for(std::size_t sendIndex = 0; sendIndex < bus.sends.size(); ++sendIndex){
            const AudioSendConfig& send = bus.sends[sendIndex];
            const std::string sendPath = prefix + ".sends[" + std::to_string(sendIndex) + "]";
            if(!std::isfinite(send.gain) || send.gain < 0.0 || send.gain > 4.0){
                addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, sendPath + ".gain",
                              "must be in [0, 4]");
            }
            if(send.bus == "Master"){
                addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, sendPath + ".bus",
                              "cannot send to the implicit Master bus");
            }else if(busIndex.count(send.bus) == 0){
                // Forward references are checked below once every bus exists.
            }
        }
    }

    for(std::size_t index = 0; index < pipeline.buses.size(); ++index){
        const AudioBusConfig& bus = pipeline.buses[index];
        const std::string prefix = "buses[" + std::to_string(index) + "]";
        if(bus.parent != "Master" && busIndex.count(bus.parent) == 0){
            addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, prefix + ".parent",
                          "unknown bus \"" + bus.parent + "\"");
        }
        for(std::size_t sendIndex = 0; sendIndex < bus.sends.size(); ++sendIndex){
            const std::string sendPath = prefix + ".sends[" + std::to_string(sendIndex) + "]";
            const std::string& target = bus.sends[sendIndex].bus;
            if(target != "Master" && busIndex.count(target) == 0){
                addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, sendPath + ".bus",
                              "unknown bus \"" + target + "\"");
            }
            if(target == bus.name){
                addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, sendPath + ".bus",
                              "a bus cannot send to itself");
            }
        }
    }

    // Cycle detection over parent + send edges. Master has no outgoing edges.
    auto busName = [&pipeline](std::size_t index) -> std::string{
        return pipeline.buses[index].name;
    };
    std::unordered_set<std::string> visiting;
    std::unordered_set<std::string> visited;
    bool cycleFound = false;
    const auto visit = [&](auto&& self, const std::string& name) -> void {
        if(cycleFound || name == "Master" || busIndex.count(name) == 0){
            return;
        }
        if(visited.count(name) != 0){
            return;
        }
        if(!visiting.insert(name).second){
            return;
        }
        const AudioBusConfig& bus = pipeline.buses[busIndex.at(name)];
        if(!bus.parent.empty()){
            if(visiting.count(bus.parent) != 0){
                cycleFound = true;
                addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "buses",
                              "audio bus routing contains a cycle involving \"" + name + "\"");
                visiting.erase(name);
                return;
            }
            self(self, bus.parent);
        }
        for(const AudioSendConfig& send : bus.sends){
            if(visiting.count(send.bus) != 0){
                cycleFound = true;
                addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, "buses",
                              "audio bus routing contains a cycle involving \"" + name + "\"");
                visiting.erase(name);
                return;
            }
            self(self, send.bus);
        }
        visiting.erase(name);
        visited.insert(name);
    };
    for(std::size_t index = 0; index < pipeline.buses.size() && !cycleFound; ++index){
        visit(visit, busName(index));
    }

    // EFX representability along each source route.
    for(std::size_t index = 0; index < pipeline.buses.size(); ++index){
        const AudioBusConfig& bus = pipeline.buses[index];
        const std::string prefix = "buses[" + std::to_string(index) + "]";
        std::size_t filterCount = 0;
        std::size_t effectSends = 0;
        std::string current = bus.name;
        std::unordered_set<std::string> seen;
        while(current != "Master" && seen.insert(current).second &&
              busIndex.count(current) != 0){
            const AudioBusConfig& routeBus = pipeline.buses[busIndex.at(current)];
            for(const AudioEffectConfig& effect : routeBus.effects){
                if(isAudioFilterEffect(effect.type)){
                    ++filterCount;
                }else{
                    ++effectSends;
                }
            }
            current = routeBus.parent;
        }
        if(filterCount > 1){
            addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, prefix,
                          "bus route applies more than one filter; OpenAL EFX sources "
                          "have only one direct filter");
        }
        const std::size_t totalSends = effectSends + bus.sends.size();
        if(totalSends > static_cast<std::size_t>(kMaximumAuxiliarySends)){
            addDiagnostic(diagnostics, AudioDiagnosticSeverity::Error, prefix,
                          "bus route requires more than 4 auxiliary sends");
        }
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

    json buses = json::array();
    for(const AudioBusConfig& bus : pipeline.buses){
        json entry;
        entry["name"] = bus.name;
        entry["parent"] = bus.parent;
        entry["gain"] = bus.gain;
        json effects = json::array();
        for(const AudioEffectConfig& effect : bus.effects){
            json effectJson;
            effectJson["type"] = effect.type;
            for(const auto& parameter : effect.params){
                effectJson[parameter.first] = parameter.second;
            }
            effects.push_back(std::move(effectJson));
        }
        entry["effects"] = std::move(effects);
        json sends = json::array();
        for(const AudioSendConfig& send : bus.sends){
            json sendJson;
            sendJson["bus"] = send.bus;
            sendJson["gain"] = send.gain;
            sends.push_back(std::move(sendJson));
        }
        entry["sends"] = std::move(sends);
        buses.push_back(std::move(entry));
    }
    root["buses"] = std::move(buses);
    return root.dump(4, ' ', false) + "\n";
}
