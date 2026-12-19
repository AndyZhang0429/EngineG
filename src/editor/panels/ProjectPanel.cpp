// Project summary, validation and build entry panel.
#include "Editor.hpp"
#include "EditorShared.hpp"

#include <imgui.h>

#include <string>

namespace editor {
void EditorApp::drawProjectPanel(){
    ImGui::Begin("Project", nullptr, ImGuiWindowFlags_NoCollapse);

    if(!session_.isOpen()){
        ImGui::End();
        return;
    }

    if(validationDirty_){
        refreshValidation();
    }

    const Project& project = session_.project();
    if(!statusText_.empty()){
        ImGui::TextColored(ImVec4(0.55f, 0.86f, 0.56f, 1.0f), "%s", statusText_.c_str());
    }

    ImGui::SeparatorText("Project");
    ImGui::TextWrapped("%s", pathText(session_.root()).c_str());
    ImGui::Text("Name: %s", project.data.name.c_str());
    ImGui::Text("Target: %s", project.data.target.c_str());
    ImGui::Text(
        "Window default size: %d x %d",
        project.data.window.width,
        project.data.window.height
    );
    ImGui::Text(
        "Objects: %zu  Pipes: %zu",
        project.objects.size(),
        project.engine.pipes.size() + project.engine.propertyPipes.size() +
            project.engine.pipelineLinks.size()
    );
    if(modified_){
        ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.35f, 1.0f), "Unsaved changes");
    }else{
        ImGui::TextDisabled("Saved");
    }

    if(ImGui::Button("Save")){
        saveProject();
    }
    ImGui::SameLine();
    if(ImGui::Button("Close Project")){
        requestAction(PendingAction::CloseProject);
    }
    ImGui::SameLine();
    const bool validationFailed = validation_.hasErrors();
    ImGui::BeginDisabled(validationFailed);
    if(ImGui::Button("Build")){
        buildProject();
    }
    ImGui::SameLine(0.0f, 0.0f);
    if(ImGui::ArrowButton("##build-options", ImGuiDir_Down)){
        ImGui::OpenPopup("##build-options-popup");
    }
    if(ImGui::BeginPopup("##build-options-popup")){
        if(ImGui::MenuItem("Build")){
            buildProject();
            ImGui::CloseCurrentPopup();
        }
        if(ImGui::MenuItem("Rebuild (full)")){
            rebuildProject();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::EndDisabled();

    ImGui::SeparatorText("Validation");
    if(validation_.issues.empty()){
        ImGui::TextColored(ImVec4(0.55f, 0.86f, 0.56f, 1.0f), "No problems found.");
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
    if(!previewErrors.empty()){
        ImGui::SeparatorText("Preview");
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.80f, 0.35f, 1.0f));
        ImGui::TextWrapped("%s", previewErrors.c_str());
        ImGui::PopStyleColor();
    }

    ImGui::End();
}


} // namespace editor
