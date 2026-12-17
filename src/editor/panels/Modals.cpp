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
    if(deletePopupRequested_){
        deletePopupRequested_ = false;
        ImGui::OpenPopup(kPopupDelete);
    }
    if(discardPopupRequested_){
        discardPopupRequested_ = false;
        ImGui::OpenPopup(kPopupDiscard);
    }
    if(messageRequested_ && !buildJob_){
        messageRequested_ = false;
        ImGui::OpenPopup(kPopupMessage);
    }
    if(folderPickerRequested_){
        folderPickerRequested_ = false;
        ImGui::OpenPopup(kPopupFolderPicker);
    }

    drawNewProjectModal();
    drawOpenProjectModal();
    drawRenameModal();
    drawDeleteModal();
    drawDiscardModal();
    drawMessageModal();
    drawFolderPickerModal();
}

void EditorApp::openFolderPicker(
    bool forOpenProject,
    const std::string& startPath
){
    folderPickerForOpenProject_ = forOpenProject;
    folderPickerError_.clear();
    folderPickerEntries_.clear();
    folderPickerNeedsRefresh_ = false;

    namespace fs = std::filesystem;
    std::error_code filesystemError;
    fs::path directory = trimCopy(startPath);
    if(directory.empty()){
        directory = fs::current_path(filesystemError);
    }
    if(!directory.empty() &&
       !fs::is_directory(directory, filesystemError)){
        directory = directory.parent_path();
    }
    while(!directory.empty() &&
          !fs::is_directory(directory, filesystemError)){
        directory = directory.parent_path();
    }
    if(directory.empty()){
        directory = fs::current_path(filesystemError);
    }
    if(!directory.empty()){
        const fs::path canonical =
            fs::weakly_canonical(directory, filesystemError);
        if(!filesystemError){
            directory = canonical;
        }
    }

    std::snprintf(
        folderPickerPath_,
        sizeof(folderPickerPath_),
        "%s",
        pathText(directory).c_str()
    );
    folderPickerNeedsRefresh_ = true;
    folderPickerRequested_ = true;
}

void EditorApp::refreshFolderPicker(){
    namespace fs = std::filesystem;
    folderPickerEntries_.clear();
    folderPickerError_.clear();

    std::error_code filesystemError;
    fs::path directory = trimCopy(folderPickerPath_);
    if(directory.empty()){
        directory = fs::current_path(filesystemError);
        if(filesystemError){
            folderPickerError_ = "Cannot resolve current folder: " +
                filesystemError.message();
            return;
        }
        std::snprintf(
            folderPickerPath_,
            sizeof(folderPickerPath_),
            "%s",
            pathText(directory).c_str()
        );
    }
    if(!fs::is_directory(directory, filesystemError)){
        folderPickerError_ = "Folder does not exist: " +
            pathText(directory);
        return;
    }

    std::vector<std::string> entries;
    fs::directory_iterator iterator(
        directory,
        fs::directory_options::skip_permission_denied,
        filesystemError
    );
    if(filesystemError){
        folderPickerError_ = "Cannot read folder: " +
            filesystemError.message();
        return;
    }
    const fs::directory_iterator end;
    while(iterator != end){
        std::error_code entryError;
        if(iterator->is_directory(entryError) && !entryError){
            entries.push_back(
                iterator->path().filename().generic_string()
            );
        }
        iterator.increment(filesystemError);
        if(filesystemError){
            folderPickerError_ = "Cannot read folder: " +
                filesystemError.message();
            break;
        }
    }

    std::sort(
        entries.begin(),
        entries.end(),
        [](const std::string& left, const std::string& right){
            return lowerAscii(left) < lowerAscii(right);
        }
    );
    folderPickerEntries_ = std::move(entries);
}

void EditorApp::drawFolderPickerModal(){
    if(!ImGui::BeginPopupModal(
           kPopupFolderPicker,
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    ImGui::TextUnformatted("Choose a project folder.");
    ImGui::Separator();
    ImGui::SetNextItemWidth(560.0f);
    ImGui::InputText(
        "Folder",
        folderPickerPath_,
        sizeof(folderPickerPath_)
    );
    if(ImGui::IsItemDeactivatedAfterEdit() ||
       (ImGui::IsItemFocused() &&
        (ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
         ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)))){
        folderPickerNeedsRefresh_ = true;
    }

    if(folderPickerNeedsRefresh_){
        refreshFolderPicker();
        folderPickerNeedsRefresh_ = false;
    }

    if(ImGui::Button("Up")){
        const std::filesystem::path parent =
            std::filesystem::path(folderPickerPath_).parent_path();
        if(!parent.empty()){
            std::snprintf(
                folderPickerPath_,
                sizeof(folderPickerPath_),
                "%s",
                pathText(parent).c_str()
            );
            folderPickerNeedsRefresh_ = true;
        }
    }
    ImGui::SameLine();
    if(ImGui::Button("Refresh")){
        folderPickerNeedsRefresh_ = true;
    }

    if(!folderPickerError_.empty()){
        ImGui::PushStyleColor(
            ImGuiCol_Text,
            ImVec4(1.0f, 0.45f, 0.45f, 1.0f)
        );
        ImGui::TextWrapped("%s", folderPickerError_.c_str());
        ImGui::PopStyleColor();
    }

    ImGui::BeginChild("##folderPickerList", ImVec2(560.0f, 260.0f), true);
    if(folderPickerEntries_.empty()){
        ImGui::TextDisabled("No subfolders.");
    }else{
        for(const std::string& entry : folderPickerEntries_){
            if(ImGui::Selectable(entry.c_str())){
                const std::filesystem::path next =
                    std::filesystem::path(folderPickerPath_) / entry;
                std::snprintf(
                    folderPickerPath_,
                    sizeof(folderPickerPath_),
                    "%s",
                    pathText(next).c_str()
                );
                folderPickerNeedsRefresh_ = true;
            }
        }
    }
    ImGui::EndChild();

    ImGui::Spacing();
    if(ImGui::Button("Select Folder", ImVec2(140.0f, 0.0f))){
        std::error_code filesystemError;
        const std::filesystem::path selected(folderPickerPath_);
        if(!std::filesystem::is_directory(selected, filesystemError)){
            folderPickerError_ = "Folder does not exist: " +
                std::string(folderPickerPath_);
        }else{
            char* target = folderPickerForOpenProject_
                ? openProjectPath_
                : projectParent_;
            const std::size_t capacity = folderPickerForOpenProject_
                ? sizeof(openProjectPath_)
                : sizeof(projectParent_);
            std::snprintf(
                target,
                capacity,
                "%s",
                pathText(selected).c_str()
            );
            modalError_.clear();
            folderPickerError_.clear();
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::SameLine();
    if(ImGui::Button("Cancel", ImVec2(120.0f, 0.0f)) ||
       ImGui::IsKeyPressed(ImGuiKey_Escape, false)){
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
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
        "Window title",
        projectWindowTitle_,
        sizeof(projectWindowTitle_)
    );
    ImGui::DragInt("Window width", &projectWindowWidth_, 1.0f, 64, 7680);
    ImGui::DragInt("Window height", &projectWindowHeight_, 1.0f, 64, 4320);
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
    ImGui::InputText("Name", renameBuffer_, sizeof(renameBuffer_));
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
