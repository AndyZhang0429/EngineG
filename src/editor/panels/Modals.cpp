// Project, rename/delete/discard, message and folder-picker dialogs.
#include "Editor.hpp"
#include "EditorShared.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace editor {
void EditorApp::drawModals(){
    // Popups must be opened at the same top-level context where their modal
    // windows are submitted. Opening them from inside another window (menu,
    // Welcome or Objects panel) associates them with the wrong popup stack.
    if(buildPopupRequested_){
        buildPopupRequested_ = false;
        ImGui::OpenPopup(kPopupBuilding);
    }
    drawBuildModal();

    if(newProjectPopupRequested_){
        newProjectPopupRequested_ = false;
        ImGui::OpenPopup(kPopupNewProject);
    }
    if(openProjectPopupRequested_){
        openProjectPopupRequested_ = false;
        ImGui::OpenPopup(kPopupOpenProject);
    }
    if(renamePopupRequested_){
        renamePopupRequested_ = false;
        ImGui::OpenPopup(kPopupRename);
    }
    if(fileRenamePopupRequested_){
        fileRenamePopupRequested_ = false;
        ImGui::OpenPopup(kPopupRenameFile);
    }
    if(deletePopupRequested_){
        deletePopupRequested_ = false;
        ImGui::OpenPopup(kPopupDelete);
    }
    if(deleteScriptPopupRequested_){
        deleteScriptPopupRequested_ = false;
        ImGui::OpenPopup(kPopupDeleteScript);
    }
    if(discardPopupRequested_){
        discardPopupRequested_ = false;
        ImGui::OpenPopup(kPopupDiscard);
    }
    if(messageRequested_ && !buildJob_){
        messageRequested_ = false;
        ImGui::OpenPopup(kPopupMessage);
    }
    drawNewProjectModal();
    drawOpenProjectModal();
    drawRenameModal();
    drawRenameFileModal();
    drawDeleteModal();
    drawDeleteScriptModal();
    drawDiscardModal();
    drawMessageModal();
}

void EditorApp::openFolderPicker(
    bool forOpenProject,
    const std::string& startPath
){
    modalError_.clear();
    std::filesystem::path selected;
    std::string error;
    if(!engineg::platform::pickFolder(
           std::filesystem::path(trimCopy(startPath)),
           selected,
           error
       )){
        if(!error.empty()){
            modalError_ = error;
        }
        return;
    }

    char* target = forOpenProject ? openProjectPath_ : projectParent_;
    const std::size_t capacity = forOpenProject
        ? sizeof(openProjectPath_)
        : sizeof(projectParent_);
    std::snprintf(target, capacity, "%s", pathText(selected).c_str());
}

