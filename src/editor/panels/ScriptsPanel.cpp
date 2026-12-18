// Script catalog and script file management.
#include "Editor.hpp"
#include "EditorShared.hpp"

#include "scripts/ScriptCatalog.hpp"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace editor {

namespace {

std::string scriptLower(std::string value){
    for(char& character : value){
        character = static_cast<char>(
            std::tolower(static_cast<unsigned char>(character))
        );
    }
    return value;
}

int attachedObjectCount(
    const Project& project,
    const ScriptInfo& script
){
    int count = 0;
    for(const auto& entry : project.objects){
        const auto& behaviors = entry.second.behaviors;
        if(std::any_of(
               behaviors.begin(),
               behaviors.end(),
               [&script](const std::string& behavior){
                   return behaviorMatchesScript(behavior, script);
               })){
            ++count;
        }
    }
    return count;
}

bool validDeletePath(const std::filesystem::path& path){
    if(path.empty() || path.is_absolute()){
        return false;
    }
    const std::string text = path.generic_string();
    if(text.rfind("Scripts/", 0) != 0){
        return false;
    }
    for(const std::filesystem::path& component : path){
        const std::string part = component.generic_string();
        if(part == ".." || part.empty()){
            return false;
        }
    }
    return true;
}

} // namespace

void EditorApp::requestDeleteScript(const std::string& relativePath){
    deleteScriptPath_ = relativePath;
    scriptDeleteError_.clear();
    deleteScriptPopupRequested_ = true;
}

void EditorApp::performDeleteScript(){
    scriptDeleteError_.clear();
    if(!session_.isOpen()){
        scriptDeleteError_ = "No project is open.";
        return;
    }

    const std::filesystem::path relative =
        std::filesystem::u8path(deleteScriptPath_);
    if(!validDeletePath(relative)){
        scriptDeleteError_ = "Invalid script path.";
        return;
    }

    Project& project = session_.project();
    const std::string targetKey = scriptLower(
        normalizeBehaviorPath(deleteScriptPath_)
    );
    int detached = 0;
    for(auto& entry : project.objects){
        auto& behaviors = entry.second.behaviors;
        const std::size_t before = behaviors.size();
        behaviors.erase(
            std::remove_if(
                behaviors.begin(),
                behaviors.end(),
                [&targetKey](const std::string& behavior){
                    return scriptLower(normalizeBehaviorPath(behavior)) ==
                        targetKey;
                }
            ),
            behaviors.end()
        );
        detached += static_cast<int>(before - behaviors.size());
    }

    std::error_code error;
    const std::filesystem::path root = session_.root();
    const std::filesystem::path header = root / (deleteScriptPath_ + ".hpp");
    const std::filesystem::path source = root / (deleteScriptPath_ + ".cpp");
    bool removedAny = false;
    if(std::filesystem::is_regular_file(header, error)){
        std::filesystem::remove(header, error);
        if(error){
            scriptDeleteError_ = "Cannot delete " + pathText(header) +
                ": " + error.message();
            return;
        }
        removedAny = true;
    }
    error.clear();
    if(std::filesystem::is_regular_file(source, error)){
        std::filesystem::remove(source, error);
        if(error){
            scriptDeleteError_ = "Cannot delete " + pathText(source) +
                ": " + error.message();
            return;
        }
        removedAny = true;
    }
    if(!removedAny){
        scriptDeleteError_ = "Script files could not be found.";
        return;
    }

    markStructureModified();
    scriptsPanelMessage_ = "Deleted " + deleteScriptPath_ +
        (detached > 0
            ? " (detached from " + std::to_string(detached) + " object(s))"
            : "");
    setStatus(scriptsPanelMessage_);
}

