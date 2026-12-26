// Project file browser for Assets/ and Scripts/.
#include "Editor.hpp"
#include "EditorShared.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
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
        return Strings::getString("engineg.files.drop_hint.mesh");
    }
    if(relativePath.rfind("Assets/Shaders/", 0) == 0){
        return Strings::getString("engineg.files.drop_hint.shader");
    }
    if(relativePath.rfind("Assets/Images/", 0) == 0){
        return Strings::getString("engineg.files.drop_hint.image");
    }
    if(relativePath.rfind("Assets/Audio/", 0) == 0){
        return Strings::getString("engineg.files.drop_hint.audio");
    }
    if(relativePath.rfind("Scripts/", 0) == 0){
        return Strings::getString("engineg.files.drop_hint.script");
    }
    return Strings::getString("engineg.files.drop_hint.none");
}

void drawFileTreeNode(
    const std::filesystem::path& path,
    const std::filesystem::path& projectRoot,
    std::string& selectedPath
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
    const std::string relative = relativePath.generic_u8string();
    const std::string name = path.filename().u8string();

    ImGui::PushID(relative.c_str());
    if(isDirectory){
        ImGuiTreeNodeFlags flags =
            ImGuiTreeNodeFlags_OpenOnArrow |
            ImGuiTreeNodeFlags_SpanAvailWidth;
        if(selectedPath == relative){
            flags |= ImGuiTreeNodeFlags_Selected;
        }
        const bool open = ImGui::TreeNodeEx(
            "##directory",
            flags,
            "%s/",
            name.c_str()
        );
        if(ImGui::IsItemClicked()){
            selectedPath = relative;
        }
        if(ImGui::IsItemHovered()){
            ImGui::SetTooltip("%s", relative.c_str());
        }
        if(open){
            for(const FileEntry& entry : listDirectory(path)){
                drawFileTreeNode(entry.path, projectRoot, selectedPath);
            }
            ImGui::TreePop();
        }
    }else{
        ImGuiTreeNodeFlags flags =
            ImGuiTreeNodeFlags_Leaf |
            ImGuiTreeNodeFlags_NoTreePushOnOpen |
            ImGuiTreeNodeFlags_SpanAvailWidth;
        if(selectedPath == relative){
            flags |= ImGuiTreeNodeFlags_Selected;
        }
        ImGui::TreeNodeEx(
            "##file",
            flags,
            "%s",
            name.c_str()
        );
        if(ImGui::IsItemClicked()){
            selectedPath = relative;
        }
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
    const char* folderName,
    std::string& selectedPath
){
    const std::filesystem::path root = projectRoot / folderName;
    std::error_code error;
    if(!std::filesystem::is_directory(root, error)){
        ImGui::TextDisabled(
            Strings::getString("engineg.files.missing_folder").c_str(),
            folderName
        );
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
            drawFileTreeNode(entry.path, projectRoot, selectedPath);
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

} // namespace

void EditorApp::requestRenameSelectedFile(){
    if(!session_.isOpen() || selectedFileRelativePath_.empty()){
        return;
    }
    const std::filesystem::path source = session_.root() /
        std::filesystem::u8path(selectedFileRelativePath_);
    std::error_code error;
    if(!std::filesystem::exists(source, error) || error){
        selectedFileRelativePath_.clear();
        return;
    }

    fileRenameSourcePath_ = selectedFileRelativePath_;
    std::snprintf(
        fileRenameBuffer_,
        sizeof(fileRenameBuffer_),
        "%s",
        source.filename().u8string().c_str()
    );
    modalError_.clear();
    renameFocusInput_ = true;
    fileRenamePopupRequested_ = true;
}

void EditorApp::drawFileBrowserPanel(){
    ImGui::Begin(
        uiTitle("engineg.panel.files.title").c_str(),
        nullptr,
        ImGuiWindowFlags_NoCollapse
    );
    if(!session_.isOpen()){
        ImGui::TextDisabled(
            "%s",
            Strings::getString("engineg.files.open_project_hint").c_str()
        );
        ImGui::End();
        return;
    }

    ImGui::TextDisabled("%s", pathText(session_.root()).c_str());
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled(
        "%s",
        Strings::getString("engineg.files.instructions").c_str()
    );
    ImGui::PopTextWrapPos();

    if(!selectedFileRelativePath_.empty()){
        std::error_code selectedError;
        const std::filesystem::path selected =
            session_.root() / std::filesystem::u8path(selectedFileRelativePath_);
        if(!std::filesystem::exists(selected, selectedError)){
            selectedFileRelativePath_.clear();
        }
    }
    ImGui::Separator();

    ImGui::BeginChild(
        "##ProjectFiles",
        ImVec2(0.0f, 0.0f),
        ImGuiChildFlags_Borders,
        ImGuiWindowFlags_HorizontalScrollbar
    );
    drawFileTreeRoot(
        session_.root(),
        "Assets",
        selectedFileRelativePath_
    );
    ImGui::Separator();
    drawFileTreeRoot(
        session_.root(),
        "Scripts",
        selectedFileRelativePath_
    );
    ImGui::EndChild();

    if(!selectedFileRelativePath_.empty() &&
       ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
       ImGui::IsKeyPressed(ImGuiKey_F2, false)){
        requestRenameSelectedFile();
    }

    ImGui::End();
}

} // namespace editor
