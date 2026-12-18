// Project file browser for Assets/ and Scripts/.
#include "Editor.hpp"
#include "EditorShared.hpp"

#include <imgui.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace editor {

namespace {

struct FileEntry {
    std::filesystem::path path;
    bool directory = false;
};

std::vector<FileEntry> listDirectory(const std::filesystem::path& path){
    std::vector<FileEntry> entries;
    std::error_code error;
    std::filesystem::directory_iterator iterator(
        path,
        std::filesystem::directory_options::skip_permission_denied,
        error
    );
    const std::filesystem::directory_iterator end;
    while(!error && iterator != end){
        std::error_code entryError;
        FileEntry entry;
        entry.path = iterator->path();
        entry.directory = iterator->is_directory(entryError);
        if(!entryError){
            entries.push_back(std::move(entry));
        }
        iterator.increment(error);
    }
    std::sort(
        entries.begin(),
        entries.end(),
        [](const FileEntry& left, const FileEntry& right){
            if(left.directory != right.directory){
                return left.directory;
            }
            return lowerAscii(left.path.filename().generic_string()) <
                lowerAscii(right.path.filename().generic_string());
        }
    );
    return entries;
}

std::string dropHintForPath(const std::string& relativePath){
    if(relativePath.rfind("Assets/Models/", 0) == 0){
        return "Drop on a Mesh Source property.";
    }
    if(relativePath.rfind("Assets/Shaders/", 0) == 0){
        return "Drop on a Shader Config or Camera Raytracing shader property.";
    }
    if(relativePath.rfind("Assets/Images/", 0) == 0){
        return "Drop on an Image source path.";
    }
    if(relativePath.rfind("Scripts/", 0) == 0){
        return "Drop on Behaviors to attach a script.";
    }
    return "No drag target for this file type.";
}

void drawFileTreeNode(
    const std::filesystem::path& path,
    const std::filesystem::path& projectRoot
){
    std::error_code error;
    if(!std::filesystem::exists(path, error)){
        return;
    }
    const bool isDirectory = std::filesystem::is_directory(path, error);
    const std::filesystem::path relativePath =
        std::filesystem::relative(path, projectRoot, error);
    if(error){
        return;
    }
    const std::string relative = relativePath.generic_string();
    const std::string name = path.filename().generic_string();

    ImGui::PushID(relative.c_str());
    if(isDirectory){
        const bool open = ImGui::TreeNodeEx(
            "##directory",
            ImGuiTreeNodeFlags_OpenOnArrow |
                ImGuiTreeNodeFlags_SpanAvailWidth,
            "%s/",
            name.c_str()
        );
        if(ImGui::IsItemHovered()){
            ImGui::SetTooltip("%s", relative.c_str());
        }
        if(open){
            for(const FileEntry& entry : listDirectory(path)){
                drawFileTreeNode(entry.path, projectRoot);
            }
            ImGui::TreePop();
        }
    }else{
        ImGui::TreeNodeEx(
            "##file",
            ImGuiTreeNodeFlags_Leaf |
                ImGuiTreeNodeFlags_NoTreePushOnOpen |
                ImGuiTreeNodeFlags_SpanAvailWidth,
            "%s",
            name.c_str()
        );
        if(ImGui::IsItemHovered()){
            ImGui::SetTooltip(
                "%s\n%s",
                relative.c_str(),
                dropHintForPath(relative).c_str()
            );
        }
        if(ImGui::BeginDragDropSource()){
            if(setFilePathDragPayload(relative)){
                ImGui::TextUnformatted(relative.c_str());
            }
            ImGui::EndDragDropSource();
        }
    }
    ImGui::PopID();
}

void drawFileTreeRoot(
    const std::filesystem::path& projectRoot,
    const char* folderName
){
    const std::filesystem::path root = projectRoot / folderName;
    std::error_code error;
    if(!std::filesystem::is_directory(root, error)){
        ImGui::TextDisabled("%s/ does not exist.", folderName);
        return;
    }

    ImGui::PushID(folderName);
    const bool open = ImGui::TreeNodeEx(
        "##root",
        ImGuiTreeNodeFlags_OpenOnArrow |
            ImGuiTreeNodeFlags_SpanAvailWidth |
            ImGuiTreeNodeFlags_DefaultOpen,
        "%s/",
        folderName
    );
    if(open){
        for(const FileEntry& entry : listDirectory(root)){
            drawFileTreeNode(entry.path, projectRoot);
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

} // namespace

void EditorApp::drawFileBrowserPanel(){
    ImGui::Begin("Files", nullptr, ImGuiWindowFlags_NoCollapse);
    if(!session_.isOpen()){
        ImGui::TextDisabled("Open a project to browse Assets and Scripts.");
        ImGui::End();
        return;
    }

    ImGui::TextDisabled("%s", pathText(session_.root()).c_str());
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled(
        "Drag files onto Mesh/Shader/Image path fields or onto Behaviors "
        "to assign or attach them."
    );
    ImGui::PopTextWrapPos();
    ImGui::Separator();

    ImGui::BeginChild(
        "##ProjectFiles",
        ImVec2(0.0f, 0.0f),
        ImGuiChildFlags_Borders,
        ImGuiWindowFlags_HorizontalScrollbar
    );
    drawFileTreeRoot(session_.root(), "Assets");
    ImGui::Separator();
    drawFileTreeRoot(session_.root(), "Scripts");
    ImGui::EndChild();

    ImGui::End();
}

} // namespace editor