void EditorApp::drawDeleteScriptModal(){
    if(!ImGui::BeginPopupModal(
           kPopupDeleteScript,
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    int attached = 0;
    if(session_.isOpen()){
        ScriptInfo script;
        script.relativePath = deleteScriptPath_;
        attached = attachedObjectCount(session_.project(), script);
    }

    ImGui::TextWrapped(
        "Delete \"%s\"? This cannot be undone.",
        deleteScriptPath_.c_str()
    );
    if(attached > 0){
        ImGui::TextWrapped(
            "It is attached to %d object(s); those attachments will be removed.",
            attached
        );
    }
    if(!scriptDeleteError_.empty()){
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.45f, 1.0f));
        ImGui::TextWrapped("%s", scriptDeleteError_.c_str());
        ImGui::PopStyleColor();
    }

    ImGui::Spacing();
    if(ImGui::Button("Delete", ImVec2(120.0f, 0.0f))){
        performDeleteScript();
        if(scriptDeleteError_.empty()){
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::SameLine();
    if(ImGui::Button("Cancel", ImVec2(120.0f, 0.0f)) ||
       ImGui::IsKeyPressed(ImGuiKey_Escape, false)){
        scriptDeleteError_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::drawScriptsPanel(){
    ImGui::Begin("Scripts", nullptr, ImGuiWindowFlags_NoCollapse);

    if(!session_.isOpen()){
        ImGui::TextDisabled("Open a project to manage scripts.");
        ImGui::End();
        return;
    }

    Project& project = session_.project();
    const std::filesystem::path root = session_.root();
    const std::vector<ScriptInfo> scripts = collectProjectScripts(root);
    ObjectData* selected = selectedObject();

    ImGui::SeparatorText("New Script");
    ImGui::SetNextItemWidth(175.0f);
    ImGui::InputTextWithHint(
        "##NewScriptName",
        "Class name",
        newScriptName_,
        sizeof(newScriptName_)
    );
    ImGui::SameLine();
    static const char* const worldNames[] = {"3D", "2D"};
    ImGui::SetNextItemWidth(64.0f);
    ImGui::Combo("##NewScriptWorld", &newScriptWorld_, worldNames, 2);
    ImGui::SameLine();
    if(ImGui::Button("Create")){
        const std::string name = trimCopy(newScriptName_);
        std::string error;
        std::error_code filesystemError;
        if(!isValidScriptClassName(name)){
            error = "Name must be a valid C++ class identifier.";
        }else if(name == "MonoBehavior" || name == "MonoBehavior2D"){
            error = "That name is reserved by the engine.";
        }else{
            const std::string lowerName = scriptLower(name);
            for(const ScriptInfo& script : scripts){
                if(scriptLower(script.className) == lowerName){
                    error = "A script with this class name already exists.";
                    break;
                }
            }
            for(const auto& entry : project.objects){
                if(error.empty() &&
                   scriptLower(entry.second.className) == lowerName){
                    error = "An object already uses this class name.";
                }
            }
        }

        const std::filesystem::path scriptDir = root / "Scripts";
        const std::filesystem::path header =
            scriptDir / (name + ".hpp");
        const std::filesystem::path source =
            scriptDir / (name + ".cpp");
        if(error.empty() &&
           (std::filesystem::exists(header, filesystemError) ||
            std::filesystem::exists(source, filesystemError))){
            error = "The script file already exists.";
        }
        if(error.empty()){
            std::filesystem::create_directories(scriptDir, filesystemError);
            if(filesystemError){
                error = "Cannot create Scripts directory: " +
                    filesystemError.message();
            }
        }
        if(error.empty()){
            const bool twoD = newScriptWorld_ == 1;
            const std::string base = twoD ? "MonoBehavior2D" : "MonoBehavior";
            const std::string headerText =
                "#pragma once\n\n"
                "#include <engine/objects/" + base + ".hpp>\n\n"
                "class " + name + " : public " + base + " {\n"
                "public:\n"
                "    void onUpdate(double deltaSeconds) override;\n"
                "};\n";
            const std::string sourceText =
                "#include \"" + name + ".hpp\"\n\n"
                "void " + name + "::onUpdate(double deltaSeconds){\n"
                "    (void)deltaSeconds;\n"
                "}\n";
            std::ofstream headerFile(header, std::ios::binary);
            if(!headerFile){
                error = "Cannot write " + pathText(header);
            }else{
                headerFile << headerText;
                headerFile.close();
                std::ofstream sourceFile(source, std::ios::binary);
                if(!sourceFile){
                    error = "Cannot write " + pathText(source);
                    std::filesystem::remove(header, filesystemError);
                }else{
                    sourceFile << sourceText;
                    sourceFile.close();
                }
            }
        }

        if(error.empty()){
            newScriptName_[0] = '\0';
            scriptsPanelMessage_ = "Created Scripts/" + name + ".hpp and .cpp";
            setStatus(scriptsPanelMessage_);
            markStructureModified();
        }else{
            scriptsPanelMessage_ = error;
        }
    }

    if(!scriptsPanelMessage_.empty()){
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextWrapped("%s", scriptsPanelMessage_.c_str());
        ImGui::PopTextWrapPos();
    }

    ImGui::SeparatorText("Scripts");
    ImGui::BeginChild(
        "##ScriptList",
        ImVec2(0.0f, 0.0f),
        ImGuiChildFlags_Borders
    );
    if(scripts.empty()){
        ImGui::TextDisabled("No .hpp scripts found under Scripts/.");
    }

    for(const ScriptInfo& script : scripts){
        ImGui::PushID(script.relativePath.c_str());
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(script.className.c_str());
        ImGui::SameLine();
        if(!script.worldKnown){
            ImGui::TextDisabled("[unknown world]");
        }else if(script.world == World::TwoD){
            ImGui::TextDisabled("[2D]");
        }else{
            ImGui::TextDisabled("[3D]");
        }
        if(!script.hasSourceFile){
            ImGui::SameLine();
            ImGui::TextColored(
                ImVec4(1.0f, 0.58f, 0.35f, 1.0f),
                "[missing .cpp]"
            );
        }
        const int attached = attachedObjectCount(project, script);
        if(attached > 0){
            ImGui::SameLine();
            ImGui::TextDisabled("used by %d", attached);
        }

        const bool canAttach =
            selected != nullptr &&
            script.worldKnown &&
            script.world == selected->world &&
            script.hasSourceFile &&
            attached == 0;
        ImGui::BeginDisabled(!canAttach);
        if(ImGui::Button("Attach to Selected") && canAttach){
            selected->behaviors.push_back(script.relativePath);
            markStructureModified();
            setStatus("Attached " + script.className);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if(ImGui::Button("Delete")){
            requestDeleteScript(script.relativePath);
        }
        ImGui::Separator();
        ImGui::PopID();
    }
    ImGui::EndChild();

    ImGui::End();
}

} // namespace editor
