// Unity-style project file/folder rename with path-reference updates.
#include "Editor.hpp"
#include "EditorShared.hpp"
#include "editor/Strings.hpp"
#include "scripts/ScriptCatalog.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

namespace editor {

namespace {

namespace fs = std::filesystem;

bool startsWithCaseInsensitive(
    const std::string& value,
    const std::string& prefix
){
    return value.size() >= prefix.size() &&
        lowerAscii(value.substr(0, prefix.size())) == lowerAscii(prefix);
}

std::string pathKey(const fs::path& path){
    return lowerAscii(path.lexically_normal().generic_u8string());
}

bool isIdentifierCharacter(char character){
    const unsigned char value = static_cast<unsigned char>(character);
    return (value >= 'a' && value <= 'z') ||
           (value >= 'A' && value <= 'Z') ||
           (value >= '0' && value <= '9') ||
           value == '_';
}

bool isPathSameOrInside(
    const fs::path& target,
    const fs::path& oldAbsolute,
    bool oldIsDirectory
){
    const std::string targetKey = pathKey(target);
    const std::string oldKey = pathKey(oldAbsolute);
    if(targetKey == oldKey){
        return true;
    }
    if(!oldIsDirectory || targetKey.size() <= oldKey.size()){
        return false;
    }
    return targetKey.compare(0, oldKey.size(), oldKey) == 0 &&
           targetKey[oldKey.size()] == '/';
}

fs::path remapTargetPath(
    const fs::path& target,
    const fs::path& oldAbsolute,
    const fs::path& newAbsolute,
    bool oldIsDirectory
){
    if(!oldIsDirectory || pathKey(target) == pathKey(oldAbsolute)){
        return newAbsolute;
    }
    const std::string targetGeneric =
        target.lexically_normal().generic_u8string();
    const std::string oldGeneric =
        oldAbsolute.lexically_normal().generic_u8string();
    if(targetGeneric.size() <= oldGeneric.size()){
        return newAbsolute;
    }
    std::string suffix = targetGeneric.substr(oldGeneric.size());
    if(!suffix.empty() && suffix.front() == '/'){
        suffix.erase(0, 1);
    }
    if(suffix.empty()){
        return newAbsolute;
    }
    return (newAbsolute / fs::u8path(suffix)).lexically_normal();
}

bool remapStoredPath(
    std::string& value,
    const fs::path& baseDirectory,
    const fs::path& oldAbsolute,
    const fs::path& newAbsolute,
    bool oldIsDirectory
){
    if(value.empty()){
        return false;
    }
    const fs::path stored = fs::u8path(value);
    const bool wasAbsolute = stored.is_absolute();
    const fs::path target = (
        wasAbsolute ? stored : baseDirectory / stored
    ).lexically_normal();
    if(!isPathSameOrInside(target, oldAbsolute, oldIsDirectory)){
        return false;
    }

    const fs::path newTarget = remapTargetPath(
        target,
        oldAbsolute,
        newAbsolute,
        oldIsDirectory
    );
    fs::path newStored;
    if(wasAbsolute){
        newStored = newTarget;
    }else{
        newStored = newTarget.lexically_relative(baseDirectory);
        if(newStored.empty()){
            newStored = newTarget;
        }
    }
    newStored = newStored.lexically_normal();
    const std::string newValue = newStored.generic_u8string();
    if(newValue == value){
        return false;
    }
    value = newValue;
    return true;
}

bool isValidEntryName(const std::string& name){
    if(name.empty() || name == "." || name == ".."){
        return false;
    }
    if(name.back() == ' ' || name.back() == '.'){
        return false;
    }
    for(const unsigned char character : name){
        if(character < 32 || character == 127){
            return false;
        }
        switch(character){
            case '<':
            case '>':
            case ':':
            case '"':
            case '/':
            case '\\':
            case '|':
            case '?':
            case '*':
                return false;
            default:
                break;
        }
    }
    return true;
}

bool readTextFile(const fs::path& path, std::string& content){
    std::ifstream stream(path, std::ios::binary);
    if(!stream){
        return false;
    }
    content.assign(
        std::istreambuf_iterator<char>(stream),
        std::istreambuf_iterator<char>()
    );
    return true;
}

bool writeTextFile(const fs::path& path, const std::string& content){
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if(!stream){
        return false;
    }
    stream.write(content.data(), static_cast<std::streamsize>(content.size()));
    return stream.good();
}

bool renamePathOnDisk(
    const fs::path& oldPath,
    const fs::path& newPath,
    std::string& error
){
    std::error_code filesystemError;
    if(pathKey(oldPath) == pathKey(newPath)){
        for(int attempt = 0; attempt < 1000; ++attempt){
            const fs::path temporary = oldPath.parent_path() /
                fs::u8path(
                    ".engineg-rename-" + std::to_string(attempt) + "-" +
                    oldPath.filename().u8string()
                );
            std::error_code existsError;
            if(fs::exists(temporary, existsError)){
                continue;
            }
            fs::rename(oldPath, temporary, filesystemError);
            if(filesystemError){
                error = Strings::format(
                    "engineg.rename.error.cannot_rename",
                    oldPath.generic_u8string(),
                    filesystemError.message()
                );
                return false;
            }
            fs::rename(temporary, newPath, filesystemError);
            if(filesystemError){
                const std::string reason = filesystemError.message();
                std::error_code restoreError;
                fs::rename(temporary, oldPath, restoreError);
                error = Strings::format(
                    "engineg.rename.error.cannot_rename_to",
                    oldPath.generic_u8string(),
                    newPath.generic_u8string(),
                    reason
                );
                return false;
            }
            return true;
        }
        error = Strings::format(
            "engineg.rename.error.temp_path",
            oldPath.generic_u8string()
        );
        return false;
    }

    fs::rename(oldPath, newPath, filesystemError);
    if(filesystemError){
        error = Strings::format(
            "engineg.rename.error.cannot_rename_to",
            oldPath.generic_u8string(),
            newPath.generic_u8string(),
            filesystemError.message()
        );
        return false;
    }
    return true;
}

std::string replaceIdentifier(
    const std::string& text,
    const std::string& oldName,
    const std::string& newName
){
    if(oldName.empty() || oldName == newName){
        return text;
    }

    std::string result;
    result.reserve(text.size());
    std::size_t position = 0;
    while(true){
        const std::size_t found = text.find(oldName, position);
        if(found == std::string::npos){
            result.append(text, position, std::string::npos);
            break;
        }
        const std::size_t after = found + oldName.size();
        const bool beforeBoundary =
            found == 0 || !isIdentifierCharacter(text[found - 1]);
        const bool afterBoundary =
            after == text.size() || !isIdentifierCharacter(text[after]);
        if(beforeBoundary && afterBoundary){
            result.append(text, position, found - position);
            result.append(newName);
            position = after;
        }else{
            result.append(text, position, after - position);
            position = after;
        }
    }
    return result;
}

bool updateProjectFileReferences(
    Project& project,
    const fs::path& projectRoot,
    const fs::path& oldAbsolute,
    const fs::path& newAbsolute,
    bool oldIsDirectory
){
    const fs::path modelsBase = projectRoot / "Assets" / "Models";
    const fs::path shadersBase = projectRoot / "Assets" / "Shaders";
    const fs::path imagesBase = projectRoot / "Assets" / "Images";
    const fs::path videosBase = projectRoot / "Assets" / "Videos";
    const fs::path skyboxesBase = projectRoot / "Assets" / "Skyboxes";
    bool changed = false;

    for(auto& entry : project.objects){
        ObjectData& object = entry.second;

        if(object.props.mesh.has_value()){
            changed |= remapStoredPath(
                object.props.mesh->source,
                modelsBase,
                oldAbsolute,
                newAbsolute,
                oldIsDirectory
            );
        }
        if(object.props.shader.has_value()){
            changed |= remapStoredPath(
                object.props.shader->config,
                shadersBase,
                oldAbsolute,
                newAbsolute,
                oldIsDirectory
            );
        }
        if(object.props.sprite.has_value()){
            changed |= remapStoredPath(
                object.props.sprite->source,
                imagesBase,
                oldAbsolute,
                newAbsolute,
                oldIsDirectory
            );
        }
        if(object.props.svg.has_value()){
            changed |= remapStoredPath(
                object.props.svg->source,
                imagesBase,
                oldAbsolute,
                newAbsolute,
                oldIsDirectory
            );
        }
        if(object.props.video.has_value()){
            changed |= remapStoredPath(
                object.props.video->source,
                videosBase,
                oldAbsolute,
                newAbsolute,
                oldIsDirectory
            );
        }
        if(object.props.particleSystem.has_value()){
            changed |= remapStoredPath(
                object.props.particleSystem->texture,
                imagesBase,
                oldAbsolute,
                newAbsolute,
                oldIsDirectory
            );
        }
        if(object.props.particleSystem2D.has_value()){
            changed |= remapStoredPath(
                object.props.particleSystem2D->texture,
                imagesBase,
                oldAbsolute,
                newAbsolute,
                oldIsDirectory
            );
        }
        if(object.props.camera.has_value()){
            changed |= remapStoredPath(
                object.props.camera->raytracingShader,
                shadersBase,
                oldAbsolute,
                newAbsolute,
                oldIsDirectory
            );
            changed |= remapStoredPath(
                object.props.camera->skybox,
                skyboxesBase,
                oldAbsolute,
                newAbsolute,
                oldIsDirectory
            );
        }
        for(std::string& behavior : object.behaviors){
            changed |= remapStoredPath(
                behavior,
                projectRoot,
                oldAbsolute,
                newAbsolute,
                oldIsDirectory
            );
        }
    }

    for(PipelineToolData& tool : project.engine.pipelineTools){
        if(tool.kind == PipelineToolKind::Image){
            changed |= remapStoredPath(
                tool.image,
                imagesBase,
                oldAbsolute,
                newAbsolute,
                oldIsDirectory
            );
        }
    }

    return changed;
}

void updateShaderConfigReferences(
    const fs::path& projectRoot,
    const fs::path& oldAbsolute,
    const fs::path& newAbsolute,
    bool oldIsDirectory,
    std::string& warnings
){
    const fs::path shaderRoot = projectRoot / "Assets" / "Shaders";
    if(!isPathSameOrInside(oldAbsolute, shaderRoot, true)){
        return;
    }

    static const char* const keys[] = {
        "vertex",
        "fragment",
        "skinVertex",
        "skinFragment",
        "shader"
    };

    std::error_code iteratorError;
    fs::recursive_directory_iterator iterator(
        shaderRoot,
        fs::directory_options::skip_permission_denied,
        iteratorError
    );
    const fs::recursive_directory_iterator end;
    while(!iteratorError && iterator != end){
        const fs::directory_entry& entry = *iterator;
        std::error_code entryError;
        if(entry.is_regular_file(entryError) && !entryError &&
           lowerAscii(entry.path().extension().u8string()) == ".json"){
            const fs::path jsonPath = entry.path();
            std::ifstream input(jsonPath, std::ios::binary);
            nlohmann::ordered_json document;
            bool parsed = false;
            if(input){
                try{
                    input >> document;
                    parsed = true;
                }catch(const nlohmann::json::exception&){
                    parsed = false;
                }
            }
            if(parsed && document.is_object()){
                bool modified = false;
                for(const char* key : keys){
                    const auto found = document.find(key);
                    if(found == document.end() || !found->is_string()){
                        continue;
                    }
                    const std::string value = found->get<std::string>();
                    if(value.empty()){
                        continue;
                    }
                    const fs::path stored = fs::u8path(value);
                    const fs::path target = (
                        stored.is_absolute()
                            ? stored
                            : jsonPath.parent_path() / stored
                    ).lexically_normal();
                    if(!isPathSameOrInside(
                           target,
                           oldAbsolute,
                           oldIsDirectory
                       )){
                        continue;
                    }
                    const fs::path newTarget = remapTargetPath(
                        target,
                        oldAbsolute,
                        newAbsolute,
                        oldIsDirectory
                    );
                    fs::path newStored = newTarget.lexically_relative(
                        jsonPath.parent_path()
                    );
                    if(newStored.empty()){
                        newStored = newTarget;
                    }
                    newStored = newStored.lexically_normal();
                    const std::string newValue =
                        newStored.generic_u8string();
                    if(newValue != value){
                        found.value() = newValue;
                        modified = true;
                    }
                }
                if(modified){
                    std::ofstream output(
                        jsonPath,
                        std::ios::binary | std::ios::trunc
                    );
                    if(!output){
                        warnings += Strings::format(
                            "engineg.rename.warning.could_not_update",
                            jsonPath.generic_u8string()
                        );
                    }else{
                        output << document.dump(4, ' ', false) << '\n';
                        if(!output.good()){
                            warnings += Strings::format(
                                "engineg.rename.warning.could_not_update",
                                jsonPath.generic_u8string()
                            );
                        }
                    }
                }
            }
        }
        iterator.increment(iteratorError);
    }
}

void updateSkyboxJsonReferences(
    const fs::path& projectRoot,
    const fs::path& oldAbsolute,
    const fs::path& newAbsolute,
    bool oldIsDirectory,
    std::string& warnings
){
    const fs::path skyboxRoot = projectRoot / "Assets" / "Skyboxes";
    if(!isPathSameOrInside(oldAbsolute, skyboxRoot, true)){
        return;
    }

    static const char* const topLevelKeys[] = {"vertex", "fragment"};
    static const char* const faceKeys[] = {
        "positiveX", "negativeX", "positiveY",
        "negativeY", "positiveZ", "negativeZ"
    };

    std::error_code iteratorError;
    fs::recursive_directory_iterator iterator(
        skyboxRoot,
        fs::directory_options::skip_permission_denied,
        iteratorError
    );
    const fs::recursive_directory_iterator end;
    while(!iteratorError && iterator != end){
        const fs::directory_entry& entry = *iterator;
        std::error_code entryError;
        if(entry.is_regular_file(entryError) && !entryError &&
           lowerAscii(entry.path().extension().u8string()) == ".json"){
            const fs::path jsonPath = entry.path();
            std::ifstream input(jsonPath, std::ios::binary);
            nlohmann::ordered_json document;
            bool parsed = false;
            if(input){
                try{
                    input >> document;
                    parsed = true;
                }catch(const nlohmann::json::exception&){
                    parsed = false;
                }
            }
            if(parsed && document.is_object()){
                bool modified = false;
                const auto remapValue = [&](nlohmann::ordered_json& value){
                    if(!value.is_string()){
                        return;
                    }
                    const std::string oldValue = value.get<std::string>();
                    if(oldValue.empty()){
                        return;
                    }
                    const fs::path stored = fs::u8path(oldValue);
                    const fs::path target = (
                        stored.is_absolute()
                            ? stored
                            : jsonPath.parent_path() / stored
                    ).lexically_normal();
                    if(!isPathSameOrInside(
                           target,
                           oldAbsolute,
                           oldIsDirectory
                       )){
                        return;
                    }
                    const fs::path newTarget = remapTargetPath(
                        target,
                        oldAbsolute,
                        newAbsolute,
                        oldIsDirectory
                    );
                    fs::path newStored = newTarget.lexically_relative(
                        jsonPath.parent_path()
                    );
                    if(newStored.empty()){
                        newStored = newTarget;
                    }
                    newStored = newStored.lexically_normal();
                    const std::string newValue =
                        newStored.generic_u8string();
                    if(newValue != oldValue){
                        value = newValue;
                        modified = true;
                    }
                };

                for(const char* key : topLevelKeys){
                    const auto found = document.find(key);
                    if(found != document.end()){
                        remapValue(*found);
                    }
                }
                const auto faces = document.find("faces");
                if(faces != document.end() && faces->is_object()){
                    for(const char* key : faceKeys){
                        const auto found = faces->find(key);
                        if(found != faces->end()){
                            remapValue(*found);
                        }
                    }
                }

                if(modified){
                    std::ofstream output(
                        jsonPath,
                        std::ios::binary | std::ios::trunc
                    );
                    if(!output){
                        warnings += Strings::format(
                            "engineg.rename.warning.could_not_update",
                            jsonPath.generic_u8string()
                        );
                    }else{
                        output << document.dump(4, ' ', false) << '\n';
                        if(!output.good()){
                            warnings += Strings::format(
                                "engineg.rename.warning.could_not_update",
                                jsonPath.generic_u8string()
                            );
                        }
                    }
                }
            }
        }
        iterator.increment(iteratorError);
    }
}

bool renameScriptSource(
    const fs::path& projectRoot,
    Project& project,
    const fs::path& oldRelative,
    const fs::path& newRelative,
    bool& projectChanged,
    std::string& error
){
    projectChanged = false;
    const std::string oldExtension =
        lowerAscii(oldRelative.extension().u8string());
    const std::string newExtension =
        lowerAscii(newRelative.extension().u8string());
    if(oldExtension != newExtension ||
       (oldExtension != ".hpp" && oldExtension != ".cpp")){
        error = Strings::getString(
            "engineg.rename.error.script_extension"
        );
        return false;
    }

    const std::string oldStem = oldRelative.stem().u8string();
    const std::string newStem = newRelative.stem().u8string();
    if(!isValidScriptClassName(newStem)){
        error = Strings::getString(
            "engineg.rename.error.script_identifier"
        );
        return false;
    }
    if(newStem == "MonoBehavior" || newStem == "MonoBehavior2D"){
        error = Strings::getString(
            "engineg.rename.error.script_reserved"
        );
        return false;
    }

    fs::path oldHpp = oldRelative;
    oldHpp.replace_extension(".hpp");
    fs::path newHpp = newRelative;
    newHpp.replace_extension(".hpp");
    fs::path oldCpp = oldRelative;
    oldCpp.replace_extension(".cpp");
    fs::path newCpp = newRelative;
    newCpp.replace_extension(".cpp");

    const fs::path oldBehaviorPath = [&](){
        fs::path path = oldRelative;
        path.replace_extension();
        return path;
    }();
    const std::string oldBehaviorKey = lowerAscii(
        normalizeBehaviorPath(oldBehaviorPath.generic_u8string())
    );

    const std::vector<ScriptInfo> scripts =
        collectProjectScripts(projectRoot);
    for(const ScriptInfo& script : scripts){
        if(lowerAscii(script.className) != lowerAscii(newStem)){
            continue;
        }
        const std::string scriptKey = lowerAscii(
            normalizeBehaviorPath(script.relativePath)
        );
        if(scriptKey != oldBehaviorKey){
            error = Strings::format(
                "engineg.rename.error.script_class_exists",
                newStem
            );
            return false;
        }
    }
    for(const auto& entry : project.objects){
        if(lowerAscii(entry.second.className) == lowerAscii(newStem)){
            error = Strings::format(
                "engineg.rename.error.object_class_exists",
                newStem
            );
            return false;
        }
    }

    std::error_code filesystemError;
    const bool hasOldHpp = fs::is_regular_file(oldHpp, filesystemError);
    filesystemError.clear();
    const bool hasOldCpp = fs::is_regular_file(oldCpp, filesystemError);
    if(!hasOldHpp && !hasOldCpp){
        error = Strings::getString(
            "engineg.rename.error.script_sources_missing"
        );
        return false;
    }

    const auto targetCollides = [&](
        const fs::path& target,
        const fs::path& correspondingOld
    ){
        std::error_code existsError;
        if(!fs::exists(target, existsError) || existsError){
            return false;
        }
        std::error_code equivalentError;
        if(fs::equivalent(
               target,
               correspondingOld,
               equivalentError
           ) && !equivalentError){
            return false;
        }
        return true;
    };
    if(targetCollides(newHpp, oldHpp) || targetCollides(newCpp, oldCpp)){
        error = Strings::getString(
            "engineg.rename.error.target_exists"
        );
        return false;
    }

    std::string oldHppContent;
    std::string oldCppContent;
    if(hasOldHpp && !readTextFile(oldHpp, oldHppContent)){
        error = Strings::format(
            "engineg.rename.error.cannot_read",
            oldHpp.generic_u8string()
        );
        return false;
    }
    if(hasOldCpp && !readTextFile(oldCpp, oldCppContent)){
        error = Strings::format(
            "engineg.rename.error.cannot_read",
            oldCpp.generic_u8string()
        );
        return false;
    }
    const std::string newHppContent =
        replaceIdentifier(oldHppContent, oldStem, newStem);
    const std::string newCppContent =
        replaceIdentifier(oldCppContent, oldStem, newStem);

    bool renamedHpp = false;
    bool renamedCpp = false;
    if(hasOldHpp){
        if(!renamePathOnDisk(oldHpp, newHpp, error)){
            return false;
        }
        renamedHpp = true;
    }
    if(hasOldCpp){
        if(!renamePathOnDisk(oldCpp, newCpp, error)){
            if(renamedHpp){
                std::string ignored;
                renamePathOnDisk(newHpp, oldHpp, ignored);
            }
            return false;
        }
        renamedCpp = true;
    }

    if(renamedHpp && !writeTextFile(newHpp, newHppContent)){
        error = Strings::format(
            "engineg.rename.error.cannot_write",
            newHpp.generic_u8string()
        );
        return false;
    }
    if(renamedCpp && !writeTextFile(newCpp, newCppContent)){
        error = Strings::format(
            "engineg.rename.error.cannot_write",
            newCpp.generic_u8string()
        );
        return false;
    }

    fs::path newBehaviorPath = newRelative;
    newBehaviorPath.replace_extension();
    const std::string newBehavior =
        newBehaviorPath.generic_u8string();

    for(auto& entry : project.objects){
        for(std::string& behavior : entry.second.behaviors){
            if(lowerAscii(normalizeBehaviorPath(behavior)) != oldBehaviorKey){
                continue;
            }
            if(behavior != newBehavior){
                behavior = newBehavior;
                projectChanged = true;
            }
        }
    }
    return true;
}

} // namespace

bool EditorApp::renameFileEntry(
    const std::string& oldRelativePath,
    const std::string& newName,
    std::string& newRelativePath,
    std::string& error
){
    newRelativePath.clear();
    error.clear();

    if(!session_.isOpen()){
        error = Strings::getString("engineg.rename.error.no_project");
        return false;
    }
    if(oldRelativePath.empty()){
        error = Strings::getString("engineg.rename.error.no_selection");
        return false;
    }
    if(!isValidEntryName(newName)){
        error = Strings::getString("engineg.rename.error.invalid_name");
        return false;
    }

    const fs::path projectRoot = session_.root();
    fs::path oldRelative = fs::u8path(oldRelativePath).lexically_normal();
    if(oldRelative.empty() || oldRelative.has_root_path()){
        error = Strings::getString("engineg.rename.error.invalid_path");
        return false;
    }
    for(const fs::path& component : oldRelative){
        if(component == ".."){
            error = Strings::getString(
                "engineg.rename.error.outside_project"
            );
            return false;
        }
    }
    const std::string oldGeneric = oldRelative.generic_u8string();
    const bool underAssets = startsWithCaseInsensitive(oldGeneric, "Assets/");
    const bool underScripts = startsWithCaseInsensitive(oldGeneric, "Scripts/");
    if(!underAssets && !underScripts){
        error = Strings::getString(
            "engineg.rename.error.only_assets_scripts"
        );
        return false;
    }

    const fs::path oldAbsolute = (projectRoot / oldRelative).lexically_normal();
    std::error_code filesystemError;
    if(!fs::exists(oldAbsolute, filesystemError) || filesystemError){
        error = Strings::getString(
            "engineg.rename.error.no_longer_exists"
        );
        return false;
    }
    const bool oldIsDirectory = fs::is_directory(oldAbsolute, filesystemError);
    if(filesystemError){
        error = Strings::format(
            "engineg.rename.error.cannot_inspect_path",
            filesystemError.message()
        );
        return false;
    }

        if(oldIsDirectory){
        const std::string key = lowerAscii(oldGeneric);
        if(key == "assets/models" ||
           key == "assets/shaders" ||
           key == "assets/images" ||
           key == "assets/skyboxes" ||
           key == "assets" ||
           key == "scripts"){
            error = Strings::getString(
                "engineg.rename.error.protected_folder"
            );
            return false;
        }
    }

    const fs::path newRelative = (
        oldRelative.parent_path() / fs::u8path(newName)
    ).lexically_normal();
    if(newRelative.filename().u8string() == oldRelative.filename().u8string()){
        error = Strings::getString("engineg.rename.error.unchanged");
        return false;
    }
    const fs::path newAbsolute = (projectRoot / newRelative).lexically_normal();
    const bool caseOnly = pathKey(oldAbsolute) == pathKey(newAbsolute);
    std::error_code existsError;
    const bool targetExists = fs::exists(newAbsolute, existsError);
    if(existsError){
        error = Strings::format(
            "engineg.rename.error.cannot_inspect_target",
            existsError.message()
        );
        return false;
    }
    if(targetExists){
        std::error_code equivalentError;
        const bool sameEntry = caseOnly &&
            fs::equivalent(oldAbsolute, newAbsolute, equivalentError) &&
            !equivalentError;
        if(!sameEntry){
            error = Strings::getString(
                "engineg.rename.error.target_exists_folder"
            );
            return false;
        }
    }

    const std::string oldExtension =
        lowerAscii(oldRelative.extension().u8string());
    const bool scriptSource =
        !oldIsDirectory &&
        underScripts &&
        (oldExtension == ".hpp" || oldExtension == ".cpp");
    if(scriptSource){
        bool projectChanged = false;
        if(!renameScriptSource(
               projectRoot,
               session_.project(),
               oldRelative,
               newRelative,
               projectChanged,
               error
           )){
            return false;
        }
        if(projectChanged){
            markStructureModified();
        }else{
            validationDirty_ = true;
        }
        newRelativePath = newRelative.generic_u8string();
        setStatus(Strings::format(
            "engineg.rename.status.renamed",
            oldRelative.filename().u8string(),
            newRelative.filename().u8string()
        ));
        return true;
    }

    if(!renamePathOnDisk(oldAbsolute, newAbsolute, error)){
        return false;
    }

    bool projectChanged = updateProjectFileReferences(
        session_.project(),
        projectRoot,
        oldAbsolute,
        newAbsolute,
        oldIsDirectory
    );
    std::string warnings;
    updateShaderConfigReferences(
        projectRoot,
        oldAbsolute,
        newAbsolute,
        oldIsDirectory,
        warnings
    );
    updateSkyboxJsonReferences(
        projectRoot,
        oldAbsolute,
        newAbsolute,
        oldIsDirectory,
        warnings
    );
    if(projectChanged){
        markStructureModified();
    }else{
        validationDirty_ = true;
    }

    newRelativePath = newRelative.generic_u8string();
    setStatus(
        Strings::format(
            "engineg.rename.status.renamed",
            oldRelative.filename().u8string(),
            newRelative.filename().u8string()
        ) +
        (warnings.empty() ? std::string{} : ";" + warnings)
    );
    return true;
}

} // namespace editor
