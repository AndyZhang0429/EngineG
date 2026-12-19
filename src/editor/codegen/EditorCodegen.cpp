// Editor-driven incremental code generation outside the background build.
#include "Editor.hpp"

#include "codegen/CodeGenerator.hpp"

#include <imgui.h>

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_set>

namespace editor {
bool EditorApp::generatedCodeMissing() const{
    if(!session_.isOpen()){
        return true;
    }
    namespace fs = std::filesystem;
    const fs::path generatedDir = session_.root() / "Generated";
    std::error_code filesystemError;

    std::unordered_set<std::string> expectedFiles = {
        "EngineState.hpp",
        "EngineState.cpp",
        "main.cpp",
        ".manifest.json"
    };
    for(const auto& entry : session_.project().objects){
        expectedFiles.insert(
            "Classes/" + entry.second.className + ".hpp"
        );
        expectedFiles.insert(
            "Classes/" + entry.second.className + ".cpp"
        );
    }

    for(const std::string& file : expectedFiles){
        if(!fs::is_regular_file(generatedDir / file, filesystemError)){
            return true;
        }
    }

    // Generated/ can also contain classes for objects that were deleted while
    // the editor was closed, or while a previous editor session had already
    // cleared its dirty flags. Any file outside the expected set is stale.
    fs::recursive_directory_iterator iterator(
        generatedDir,
        fs::directory_options::skip_permission_denied,
        filesystemError
    );
    const fs::recursive_directory_iterator end;
    while(!filesystemError && iterator != end){
        const fs::directory_entry& entry = *iterator;
        std::error_code entryError;
        if(entry.is_regular_file(entryError) && !entryError){
            const std::string relative = entry.path()
                .lexically_relative(generatedDir)
                .generic_string();
            if(expectedFiles.count(relative) == 0){
                return true;
            }
        }
        iterator.increment(filesystemError);
    }
    if(filesystemError){
        return true;
    }

    // The manifest is what CodeGenerator::generate() uses to detect stale
    // class files. If it no longer matches the object set, run a full
    // regeneration even when all expected files happen to exist.
    std::ifstream manifestFile(generatedDir / ".manifest.json", std::ios::binary);
    if(!manifestFile){
        return true;
    }
    const nlohmann::json manifest =
        nlohmann::json::parse(manifestFile, nullptr, false);
    if(manifest.is_discarded() || !manifest.is_object()){
        return true;
    }
    const auto manifestFiles = manifest.find("files");
    if(manifestFiles == manifest.end() || !manifestFiles->is_array()){
        return true;
    }
    std::unordered_set<std::string> listedFiles;
    for(const auto& file : *manifestFiles){
        if(!file.is_string()){
            return true;
        }
        listedFiles.insert(file.get<std::string>());
    }
    if(listedFiles != expectedFiles){
        return true;
    }
    return false;
}

void EditorApp::serviceIncrementalCodegen(){
    if(!session_.isOpen() || runtimeActive_ || buildJob_){
        return;
    }

    if(selectedObjectId_ != lastCodegenSelectionId_){
        lastCodegenSelectionId_ = selectedObjectId_;
        codegenFailed_ = false;
        if(selectedObjectId_ > 0){
            codegenDirtyObjects_.insert(selectedObjectId_);
        }
    }

    if(ImGui::IsAnyItemActive() || gizmoDragging_ || codegenFailed_){
        return;
    }
    if(!codegenFullDirty_ && codegenDirtyObjects_.empty()){
        return;
    }

    std::string error;
    bool success = true;
    if(codegenFullDirty_ || generatedCodeMissing()){
        success = CodeGenerator::generate(
            session_.project(),
            session_.root(),
            error
        );
        if(success){
            codegenFullDirty_ = false;
            codegenDirtyObjects_.clear();
        }
    }else{
        for(const int objectId : codegenDirtyObjects_){
            if(session_.project().findObject(objectId) == nullptr){
                continue;
            }
            if(!CodeGenerator::generateObject(
                   session_.project(),
                   session_.root(),
                   objectId,
                   error
               )){
                success = false;
                break;
            }
        }
        if(success){
            codegenDirtyObjects_.clear();
        }
    }

    if(success){
        codegenFailed_ = false;
        codegenError_.clear();
    }else{
        codegenFailed_ = true;
        codegenError_ = error;
        setStatus(Strings::getString("engineg.codegen.status.failed"));
    }
}


} // namespace editor
