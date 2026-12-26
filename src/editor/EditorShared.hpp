// Small platform-neutral helpers and command IDs shared by editor modules.
#ifndef EDITOR_EDITOR_SHARED_HPP
#define EDITOR_EDITOR_SHARED_HPP

#include "Strings.hpp"

#include <imgui.h>

#include <algorithm>
#include <filesystem>
#include <string>

namespace editor {

// ImGui window/popup titles are localized, but their IDs must stay stable so
// docking layouts and popup IDs survive a language switch. ImGui uses the text
// after "###" as the ID and hides it from the displayed title.
inline std::string uiTitle(const char* key){
    return Strings::getString(key) + "###" + key;
}

// Popup title keys shared by the modal open sites and the modal bodies.
inline constexpr const char* kPopupNewProject = "engineg.modal.new_project.title";
inline constexpr const char* kPopupOpenProject = "engineg.modal.open_project.title";
inline constexpr const char* kPopupRename = "engineg.modal.rename.title";
inline constexpr const char* kPopupRenameFile = "engineg.modal.rename_file.title";
inline constexpr const char* kPopupDelete = "engineg.modal.delete.title";
inline constexpr const char* kPopupDeleteScript = "engineg.modal.delete_script.title";
inline constexpr const char* kFilePathDragPayload = "ENGINEG_FILE_PATH";

struct FilePathDragPayload {
    char relativePath[1024] = {};
};

inline bool setFilePathDragPayload(const std::string& relativePath){
    if(relativePath.empty() ||
       relativePath.size() >= sizeof(FilePathDragPayload::relativePath)){
        return false;
    }
    FilePathDragPayload payload;
    for(std::size_t index = 0; index < relativePath.size(); ++index){
        payload.relativePath[index] = relativePath[index];
    }
    payload.relativePath[relativePath.size()] = '\0';
    ImGui::SetDragDropPayload(
        kFilePathDragPayload,
        &payload,
        sizeof(payload)
    );
    return true;
}

// Accepts a project-relative file path dragged from the file browser. When
// requiredPrefix is non-empty, only files below that project-relative folder
// are accepted, and relativeOut receives the path with the prefix removed.
inline bool acceptFilePathDrop(
    const std::string& requiredPrefix,
    std::string& relativeOut
){
    if(!ImGui::BeginDragDropTarget()){
        return false;
    }
    bool accepted = false;
    const ImGuiPayload* dragPayload = ImGui::GetDragDropPayload();
    if(dragPayload != nullptr &&
       dragPayload->IsDataType(kFilePathDragPayload) &&
       dragPayload->DataSize ==
           static_cast<int>(sizeof(FilePathDragPayload))){
        const FilePathDragPayload* data =
            static_cast<const FilePathDragPayload*>(dragPayload->Data);
        const std::string path(data->relativePath);
        const bool matches = requiredPrefix.empty() ||
            (path.size() > requiredPrefix.size() &&
             path.compare(0, requiredPrefix.size(), requiredPrefix) == 0);
        if(matches &&
           ImGui::AcceptDragDropPayload(kFilePathDragPayload) != nullptr){
            relativeOut = requiredPrefix.empty()
                ? path
                : path.substr(requiredPrefix.size());
            accepted = true;
        }
    }
    ImGui::EndDragDropTarget();
    return accepted;
}
inline constexpr const char* kPopupDiscard = "engineg.modal.discard.title";
inline constexpr const char* kPopupMessage = "engineg.modal.message.title";
inline constexpr const char* kPopupBuilding = "engineg.modal.building.title";

inline std::string trimCopy(const std::string& value){
    std::size_t begin = 0;
    while(begin < value.size() &&
          (value[begin] == ' ' || value[begin] == '\t' ||
           value[begin] == '\n' || value[begin] == '\r')){
        ++begin;
    }
    std::size_t end = value.size();
    while(end > begin &&
          (value[end - 1] == ' ' || value[end - 1] == '\t' ||
           value[end - 1] == '\n' || value[end - 1] == '\r')){
        --end;
    }
    return value.substr(begin, end - begin);
}

inline std::string lowerAscii(std::string value){
    for(char& character : value){
        if(character >= 'A' && character <= 'Z'){
            character = static_cast<char>(character - 'A' + 'a');
        }
    }
    return value;
}

// Accepts an audio clip dragged from the file browser. Files under
// Assets/Audio/ are stored relative to that directory, matching the audio
// asset layout. Audio files placed elsewhere under Assets/ (including legacy
// Assets/Audios/) are stored relative to Assets/; the runtime and validator
// both resolve those project-relative paths as a fallback.
inline bool acceptAudioClipDrop(std::string& relativeOut){
    if(!ImGui::BeginDragDropTarget()){
        return false;
    }
    bool accepted = false;
    const ImGuiPayload* dragPayload = ImGui::GetDragDropPayload();
    if(dragPayload != nullptr &&
       dragPayload->IsDataType(kFilePathDragPayload) &&
       dragPayload->DataSize ==
           static_cast<int>(sizeof(FilePathDragPayload))){
        const FilePathDragPayload* data =
            static_cast<const FilePathDragPayload*>(dragPayload->Data);
        const std::string path(data->relativePath);
        std::string storedPath;
        const std::string audioPrefix = "Assets/Audio/";
        if(path.size() > audioPrefix.size() &&
           path.compare(0, audioPrefix.size(), audioPrefix) == 0){
            storedPath = path.substr(audioPrefix.size());
        }else if(path.size() > 7 &&
                 path.compare(0, 7, "Assets/") == 0){
            const std::string extension = lowerAscii(
                std::filesystem::u8path(path).extension().u8string()
            );
            if(extension == ".wav" || extension == ".ogg" ||
               extension == ".mp3" || extension == ".flac" ||
               extension == ".aif" || extension == ".aiff" ||
               extension == ".m4a" || extension == ".opus"){
                storedPath = path.substr(7);
            }
        }
        if(!storedPath.empty() &&
           ImGui::AcceptDragDropPayload(kFilePathDragPayload) != nullptr){
            relativeOut = storedPath;
            accepted = true;
        }
    }
    ImGui::EndDragDropTarget();
    return accepted;
}

inline std::string pathText(const std::filesystem::path& path){
    return path.generic_string();
}

inline void normalizedViewportRect(ImVec2 position, ImVec2 size, float out[4]){
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float viewportWidth = std::max(viewport->Size.x, 1.0f);
    const float viewportHeight = std::max(viewport->Size.y, 1.0f);
    out[0] = (position.x - viewport->Pos.x) / viewportWidth;
    out[1] = (position.y - viewport->Pos.y) / viewportHeight;
    out[2] = std::max(0.0f, size.x) / viewportWidth;
    out[3] = std::max(0.0f, size.y) / viewportHeight;
}

} // namespace editor

#endif
