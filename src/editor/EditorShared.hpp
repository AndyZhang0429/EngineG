// Small platform-neutral helpers and command IDs shared by editor modules.
#ifndef EDITOR_EDITOR_SHARED_HPP
#define EDITOR_EDITOR_SHARED_HPP

#include <imgui.h>

#include <algorithm>
#include <filesystem>
#include <string>

namespace editor {

inline constexpr const char* kPopupNewProject = "New Project";
inline constexpr const char* kPopupOpenProject = "Open Project";
inline constexpr const char* kPopupRename = "Rename Object";
inline constexpr const char* kPopupDelete = "Delete Object";
inline constexpr const char* kPopupDiscard = "Unsaved Changes";
inline constexpr const char* kPopupMessage = "Message";
inline constexpr const char* kPopupFolderPicker = "Choose Folder";
inline constexpr const char* kPopupBuilding = "Building";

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
