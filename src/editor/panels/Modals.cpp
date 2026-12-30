// Project, rename/delete/discard, message and folder-picker dialogs.
#include "Editor.hpp"
#include "EditorShared.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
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
        ImGui::OpenPopup(uiTitle(kPopupBuilding).c_str());
    }
    drawBuildModal();

    if(newProjectPopupRequested_){
        newProjectPopupRequested_ = false;
        ImGui::OpenPopup(uiTitle(kPopupNewProject).c_str());
    }
    if(openProjectPopupRequested_){
        openProjectPopupRequested_ = false;
        ImGui::OpenPopup(uiTitle(kPopupOpenProject).c_str());
    }
    if(renamePopupRequested_){
        renamePopupRequested_ = false;
        ImGui::OpenPopup(uiTitle(kPopupRename).c_str());
    }
    if(fileRenamePopupRequested_){
        fileRenamePopupRequested_ = false;
        ImGui::OpenPopup(uiTitle(kPopupRenameFile).c_str());
    }
    if(deletePopupRequested_){
        deletePopupRequested_ = false;
        ImGui::OpenPopup(uiTitle(kPopupDelete).c_str());
    }
    if(deleteScriptPopupRequested_){
        deleteScriptPopupRequested_ = false;
        ImGui::OpenPopup(uiTitle(kPopupDeleteScript).c_str());
    }
    if(discardPopupRequested_){
        discardPopupRequested_ = false;
        ImGui::OpenPopup(uiTitle(kPopupDiscard).c_str());
    }
    if(messageRequested_ && !buildJob_){
        messageRequested_ = false;
        ImGui::OpenPopup(uiTitle(kPopupMessage).c_str());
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
           error,
           Strings::getString("engineg.dialog.select_project_folder")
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
           uiTitle(kPopupNewProject).c_str(),
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    ImGui::TextUnformatted(
        Strings::getString("engineg.modal.new_project.description").c_str()
    );
    ImGui::Separator();
    ImGui::InputText(
        Strings::getString("engineg.common.name").c_str(),
        projectName_,
        sizeof(projectName_)
    );
    ImGui::InputText(
        Strings::getString("engineg.common.target").c_str(),
        projectTarget_,
        sizeof(projectTarget_)
    );
    ImGui::InputText(
        Strings::getString(
            "engineg.common.window_default_title"
        ).c_str(),
        projectWindowTitle_,
        sizeof(projectWindowTitle_)
    );
    ImGui::DragInt(
        Strings::getString("engineg.common.window_default_width").c_str(),
        &projectWindowWidth_,
        1.0f,
        64,
        7680
    );
    ImGui::DragInt(
        Strings::getString("engineg.common.window_default_height").c_str(),
        &projectWindowHeight_,
        1.0f,
        64,
        4320
    );
    ImGui::Checkbox(
        Strings::getString("engineg.project.resizable").c_str(),
        &projectWindowResizable_
    );
    ImGui::InputText(
        Strings::getString("engineg.project.window_x").c_str(),
        projectWindowX_,
        sizeof(projectWindowX_)
    );
    ImGui::InputText(
        Strings::getString("engineg.project.window_y").c_str(),
        projectWindowY_,
        sizeof(projectWindowY_)
    );
    ImGui::SeparatorText(
        Strings::getString("engineg.project.audio").c_str()
    );
    ImGui::SliderFloat(
        Strings::getString("engineg.project.audio_master_volume").c_str(),
        &projectAudioMasterVolume_,
        0.0f,
        1.0f,
        "%.2f"
    );
    ImGui::Checkbox(
        Strings::getString("engineg.project.audio_muted").c_str(),
        &projectAudioMuted_
    );
    ImGui::SeparatorText(
        Strings::getString("engineg.project.logic").c_str()
    );
    ImGui::InputDouble(
        Strings::getString("engineg.project.logic_frame_rate").c_str(),
        &projectLogicFrameRate_,
        0.0,
        0.0,
        "%.15g"
    );
    projectLogicFrameRate_ =
        sanitizeEngineLogicFrameRate(projectLogicFrameRate_);
    ImGui::Separator();
    ImGui::InputText(
        Strings::getString("engineg.common.parent_folder").c_str(),
        projectParent_,
        sizeof(projectParent_)
    );
    ImGui::SameLine();
    if(ImGui::Button(Strings::getString("engineg.common.browse").c_str())){
        openFolderPicker(false, projectParent_);
    }

    const std::filesystem::path targetRoot =
        std::filesystem::path(trimCopy(projectParent_)) / trimCopy(projectName_);
    ImGui::TextDisabled(
        Strings::getString("engineg.modal.new_project.project_folder").c_str(),
        pathText(targetRoot).c_str()
    );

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
    if(ImGui::Button(
           Strings::getString("engineg.common.create").c_str(),
           ImVec2(120.0f, 0.0f)
       ) || enterPressed){
        createProjectFromForm();
    }
    ImGui::SameLine();
    if(ImGui::Button(
           Strings::getString("engineg.common.cancel").c_str(),
           ImVec2(120.0f, 0.0f)
       ) ||
       ImGui::IsKeyPressed(ImGuiKey_Escape, false)){
        modalError_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::drawOpenProjectModal(){
    if(!ImGui::BeginPopupModal(
           uiTitle(kPopupOpenProject).c_str(),
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    ImGui::TextUnformatted(
        Strings::getString("engineg.modal.open_project.description").c_str()
    );
    ImGui::Separator();
    ImGui::SetNextItemWidth(560.0f);
    ImGui::InputText(
        Strings::getString("engineg.common.project_folder").c_str(),
        openProjectPath_,
        sizeof(openProjectPath_)
    );
    ImGui::SameLine();
    if(ImGui::Button(Strings::getString("engineg.common.browse").c_str())){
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
    if(ImGui::Button(
           Strings::getString("engineg.common.open").c_str(),
           ImVec2(120.0f, 0.0f)
       ) || enterPressed){
        openProjectFromForm();
    }
    ImGui::SameLine();
    if(ImGui::Button(
           Strings::getString("engineg.common.cancel").c_str(),
           ImVec2(120.0f, 0.0f)
       ) ||
       ImGui::IsKeyPressed(ImGuiKey_Escape, false)){
        modalError_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::drawRenameModal(){
    if(!ImGui::BeginPopupModal(
           uiTitle(kPopupRename).c_str(),
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    ImGui::Text(
        Strings::getString("engineg.modal.rename.object_id").c_str(),
        renameCandidateId_
    );
    ImGui::SetNextItemWidth(320.0f);
    if(renameFocusInput_){
        ImGui::SetKeyboardFocusHere();
        renameFocusInput_ = false;
    }
    ImGui::InputText(
        Strings::getString("engineg.common.name").c_str(),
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
    if(ImGui::Button(
           Strings::getString("engineg.common.rename").c_str(),
           ImVec2(120.0f, 0.0f)
       ) || enterPressed){
        performRename();
    }
    ImGui::SameLine();
    if(ImGui::Button(
           Strings::getString("engineg.common.cancel").c_str(),
           ImVec2(120.0f, 0.0f)
       ) ||
       ImGui::IsKeyPressed(ImGuiKey_Escape, false)){
        modalError_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::drawRenameFileModal(){
    if(!ImGui::BeginPopupModal(
           uiTitle(kPopupRenameFile).c_str(),
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    ImGui::TextUnformatted(
        Strings::getString("engineg.modal.rename_file.description").c_str()
    );
    ImGui::TextDisabled("%s", fileRenameSourcePath_.c_str());
    ImGui::Separator();
    ImGui::SetNextItemWidth(420.0f);
    if(renameFocusInput_){
        ImGui::SetKeyboardFocusHere();
        renameFocusInput_ = false;
    }
    ImGui::InputText(
        Strings::getString("engineg.common.name").c_str(),
        fileRenameBuffer_,
        sizeof(fileRenameBuffer_),
        ImGuiInputTextFlags_AutoSelectAll
    );
    ImGui::TextDisabled(
        "%s",
        Strings::getString("engineg.modal.rename_file.note").c_str()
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
    if(ImGui::Button(
           Strings::getString("engineg.common.rename").c_str(),
           ImVec2(120.0f, 0.0f)
       ) || enterPressed){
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
    if(ImGui::Button(
           Strings::getString("engineg.common.cancel").c_str(),
           ImVec2(120.0f, 0.0f)
       ) ||
       ImGui::IsKeyPressed(ImGuiKey_Escape, false)){
        modalError_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::drawDeleteModal(){
    if(!ImGui::BeginPopupModal(
           uiTitle(kPopupDelete).c_str(),
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    std::string name = Strings::getString("engineg.common.object");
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
        Strings::getString("engineg.modal.delete.confirm").c_str(),
        name.c_str(),
        descendants > 0
            ? Strings::getString(
                  "engineg.modal.delete.descendants"
              ).c_str()
            : ""
    );
    ImGui::Spacing();
    if(ImGui::Button(
           Strings::getString("engineg.common.delete").c_str(),
           ImVec2(120.0f, 0.0f)
       )){
        performDelete();
    }
    ImGui::SameLine();
    if(ImGui::Button(
           Strings::getString("engineg.common.cancel").c_str(),
           ImVec2(120.0f, 0.0f)
       )){
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::drawDiscardModal(){
    if(!ImGui::BeginPopupModal(
           uiTitle(kPopupDiscard).c_str(),
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    ImGui::TextWrapped(
        "%s",
        Strings::getString("engineg.modal.discard.body").c_str()
    );
    ImGui::Spacing();
    if(ImGui::Button(
           Strings::getString("engineg.common.save_continue").c_str(),
           ImVec2(150.0f, 0.0f)
       )){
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
    if(ImGui::Button(
           Strings::getString("engineg.common.discard").c_str(),
           ImVec2(120.0f, 0.0f)
       )){
        deferredAction_ = discardAction_;
        discardAction_ = PendingAction::None;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if(ImGui::Button(
           Strings::getString("engineg.common.cancel").c_str(),
           ImVec2(120.0f, 0.0f)
       )){
        discardAction_ = PendingAction::None;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::drawMessageModal(){
    if(!ImGui::BeginPopupModal(
           uiTitle(kPopupMessage).c_str(),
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
    if(ImGui::Button(
           Strings::getString("engineg.common.ok").c_str(),
           ImVec2(120.0f, 0.0f)
       )){
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}


} // namespace editor