void EditorApp::drawNewProjectModal(){
    if(!ImGui::BeginPopupModal(
           kPopupNewProject,
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    ImGui::TextUnformatted("Create a new project in an empty folder.");
    ImGui::Separator();
    ImGui::InputText("Name", projectName_, sizeof(projectName_));
    ImGui::InputText("Target", projectTarget_, sizeof(projectTarget_));
    ImGui::InputText(
        "Window default title",
        projectWindowTitle_,
        sizeof(projectWindowTitle_)
    );
    ImGui::DragInt("Window default width", &projectWindowWidth_, 1.0f, 64, 7680);
    ImGui::DragInt("Window default height", &projectWindowHeight_, 1.0f, 64, 4320);
    ImGui::InputText("Parent folder", projectParent_, sizeof(projectParent_));
    ImGui::SameLine();
    if(ImGui::Button("Browse...")){
        openFolderPicker(false, projectParent_);
    }

    const std::filesystem::path targetRoot =
        std::filesystem::path(trimCopy(projectParent_)) / trimCopy(projectName_);
    ImGui::TextDisabled("Project folder: %s", pathText(targetRoot).c_str());

    if(!modalError_.empty()){
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.45f, 1.0f));
        ImGui::TextWrapped("%s", modalError_.c_str());
        ImGui::PopStyleColor();
    }

    ImGui::Spacing();
    const bool enterPressed =
        ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
        ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
    if(ImGui::Button("Create", ImVec2(120.0f, 0.0f)) || enterPressed){
        createProjectFromForm();
    }
    ImGui::SameLine();
    if(ImGui::Button("Cancel", ImVec2(120.0f, 0.0f)) ||
       ImGui::IsKeyPressed(ImGuiKey_Escape, false)){
        modalError_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::drawOpenProjectModal(){
    if(!ImGui::BeginPopupModal(
           kPopupOpenProject,
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    ImGui::TextUnformatted("Open an existing EngineG project folder.");
    ImGui::Separator();
    ImGui::SetNextItemWidth(560.0f);
    ImGui::InputText(
        "Project folder",
        openProjectPath_,
        sizeof(openProjectPath_)
    );
    ImGui::SameLine();
    if(ImGui::Button("Browse...")){
        openFolderPicker(true, openProjectPath_);
    }

    if(!modalError_.empty()){
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.45f, 1.0f));
        ImGui::TextWrapped("%s", modalError_.c_str());
        ImGui::PopStyleColor();
    }

    ImGui::Spacing();
    const bool enterPressed =
        ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
        ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
    if(ImGui::Button("Open", ImVec2(120.0f, 0.0f)) || enterPressed){
        openProjectFromForm();
    }
    ImGui::SameLine();
    if(ImGui::Button("Cancel", ImVec2(120.0f, 0.0f)) ||
       ImGui::IsKeyPressed(ImGuiKey_Escape, false)){
        modalError_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::drawRenameModal(){
    if(!ImGui::BeginPopupModal(
           kPopupRename,
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    ImGui::Text("Object ID %d", renameCandidateId_);
    ImGui::SetNextItemWidth(320.0f);
    if(renameFocusInput_){
        ImGui::SetKeyboardFocusHere();
        renameFocusInput_ = false;
    }
    ImGui::InputText(
        "Name",
        renameBuffer_,
        sizeof(renameBuffer_),
        ImGuiInputTextFlags_AutoSelectAll
    );
    if(!modalError_.empty()){
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.45f, 1.0f));
        ImGui::TextWrapped("%s", modalError_.c_str());
        ImGui::PopStyleColor();
    }

    ImGui::Spacing();
    const bool enterPressed =
        ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
        ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
    if(ImGui::Button("Rename", ImVec2(120.0f, 0.0f)) || enterPressed){
        performRename();
    }
    ImGui::SameLine();
    if(ImGui::Button("Cancel", ImVec2(120.0f, 0.0f)) ||
       ImGui::IsKeyPressed(ImGuiKey_Escape, false)){
        modalError_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::drawRenameFileModal(){
    if(!ImGui::BeginPopupModal(
           kPopupRenameFile,
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    ImGui::TextUnformatted("Rename file or folder");
    ImGui::TextDisabled("%s", fileRenameSourcePath_.c_str());
    ImGui::Separator();
    ImGui::SetNextItemWidth(420.0f);
    if(renameFocusInput_){
        ImGui::SetKeyboardFocusHere();
        renameFocusInput_ = false;
    }
    ImGui::InputText(
        "Name",
        fileRenameBuffer_,
        sizeof(fileRenameBuffer_),
        ImGuiInputTextFlags_AutoSelectAll
    );
    ImGui::TextDisabled(
        "Project references, Behaviors, and script class names are updated."
    );
    if(!modalError_.empty()){
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.45f, 1.0f));
        ImGui::TextWrapped("%s", modalError_.c_str());
        ImGui::PopStyleColor();
    }

    ImGui::Spacing();
    const bool enterPressed =
        ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
        ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
    if(ImGui::Button("Rename", ImVec2(120.0f, 0.0f)) || enterPressed){
        std::string newRelativePath;
        std::string error;
        if(renameFileEntry(
               fileRenameSourcePath_,
               trimCopy(fileRenameBuffer_),
               newRelativePath,
               error
           )){
            selectedFileRelativePath_ = newRelativePath;
            modalError_.clear();
            ImGui::CloseCurrentPopup();
        }else{
            modalError_ = error;
        }
    }
    ImGui::SameLine();
    if(ImGui::Button("Cancel", ImVec2(120.0f, 0.0f)) ||
       ImGui::IsKeyPressed(ImGuiKey_Escape, false)){
        modalError_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::drawDeleteModal(){
    if(!ImGui::BeginPopupModal(
           kPopupDelete,
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    std::string name = "object";
    int descendants = 0;
    if(session_.isOpen()){
        if(const ObjectData* object = session_.project().findObject(deleteCandidateId_)){
            name = object->name;
            std::unordered_set<int> ids;
            collectSubtreeIds(deleteCandidateId_, ids);
            descendants = std::max(0, static_cast<int>(ids.size()) - 1);
        }
    }

    ImGui::TextWrapped(
        "Delete \"%s\"%s? This cannot be undone.",
        name.c_str(),
        descendants > 0 ? " and all of its descendants" : ""
    );
    ImGui::Spacing();
    if(ImGui::Button("Delete", ImVec2(120.0f, 0.0f))){
        performDelete();
    }
    ImGui::SameLine();
    if(ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))){
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::drawDiscardModal(){
    if(!ImGui::BeginPopupModal(
           kPopupDiscard,
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    ImGui::TextWrapped(
        "The current project has unsaved changes."
    );
    ImGui::Spacing();
    if(ImGui::Button("Save & Continue", ImVec2(150.0f, 0.0f))){
        const PendingAction action = discardAction_;
        discardAction_ = PendingAction::None;
        if(saveProject()){
            ImGui::CloseCurrentPopup();
            deferredAction_ = action;
        }else{
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::SameLine();
    if(ImGui::Button("Discard", ImVec2(120.0f, 0.0f))){
        deferredAction_ = discardAction_;
        discardAction_ = PendingAction::None;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if(ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))){
        discardAction_ = PendingAction::None;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::drawMessageModal(){
    if(!ImGui::BeginPopupModal(
           kPopupMessage,
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    if(!messageTitle_.empty()){
        ImGui::TextUnformatted(messageTitle_.c_str());
        ImGui::Separator();
    }
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 36.0f);
    ImGui::TextUnformatted(messageBody_.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    if(ImGui::Button("OK", ImVec2(120.0f, 0.0f))){
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}


} // namespace editor
