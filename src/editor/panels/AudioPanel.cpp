// Dockable audio pipeline editor (Assets/Audio/pipeline.json).
#include "Editor.hpp"
#include "EditorShared.hpp"

#include <engine/audio/AudioControl.hpp>

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <system_error>
#include <vector>

namespace editor {

namespace {

const std::vector<std::string>& audioEffectTypeNames(){
    static const std::vector<std::string> names = {
        "lowpass", "highpass", "bandpass",
        "reverb", "echo", "chorus", "flanger", "compressor",
        "equalizer", "distortion", "ringmodulator", "autowah"
    };
    return names;
}

std::map<std::string, double> defaultEffectParams(const std::string& type){
    if(type == "lowpass"){
        return {{"gain", 1.0}, {"gainHF", 1.0}};
    }
    if(type == "highpass"){
        return {{"gain", 1.0}, {"gainLF", 1.0}};
    }
    if(type == "bandpass"){
        return {{"gain", 1.0}, {"gainLF", 1.0}, {"gainHF", 1.0}};
    }
    if(type == "reverb"){
        return {{"room", 0.6}, {"damping", 0.5}, {"decayTime", 1.5}, {"wet", 1.0}};
    }
    if(type == "echo"){
        return {{"delay", 0.1}, {"lrDelay", 0.1}, {"damping", 0.5},
                {"feedback", 0.5}, {"spread", -1.0}, {"wet", 0.5}};
    }
    if(type == "chorus"){
        return {{"rate", 1.1}, {"depth", 0.1}, {"feedback", 0.25},
                {"delay", 0.016}, {"wet", 0.5}};
    }
    if(type == "flanger"){
        return {{"rate", 0.27}, {"depth", 1.0}, {"feedback", 0.0},
                {"delay", 0.002}, {"wet", 0.5}};
    }
    if(type == "compressor"){
        return {{"enabled", 1.0}, {"makeup", 1.0}, {"wet", 1.0}};
    }
    if(type == "equalizer"){
        return {{"lowGain", 1.0}, {"highGain", 1.0}, {"wet", 1.0}};
    }
    if(type == "distortion"){
        return {{"edge", 0.2}, {"gain", 0.05}, {"wet", 0.5}};
    }
    if(type == "ringmodulator"){
        return {{"frequency", 440.0}, {"highpassCutoff", 800.0},
                {"waveform", 0.0}, {"wet", 0.5}};
    }
    if(type == "autowah"){
        return {{"attackTime", 0.06}, {"releaseTime", 0.6},
                {"resonance", 1000.0}, {"peakGain", 1.0}, {"wet", 0.5}};
    }
    return {};
}

bool audioPipelineAssetPath(
    const std::filesystem::path& projectRoot,
    const std::string& asset,
    std::filesystem::path& fullPath,
    std::string& error
){
    fullPath.clear();
    error.clear();
    if(asset.empty()){
        error = "Audio pipeline path is empty.";
        return false;
    }
    const std::filesystem::path relative = std::filesystem::u8path(asset);
    if(relative.is_absolute() || relative.has_root_name()){
        error = "Audio pipeline path must stay inside Assets/.";
        return false;
    }
    for(const std::filesystem::path& component : relative){
        if(component == ".."){
            error = "Audio pipeline path must stay inside Assets/.";
            return false;
        }
    }
    fullPath = projectRoot / "Assets" / relative;
    return true;
}

std::string uniqueBusName(const AudioPipeline& pipeline){
    for(int suffix = 0; ; ++suffix){
        const std::string candidate = suffix == 0
            ? std::string("Bus")
            : "Bus" + std::to_string(suffix);
        bool used = false;
        for(const AudioBusConfig& bus : pipeline.buses){
            if(bus.name == candidate){
                used = true;
                break;
            }
        }
        if(!used){
            return candidate;
        }
    }
}

} // namespace

void EditorApp::drawAudioPanel(){
    ImGui::Begin(
        uiTitle("engineg.panel.audio.title").c_str(),
        nullptr,
        ImGuiWindowFlags_NoCollapse
    );

    if(!session_.isOpen()){
        audioPanelInitialized_ = false;
        audioPanelDirty_ = false;
        audioPanelStatus_.clear();
        ImGui::End();
        return;
    }

    Project& project = session_.project();
    const std::filesystem::path projectRoot = session_.root();
    const std::string asset = project.data.engine.audio.pipeline;
    std::filesystem::path fullPath;
    std::string pathError;
    const bool pathValid = audioPipelineAssetPath(
        projectRoot, asset, fullPath, pathError
    );

    const auto loadPipeline = [&](){
        audioPanelDiagnostics_.clear();
        audioPanelStatus_.clear();
        audioPanelDirty_ = false;
        if(!pathValid){
            audioPanelPipeline_ = AudioPipeline::builtinDefault();
            audioPanelDiagnostics_.push_back(AudioPipelineDiagnostic{
                AudioDiagnosticSeverity::Error, "engine.audio.pipeline", pathError
            });
            audioPanelStatus_ = pathError;
        }else{
            std::error_code fileError;
            if(std::filesystem::is_regular_file(fullPath, fileError)){
                AudioPipeline parsed;
                loadAudioPipelineFile(
                    fullPath,
                    parsed,
                    audioPanelDiagnostics_,
                    "Assets/" + asset
                );
                audioPanelPipeline_ = std::move(parsed);
            }else{
                audioPanelPipeline_ = AudioPipeline::builtinDefault();
                audioPanelDiagnostics_.push_back(AudioPipelineDiagnostic{
                    AudioDiagnosticSeverity::Warning,
                    "Assets/" + asset,
                    "pipeline file is missing; built-in defaults loaded"
                });
                audioPanelStatus_ = Strings::getString(
                    "engineg.audio.status.missing"
                );
                audioPanelDirty_ = true;
            }
        }
        audioPanelInitialized_ = true;
        audioPanelLoadedRoot_ = projectRoot;
        audioPanelLoadedAsset_ = asset;
    };

    if(!audioPanelInitialized_ ||
       audioPanelLoadedRoot_ != projectRoot ||
       audioPanelLoadedAsset_ != asset){
        loadPipeline();
    }

    bool edited = false;

    ImGui::TextWrapped(
        "%s: %s",
        Strings::getString("engineg.audio.pipeline").c_str(),
        asset.c_str()
    );
    if(audioPanelDirty_){
        ImGui::SameLine();
        ImGui::TextColored(
            ImVec4(1.0f, 0.78f, 0.35f, 1.0f),
            "%s",
            Strings::getString("engineg.project.unsaved_changes").c_str()
        );
    }
    if(ImGui::Button(Strings::getString("engineg.audio.reload").c_str())){
        loadPipeline();
    }
    ImGui::SameLine();
    if(ImGui::Button(Strings::getString("engineg.audio.save_apply").c_str())){
        if(!pathValid){
            audioPanelStatus_ = pathError;
        }else{
            audioPanelDiagnostics_ = validateAudioPipeline(audioPanelPipeline_);
            bool hasErrors = false;
            for(const AudioPipelineDiagnostic& diagnostic : audioPanelDiagnostics_){
                if(diagnostic.severity == AudioDiagnosticSeverity::Error){
                    hasErrors = true;
                    break;
                }
            }
            std::error_code fileError;
            std::filesystem::create_directories(fullPath.parent_path(), fileError);
            std::filesystem::path temporary = fullPath;
            temporary += ".tmp";
            bool written = false;
            {
                std::ofstream stream(
                    temporary,
                    std::ios::binary | std::ios::trunc
                );
                if(stream){
                    const std::string text =
                        serializeAudioPipeline(audioPanelPipeline_);
                    stream.write(
                        text.data(),
                        static_cast<std::streamsize>(text.size())
                    );
                    stream.flush();
                    written = stream.good();
                }
            }
            std::string writeError;
            if(written){
                written = engineg::platform::replaceFileAtomically(
                    temporary,
                    fullPath,
                    writeError
                );
            }else{
                writeError = "cannot write audio pipeline file";
            }
            if(!written){
                std::filesystem::remove(temporary, fileError);
                audioPanelStatus_ = Strings::format(
                    "engineg.audio.status.save_failed",
                    writeError
                );
            }else{
                audioPanelDirty_ = false;
                audioPanelLoadedRoot_ = projectRoot;
                audioPanelLoadedAsset_ = asset;
                if(hasErrors){
                    audioPanelStatus_ = Strings::getString(
                        "engineg.audio.status.saved_invalid"
                    );
                }else{
                    // Recreate the audio part with the new pipeline. This is
                    // the same path used when preview roots change.
                    engine_.reloadSceneAssets();
                    audioPanelStatus_ = Strings::getString(
                        "engineg.audio.status.saved"
                    );
                }
            }
        }
    }
    ImGui::SameLine();
    if(ImGui::Button(Strings::getString("engineg.audio.load_builtin").c_str())){
        audioPanelPipeline_ = AudioPipeline::builtinDefault();
        audioPanelDirty_ = true;
        edited = true;
        audioPanelStatus_ = Strings::getString(
            "engineg.audio.status.builtin_loaded"
        );
    }
    if(!audioPanelStatus_.empty()){
        ImGui::TextWrapped("%s", audioPanelStatus_.c_str());
    }
    ImGui::Text(
        "%s",
        Strings::format(
            "engineg.audio.active_voices",
            engine_.audio().activeVoiceCount(),
            audioPanelPipeline_.maxVoices
        ).c_str()
    );
    ImGui::SameLine();
    ImGui::Text(
        "%s %s",
        Strings::getString("engineg.audio.preview_state").c_str(),
        Strings::getString(
            audioPreview_ ? "engineg.audio.preview_on" : "engineg.audio.preview_off"
        ).c_str()
    );

    if(ImGui::CollapsingHeader(
           Strings::getString("engineg.audio.global").c_str(),
           ImGuiTreeNodeFlags_DefaultOpen
       )){
        ImGui::Indent();
        edited |= ImGui::DragInt(
            Strings::getString("engineg.audio.max_voices").c_str(),
            &audioPanelPipeline_.maxVoices,
            0.5f,
            1,
            1024
        );
        edited |= ImGui::DragInt(
            Strings::getString("engineg.audio.sample_rate").c_str(),
            &audioPanelPipeline_.sampleRate,
            100.0f,
            8000,
            192000
        );
        const char* qualityItems[] = {"off", "low", "medium", "high"};
        int qualityIndex = 2;
        for(int index = 0; index < 4; ++index){
            if(audioPanelPipeline_.acoustics.quality == qualityItems[index]){
                qualityIndex = index;
                break;
            }
        }
        if(ImGui::Combo(
               Strings::getString("engineg.audio.acoustics_quality").c_str(),
               &qualityIndex,
               qualityItems,
               4
           )){
            audioPanelPipeline_.acoustics.quality = qualityItems[qualityIndex];
            edited = true;
        }
        edited |= ImGui::Checkbox(
            Strings::getString("engineg.audio.hrtf").c_str(),
            &audioPanelPipeline_.acoustics.hrtf
        );
        float maxDistance = static_cast<float>(
            audioPanelPipeline_.acoustics.maxDistance
        );
        if(ImGui::DragFloat(
               Strings::getString("engineg.audio.acoustics_max_distance").c_str(),
               &maxDistance,
               0.5f,
               0.01f,
               100000.0f
           )){
            audioPanelPipeline_.acoustics.maxDistance = maxDistance;
            edited = true;
        }
        edited |= ImGui::Checkbox(
            Strings::getString("engineg.audio.doppler_enabled").c_str(),
            &audioPanelPipeline_.doppler.enabled
        );
        float speedOfSound = static_cast<float>(
            audioPanelPipeline_.doppler.speedOfSound
        );
        if(ImGui::DragFloat(
               Strings::getString("engineg.audio.speed_of_sound").c_str(),
               &speedOfSound,
               1.0f,
               1.0f,
               100000.0f
           )){
            audioPanelPipeline_.doppler.speedOfSound = speedOfSound;
            edited = true;
        }
        float metersPerUnit = static_cast<float>(
            audioPanelPipeline_.doppler.metersPerUnit
        );
        if(ImGui::DragFloat(
               Strings::getString("engineg.audio.meters_per_unit").c_str(),
               &metersPerUnit,
               0.01f,
               0.001f,
               1000.0f
           )){
            audioPanelPipeline_.doppler.metersPerUnit = metersPerUnit;
            edited = true;
        }
        float maxShift = static_cast<float>(audioPanelPipeline_.doppler.maxShift);
        if(ImGui::SliderFloat(
               Strings::getString("engineg.audio.max_shift").c_str(),
               &maxShift,
               0.0f,
               0.99f,
               "%.2f"
           )){
            audioPanelPipeline_.doppler.maxShift = maxShift;
            edited = true;
        }
        ImGui::Unindent();
    }

    if(ImGui::CollapsingHeader(
           Strings::getString("engineg.audio.buses").c_str(),
           ImGuiTreeNodeFlags_DefaultOpen
       )){
        ImGui::Indent();
        if(ImGui::Button(Strings::getString("engineg.audio.add_bus").c_str())){
            AudioBusConfig bus;
            bus.name = uniqueBusName(audioPanelPipeline_);
            bus.parent = "Master";
            bus.gain = 1.0;
            audioPanelPipeline_.buses.push_back(std::move(bus));
            edited = true;
        }
        ImGui::TextWrapped(
            "%s",
            Strings::getString("engineg.audio.constraint_hint").c_str()
        );

        bool removeBus = false;
        std::size_t removeBusIndex = 0;
        for(std::size_t busIndex = 0;
            busIndex < audioPanelPipeline_.buses.size();
            ++busIndex){
            AudioBusConfig& bus = audioPanelPipeline_.buses[busIndex];
            ImGui::PushID(static_cast<int>(busIndex));
            const std::string header = bus.name.empty()
                ? std::string("Bus")
                : bus.name;
            if(ImGui::CollapsingHeader(
                   header.c_str(),
                   ImGuiTreeNodeFlags_DefaultOpen
               )){
                ImGui::Indent();
                char name[128];
                std::snprintf(name, sizeof(name), "%s", bus.name.c_str());
                if(ImGui::InputText(
                       Strings::getString("engineg.audio.bus_name").c_str(),
                       name,
                       sizeof(name)
                   )){
                    bus.name = name;
                    edited = true;
                }

                std::vector<std::string> parentOptions;
                parentOptions.push_back("Master");
                for(std::size_t other = 0;
                    other < audioPanelPipeline_.buses.size();
                    ++other){
                    if(other != busIndex){
                        parentOptions.push_back(
                            audioPanelPipeline_.buses[other].name
                        );
                    }
                }
                int parentIndex = -1;
                for(std::size_t option = 0;
                    option < parentOptions.size();
                    ++option){
                    if(parentOptions[option] == bus.parent){
                        parentIndex = static_cast<int>(option);
                        break;
                    }
                }
                if(parentIndex < 0){
                    parentOptions.push_back(
                        bus.parent.empty() ? "(missing)" : bus.parent
                    );
                    parentIndex = static_cast<int>(parentOptions.size() - 1);
                }
                if(ImGui::BeginCombo(
                       Strings::getString("engineg.audio.bus_parent").c_str(),
                       parentOptions[static_cast<std::size_t>(parentIndex)].c_str()
                   )){
                    for(std::size_t option = 0;
                        option < parentOptions.size();
                        ++option){
                        if(ImGui::Selectable(
                               parentOptions[option].c_str(),
                               option == static_cast<std::size_t>(parentIndex)
                           )){
                            if(option != static_cast<std::size_t>(parentIndex)){
                                bus.parent = parentOptions[option];
                                edited = true;
                            }
                        }
                    }
                    ImGui::EndCombo();
                }

                float gain = static_cast<float>(bus.gain);
                if(ImGui::DragFloat(
                       Strings::getString("engineg.audio.bus_gain").c_str(),
                       &gain,
                       0.01f,
                       0.0f,
                       4.0f
                   )){
                    bus.gain = gain;
                    edited = true;
                }

                ImGui::SeparatorText(
                    Strings::getString("engineg.audio.bus_effects").c_str()
                );
                for(std::size_t effectIndex = 0;
                    effectIndex < bus.effects.size();
                    ++effectIndex){
                    AudioEffectConfig& effect = bus.effects[effectIndex];
                    ImGui::PushID(static_cast<int>(effectIndex));
                    std::vector<std::string> typeOptions = audioEffectTypeNames();
                    int typeIndex = -1;
                    for(std::size_t type = 0;
                        type < typeOptions.size();
                        ++type){
                        if(typeOptions[type] == effect.type){
                            typeIndex = static_cast<int>(type);
                            break;
                        }
                    }
                    if(typeIndex < 0){
                        typeOptions.push_back(effect.type);
                        typeIndex = static_cast<int>(typeOptions.size() - 1);
                    }
                    if(ImGui::BeginCombo(
                           Strings::getString(
                               "engineg.audio.effect_type"
                           ).c_str(),
                           typeOptions[static_cast<std::size_t>(typeIndex)].c_str()
                       )){
                        for(std::size_t type = 0;
                            type < typeOptions.size();
                            ++type){
                            if(ImGui::Selectable(
                                   typeOptions[type].c_str(),
                                   type == static_cast<std::size_t>(typeIndex)
                               )){
                                if(type != static_cast<std::size_t>(typeIndex)){
                                    effect.type = typeOptions[type];
                                    effect.params = defaultEffectParams(effect.type);
                                    edited = true;
                                }
                            }
                        }
                        ImGui::EndCombo();
                    }
                    for(auto& parameter : effect.params){
                        float value = static_cast<float>(parameter.second);
                        ImGui::PushID(parameter.first.c_str());
                        if(ImGui::DragFloat(
                               parameter.first.c_str(),
                               &value,
                               0.01f,
                               -100000.0f,
                               100000.0f
                           )){
                            parameter.second = value;
                            edited = true;
                        }
                        ImGui::PopID();
                    }
                    if(ImGui::Button(
                           Strings::getString(
                               "engineg.audio.remove_effect"
                           ).c_str()
                       )){
                        bus.effects.erase(
                            bus.effects.begin() + static_cast<std::ptrdiff_t>(effectIndex)
                        );
                        edited = true;
                        ImGui::PopID();
                        break;
                    }
                    ImGui::PopID();
                    ImGui::Separator();
                }
                if(ImGui::Button(
                       Strings::getString("engineg.audio.add_effect").c_str()
                   )){
                    ImGui::OpenPopup("##add-effect");
                }
                if(ImGui::BeginPopup("##add-effect")){
                    for(const std::string& type : audioEffectTypeNames()){
                        if(ImGui::MenuItem(type.c_str())){
                            AudioEffectConfig effect;
                            effect.type = type;
                            effect.params = defaultEffectParams(type);
                            bus.effects.push_back(std::move(effect));
                            edited = true;
                        }
                    }
                    ImGui::EndPopup();
                }

                ImGui::SeparatorText(
                    Strings::getString("engineg.audio.bus_sends").c_str()
                );
                std::vector<std::string> sendTargets;
                for(std::size_t other = 0;
                    other < audioPanelPipeline_.buses.size();
                    ++other){
                    if(other != busIndex){
                        sendTargets.push_back(
                            audioPanelPipeline_.buses[other].name
                        );
                    }
                }
                for(std::size_t sendIndex = 0;
                    sendIndex < bus.sends.size();
                    ++sendIndex){
                    AudioSendConfig& send = bus.sends[sendIndex];
                    ImGui::PushID(static_cast<int>(sendIndex));
                    std::vector<std::string> options = sendTargets;
                    int targetIndex = -1;
                    for(std::size_t option = 0;
                        option < options.size();
                        ++option){
                        if(options[option] == send.bus){
                            targetIndex = static_cast<int>(option);
                            break;
                        }
                    }
                    if(targetIndex < 0){
                        options.push_back(send.bus.empty()
                            ? std::string("(missing)") : send.bus);
                        targetIndex = static_cast<int>(options.size() - 1);
                    }
                    if(ImGui::BeginCombo(
                           Strings::getString(
                               "engineg.audio.send_target"
                           ).c_str(),
                           options[static_cast<std::size_t>(targetIndex)].c_str()
                       )){
                        for(std::size_t option = 0;
                            option < options.size();
                            ++option){
                            if(ImGui::Selectable(
                                   options[option].c_str(),
                                   option == static_cast<std::size_t>(targetIndex)
                               )){
                                if(option != static_cast<std::size_t>(targetIndex)){
                                    send.bus = options[option];
                                    edited = true;
                                }
                            }
                        }
                        ImGui::EndCombo();
                    }
                    float sendGain = static_cast<float>(send.gain);
                    if(ImGui::DragFloat(
                           Strings::getString(
                               "engineg.audio.send_gain"
                           ).c_str(),
                           &sendGain,
                           0.01f,
                           0.0f,
                           4.0f
                       )){
                        send.gain = sendGain;
                        edited = true;
                    }
                    if(ImGui::Button(
                           Strings::getString("engineg.audio.remove").c_str()
                       )){
                        bus.sends.erase(
                            bus.sends.begin() + static_cast<std::ptrdiff_t>(sendIndex)
                        );
                        edited = true;
                        ImGui::PopID();
                        break;
                    }
                    ImGui::PopID();
                }
                ImGui::BeginDisabled(sendTargets.empty());
                if(ImGui::Button(
                       Strings::getString("engineg.audio.add_send").c_str()
                   )){
                    AudioSendConfig send;
                    send.bus = sendTargets.front();
                    send.gain = 1.0;
                    bus.sends.push_back(std::move(send));
                    edited = true;
                }
                ImGui::EndDisabled();

                ImGui::Separator();
                if(ImGui::Button(
                       Strings::getString("engineg.audio.remove_bus").c_str()
                   )){
                    removeBus = true;
                    removeBusIndex = busIndex;
                }
                ImGui::Unindent();
            }
            ImGui::PopID();
            if(removeBus){
                break;
            }
        }
        if(removeBus && removeBusIndex < audioPanelPipeline_.buses.size()){
            const std::string removedName =
                audioPanelPipeline_.buses[removeBusIndex].name;
            audioPanelPipeline_.buses.erase(
                audioPanelPipeline_.buses.begin() +
                static_cast<std::ptrdiff_t>(removeBusIndex)
            );
            for(AudioBusConfig& other : audioPanelPipeline_.buses){
                if(other.parent == removedName){
                    other.parent = "Master";
                }
                other.sends.erase(
                    std::remove_if(
                        other.sends.begin(),
                        other.sends.end(),
                        [&](const AudioSendConfig& send){
                            return send.bus == removedName;
                        }
                    ),
                    other.sends.end()
                );
            }
            edited = true;
        }
        ImGui::Unindent();
    }

    if(edited){
        audioPanelDirty_ = true;
        audioPanelDiagnostics_ = validateAudioPipeline(audioPanelPipeline_);
    }

    ImGui::SeparatorText(
        Strings::getString("engineg.audio.diagnostics").c_str()
    );
    if(audioPanelDiagnostics_.empty()){
        ImGui::TextColored(
            ImVec4(0.55f, 0.86f, 0.56f, 1.0f),
            "%s",
            Strings::getString("engineg.audio.no_diagnostics").c_str()
        );
    }else{
        for(const AudioPipelineDiagnostic& diagnostic : audioPanelDiagnostics_){
            const bool isError =
                diagnostic.severity == AudioDiagnosticSeverity::Error;
            ImGui::PushStyleColor(
                ImGuiCol_Text,
                isError
                    ? ImVec4(1.0f, 0.46f, 0.46f, 1.0f)
                    : ImVec4(1.0f, 0.80f, 0.35f, 1.0f)
            );
            const std::string message =
                Strings::getString(
                    isError
                        ? "engineg.audio.diagnostic.error"
                        : "engineg.audio.diagnostic.warning"
                ) + ": " +
                (diagnostic.path.empty()
                    ? std::string()
                    : diagnostic.path + ": ") +
                diagnostic.message;
            ImGui::TextWrapped("%s", message.c_str());
            ImGui::PopStyleColor();
        }
    }

    ImGui::End();
}

} // namespace editor
