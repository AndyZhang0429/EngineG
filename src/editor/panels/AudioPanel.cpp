// Dockable audio pipeline editor. Both the audio node graph and the global
// audio settings live in Objects/engine.json and are saved with the project,
// mirroring the image pipeline editor.
#include "Editor.hpp"
#include "EditorShared.hpp"

#include <engine/audio/AudioControl.hpp>

#include <imgui.h>

#include <string>
#include <vector>

namespace editor {

namespace {

void drawAudioDiagnostics(
    const std::vector<AudioPipelineDiagnostic>& diagnostics
){
    ImGui::SeparatorText(
        Strings::getString("engineg.audio.diagnostics").c_str()
    );
    if(diagnostics.empty()){
        ImGui::TextColored(
            ImVec4(0.55f, 0.86f, 0.56f, 1.0f),
            "%s",
            Strings::getString("engineg.audio.no_diagnostics").c_str()
        );
        return;
    }
    for(const AudioPipelineDiagnostic& diagnostic : diagnostics){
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

} // namespace

void EditorApp::drawAudioPanel(){
    const bool open = ImGui::Begin(
        uiTitle("engineg.panel.audio.title").c_str(),
        nullptr,
        ImGuiWindowFlags_NoCollapse
    );
    if(!open){
        ImGui::End();
        return;
    }

    if(!session_.isOpen()){
        audioGraphPanel_.reset();
        ImGui::End();
        return;
    }

    Project& project = session_.project();
    AudioPipeline& settings = project.engine.audioPipeline;

    // The toolbar mirrors the image pipeline panel: Auto Layout / Fit. Both
    // graphs and settings are part of engine.json and saved with the project.
    if(ImGui::Button(
           Strings::getString("engineg.pipeline.auto_layout").c_str()
       )){
        audioPanelGraphMode_ = true;
        audioGraphPanel_.requestAutoLayout();
    }
    ImGui::SameLine();
    if(ImGui::Button(Strings::getString("engineg.pipeline.fit").c_str())){
        audioPanelGraphMode_ = true;
        audioGraphPanel_.requestFit();
    }
    ImGui::SameLine();
    ImGui::TextDisabled(
        "%s",
        Strings::getString("engineg.audio.graph.toolbar_hint").c_str()
    );
    if(ImGui::RadioButton(
           Strings::getString("engineg.audio.graph.tab_nodes").c_str(),
           audioPanelGraphMode_
       )){
        audioPanelGraphMode_ = true;
    }
    ImGui::SameLine();
    if(ImGui::RadioButton(
           Strings::getString("engineg.audio.graph.tab_settings").c_str(),
           !audioPanelGraphMode_
       )){
        audioPanelGraphMode_ = false;
    }
    ImGui::Text(
        "%s",
        Strings::format(
            "engineg.audio.active_voices",
            engine_.audio().activeVoiceCount(),
            settings.maxVoices
        ).c_str()
    );
    ImGui::SameLine();
    ImGui::TextDisabled(
        "%s",
        Strings::getString("engineg.audio.preview_only_in_game").c_str()
    );
    if(!engine_.audio().available()){
        ImGui::TextColored(
            ImVec4(1.0f, 0.55f, 0.35f, 1.0f),
            "%s",
            Strings::getString(
                "engineg.audio.device_unavailable"
            ).c_str()
        );
    }

    std::vector<AudioPipelineDiagnostic> diagnostics =
        validateAudioPipeline(settings);

    ImGui::Separator();

    if(audioPanelGraphMode_){
        if(!diagnostics.empty()){
            drawAudioDiagnostics(diagnostics);
        }
        audioGraphPanel_.draw(project, [this](){
            markStructureModified();
        });
        ImGui::End();
        return;
    }

    ImGui::TextDisabled(
        "%s",
        Strings::getString(
            "engineg.audio.settings_autosave_hint"
        ).c_str()
    );

    bool edited = false;
    if(ImGui::CollapsingHeader(
           Strings::getString("engineg.audio.global").c_str(),
           ImGuiTreeNodeFlags_DefaultOpen
       )){
        ImGui::Indent();
        edited |= ImGui::DragInt(
            Strings::getString("engineg.audio.max_voices").c_str(),
            &settings.maxVoices,
            0.5f,
            1,
            1024
        );
        edited |= ImGui::DragInt(
            Strings::getString("engineg.audio.sample_rate").c_str(),
            &settings.sampleRate,
            100.0f,
            8000,
            192000
        );
        const char* qualityItems[] = {"off", "low", "medium", "high"};
        int qualityIndex = 2;
        for(int index = 0; index < 4; ++index){
            if(settings.acoustics.quality == qualityItems[index]){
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
            settings.acoustics.quality = qualityItems[qualityIndex];
            edited = true;
        }
        edited |= ImGui::Checkbox(
            Strings::getString("engineg.audio.hrtf").c_str(),
            &settings.acoustics.hrtf
        );
        float maxDistance = static_cast<float>(
            settings.acoustics.maxDistance
        );
        if(ImGui::DragFloat(
               Strings::getString("engineg.audio.acoustics_max_distance").c_str(),
               &maxDistance,
               0.5f,
               0.01f,
               100000.0f
           )){
            settings.acoustics.maxDistance = maxDistance;
            edited = true;
        }
        edited |= ImGui::Checkbox(
            Strings::getString("engineg.audio.doppler_enabled").c_str(),
            &settings.doppler.enabled
        );
        float speedOfSound = static_cast<float>(
            settings.doppler.speedOfSound
        );
        if(ImGui::DragFloat(
               Strings::getString("engineg.audio.speed_of_sound").c_str(),
               &speedOfSound,
               1.0f,
               1.0f,
               100000.0f
           )){
            settings.doppler.speedOfSound = speedOfSound;
            edited = true;
        }
        float metersPerUnit = static_cast<float>(
            settings.doppler.metersPerUnit
        );
        if(ImGui::DragFloat(
               Strings::getString("engineg.audio.meters_per_unit").c_str(),
               &metersPerUnit,
               0.01f,
               0.001f,
               1000.0f
           )){
            settings.doppler.metersPerUnit = metersPerUnit;
            edited = true;
        }
        float maxShift = static_cast<float>(settings.doppler.maxShift);
        if(ImGui::SliderFloat(
               Strings::getString("engineg.audio.max_shift").c_str(),
               &maxShift,
               0.0f,
               0.99f,
               "%.2f"
           )){
            settings.doppler.maxShift = maxShift;
            edited = true;
        }
        ImGui::Unindent();
    }
    if(edited){
        diagnostics = validateAudioPipeline(settings);
        markStructureModified();
    }

    drawAudioDiagnostics(diagnostics);

    ImGui::End();
}

} // namespace editor
