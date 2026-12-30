// Project summary, validation and build entry panel.
#include "Editor.hpp"
#include "EditorShared.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace editor {
void EditorApp::drawProjectPanel(){
    const bool open = ImGui::Begin(
        uiTitle("engineg.panel.project.title").c_str(),
        nullptr,
        ImGuiWindowFlags_NoCollapse
    );
    if(!open){
        ImGui::End();
        return;
    }

    if(!session_.isOpen()){
        ImGui::End();
        return;
    }

    if(validationDirty_){
        refreshValidation();
    }

    Project& project = session_.project();
    if(!statusText_.empty()){
        ImGui::TextColored(ImVec4(0.55f, 0.86f, 0.56f, 1.0f), "%s", statusText_.c_str());
    }

    ImGui::SeparatorText(
        Strings::getString("engineg.panel.project.title").c_str()
    );
    ImGui::TextWrapped("%s", pathText(session_.root()).c_str());
    ImGui::Text(
        Strings::getString("engineg.project.name").c_str(),
        project.data.name.c_str()
    );
    ImGui::Text(
        Strings::getString("engineg.project.target").c_str(),
        project.data.target.c_str()
    );
    EngineWindowData projectWindow;
    WindowData projectWindowMirror;
    resolveProjectWindow(project.data, projectWindow, projectWindowMirror);
    ImGui::Text(
        Strings::getString("engineg.project.window_default_size").c_str(),
        projectWindow.width,
        projectWindow.height
    );
    ImGui::Text(
        Strings::getString("engineg.project.objects_pipes").c_str(),
        project.objects.size(),
        project.engine.pipes.size() + project.engine.propertyPipes.size() +
            project.engine.pipelineLinks.size()
    );
    if(modified_){
        ImGui::TextColored(
            ImVec4(1.0f, 0.78f, 0.35f, 1.0f),
            "%s",
            Strings::getString("engineg.project.unsaved_changes").c_str()
        );
    }else{
        ImGui::TextDisabled(
            "%s",
            Strings::getString("engineg.project.saved").c_str()
        );
    }

    if(ImGui::Button(Strings::getString("engineg.common.save").c_str())){
        saveProject();
    }
    ImGui::SameLine();
    if(ImGui::Button(
           Strings::getString("engineg.common.close_project").c_str()
       )){
        requestAction(PendingAction::CloseProject);
    }
    ImGui::SameLine();
    const bool validationFailed = validation_.hasErrors();
    ImGui::BeginDisabled(validationFailed);
    if(ImGui::Button(Strings::getString("engineg.common.build").c_str())){
        buildProject();
    }
    ImGui::SameLine(0.0f, 0.0f);
    if(ImGui::ArrowButton("##build-options", ImGuiDir_Down)){
        ImGui::OpenPopup("##build-options-popup");
    }
    if(ImGui::BeginPopup("##build-options-popup")){
        if(ImGui::MenuItem(
               Strings::getString("engineg.common.build").c_str()
           )){
            buildProject();
            ImGui::CloseCurrentPopup();
        }
        if(ImGui::MenuItem(
               Strings::getString("engineg.common.rebuild_full").c_str()
           )){
            rebuildProject();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::EndDisabled();

    bool projectDataChanged = false;
    ImGui::SeparatorText(
        Strings::getString("engineg.project.default_window").c_str()
    );
    EngineWindowData& engineWindow = project.data.engine.graphics.window;
    projectDataChanged |= ImGui::DragInt(
        Strings::getString("engineg.common.window_default_width").c_str(),
        &engineWindow.width,
        1.0f,
        1,
        16384
    );
    projectDataChanged |= ImGui::DragInt(
        Strings::getString("engineg.common.window_default_height").c_str(),
        &engineWindow.height,
        1.0f,
        1,
        16384
    );
    char windowTitle[256];
    std::snprintf(windowTitle, sizeof(windowTitle), "%s", engineWindow.title.c_str());
    if(ImGui::InputText(
           Strings::getString("engineg.common.window_default_title").c_str(),
           windowTitle,
           sizeof(windowTitle)
       )){
        engineWindow.title = windowTitle;
        projectDataChanged = true;
    }
    projectDataChanged |= ImGui::Checkbox(
        Strings::getString("engineg.project.resizable").c_str(),
        &engineWindow.resizable
    );

    ImGui::SeparatorText(
        Strings::getString("engineg.project.audio").c_str()
    );
    EngineAudioData& engineAudio = project.data.engine.audio;
    const double masterVolumeMinimum = 0.0;
    const double masterVolumeMaximum = 1.0;
    projectDataChanged |= ImGui::SliderScalar(
        Strings::getString("engineg.project.audio_master_volume").c_str(),
        ImGuiDataType_Double,
        &engineAudio.masterVolume,
        &masterVolumeMinimum,
        &masterVolumeMaximum,
        "%.2f"
    );
    projectDataChanged |= ImGui::Checkbox(
        Strings::getString("engineg.project.audio_muted").c_str(),
        &engineAudio.muted
    );

    ImGui::SeparatorText(
        Strings::getString("engineg.project.logic").c_str()
    );
    double logicFrameRate = project.data.engine.logic.frameRate;
    if(ImGui::InputDouble(
        Strings::getString("engineg.project.logic_frame_rate").c_str(),
        &logicFrameRate,
        0.0,
        0.0,
        "%.15g"
    )){
        project.data.engine.logic.frameRate =
            sanitizeEngineLogicFrameRate(logicFrameRate);
        projectDataChanged = true;
    }
    if(projectDataChanged){
        normalizeProjectData(project.data);
        markModified();
    }

    ImGui::SeparatorText(
        Strings::getString("engineg.project.validation").c_str()
    );
    if(validation_.issues.empty()){
        ImGui::TextColored(
            ImVec4(0.55f, 0.86f, 0.56f, 1.0f),
            "%s",
            Strings::getString("engineg.project.no_problems").c_str()
        );
    }else{
        for(const ValidationIssue& issue : validation_.issues){
            const bool isError = issue.severity == Severity::Error;
            const ImVec4 color = isError
                ? ImVec4(1.0f, 0.46f, 0.46f, 1.0f)
                : ImVec4(1.0f, 0.80f, 0.35f, 1.0f);
            ImGui::PushStyleColor(ImGuiCol_Text, color);
            ImGui::TextWrapped(
                "%s: %s",
                issue.location.c_str(),
                issue.message.c_str()
            );
            ImGui::PopStyleColor();
        }
    }

    const std::string& previewErrors =
        displayedPreviewMode_ == PreviewMode::Scene
            ? scenePreview_.errors()
            : gamePreview_.errors();
    const bool textureLimitWarning = engine_.hasTextureLimitWarning();
    std::vector<std::string> affectedObjects;
    if(textureLimitWarning){
        for(const BasicObject* object : engine_.textureLimitObjects()){
            int objectId = scenePreview_.objectIdFor(object);
            if(objectId == 0){
                objectId = gamePreview_.objectIdFor(object);
            }
            const ObjectData* data = objectId > 0
                ? project.findObject(objectId)
                : nullptr;
            if(data == nullptr){
                continue;
            }
            const std::string label = data->name + " (ID " +
                std::to_string(objectId) + ")";
            if(std::find(
                   affectedObjects.begin(),
                   affectedObjects.end(),
                   label
               ) == affectedObjects.end()){
                affectedObjects.push_back(label);
            }
        }
    }
    if(!previewErrors.empty() || textureLimitWarning){
        ImGui::SeparatorText(
            Strings::getString("engineg.project.preview").c_str()
        );
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.80f, 0.35f, 1.0f));
        if(!previewErrors.empty()){
            ImGui::TextWrapped("%s", previewErrors.c_str());
        }
        if(textureLimitWarning){
            std::string warning;
            if(affectedObjects.empty()){
                warning = Strings::format(
                    "engineg.preview.warning.texture_limit",
                    Engine::materialTextureLimit
                );
            }else{
                std::string names;
                for(const std::string& name : affectedObjects){
                    if(!names.empty()){
                        names += ", ";
                    }
                    names += name;
                }
                warning = Strings::format(
                    "engineg.preview.warning.texture_limit_named",
                    names,
                    Engine::materialTextureLimit
                );
            }
            ImGui::TextWrapped("%s", warning.c_str());
        }
        ImGui::PopStyleColor();
    }

    ImGui::End();
}


} // namespace editor
