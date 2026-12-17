// Editor-driven incremental code generation outside the background build.
#include "Editor.hpp"

#include "codegen/CodeGenerator.hpp"

#include <imgui.h>

#include <filesystem>
#include <string>

namespace editor {
bool EditorApp::generatedCodeMissing() const{
    if(!session_.isOpen()){
        return true;
    }
    namespace fs = std::filesystem;
    const fs::path generatedDir = session_.root() / "Generated";
    std::error_code filesystemError;
    const fs::path requiredFiles[] = {
        "EngineState.hpp",
        "EngineState.cpp",
        "main.cpp",
        ".manifest.json"
    };
    for(const fs::path& file : requiredFiles){
        if(!fs::is_regular_file(generatedDir / file, filesystemError)){
            return true;
        }
    }
    for(const auto& entry : session_.project().objects){
        const fs::path header =
            generatedDir / "Classes" / (entry.second.className + ".hpp");
        const fs::path source =
            generatedDir / "Classes" / (entry.second.className + ".cpp");
        if(!fs::is_regular_file(header, filesystemError) ||
           !fs::is_regular_file(source, filesystemError)){
            return true;
        }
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
        setStatus("Code generation failed - see Validation");
    }
}


} // namespace editor
