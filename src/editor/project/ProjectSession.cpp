#include "ProjectSession.hpp"

#include "ProjectJson.hpp"
#include "editor/Strings.hpp"

#include <platform/EngineGPlatform.hpp>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <limits>
#include <ostream>
#include <sstream>
#include <system_error>
#include <utility>

namespace editor {

namespace {

std::filesystem::path normalizedRoot(const std::filesystem::path& root){
    std::error_code error;
    const std::filesystem::path absolute = std::filesystem::absolute(root, error);
    if(error){
        return root.lexically_normal();
    }
    return absolute.lexically_normal();
}

std::string pathText(const std::filesystem::path& path){
    return path.generic_string();
}

bool readTextFile(
    const std::filesystem::path& path,
    std::string& text,
    std::string& error
){
    std::ifstream stream(path, std::ios::binary);
    if(!stream){
        error = Strings::format(
            "engineg.project_session.error.cannot_open_file",
            pathText(path)
        );
        return false;
    }

    std::ostringstream buffer;
    buffer << stream.rdbuf();
    if(stream.bad()){
        error = Strings::format(
            "engineg.project_session.error.cannot_read_file",
            pathText(path)
        );
        return false;
    }
    text = buffer.str();
    return true;
}

bool writeTextFileAtomic(
    const std::filesystem::path& path,
    const std::string& text,
    std::string& error
){
    std::error_code filesystemError;
    if(!path.parent_path().empty()){
        std::filesystem::create_directories(path.parent_path(), filesystemError);
        if(filesystemError){
            error = Strings::format(
                "engineg.project_session.error.cannot_create_directory",
                pathText(path.parent_path()),
                filesystemError.message()
            );
            return false;
        }
    }

    std::filesystem::path temporary = path;
    temporary += ".tmp";

    {
        std::ofstream stream(
            temporary,
            std::ios::binary | std::ios::trunc
        );
        if(!stream){
            error = Strings::format(
                "engineg.project_session.error.cannot_open_for_writing",
                pathText(temporary)
            );
            return false;
        }

        stream.write(text.data(), static_cast<std::streamsize>(text.size()));
        stream.flush();
        if(!stream.good()){
            stream.close();
            std::filesystem::remove(temporary, filesystemError);
            error = Strings::format(
                "engineg.project_session.error.cannot_write_file",
                pathText(temporary)
            );
            return false;
        }
    }

    if(!engineg::platform::replaceFileAtomically(
           temporary,
           path,
           error
       )){
        std::filesystem::remove(temporary, filesystemError);
        return false;
    }

    return true;
}

bool isNumericObjectFilename(const std::string& filename, int& id){
    static constexpr const char* extension = ".json";
    if(filename.size() <= 5 ||
       filename.compare(filename.size() - 5, 5, extension) != 0){
        return false;
    }

    const std::string stem = filename.substr(0, filename.size() - 5);
    if(stem.empty()){
        return false;
    }

    std::uint64_t value = 0;
    for(char character : stem){
        if(character < '0' || character > '9'){
            return false;
        }
        value = value * 10 + static_cast<std::uint64_t>(character - '0');
        if(value > static_cast<std::uint64_t>(std::numeric_limits<int>::max())){
            return false;
        }
    }
    if(value == 0){
        return false;
    }

    id = static_cast<int>(value);
    return filename == std::to_string(id) + ".json";
}

std::string cmakeListsText(const ProjectData& data){
    std::string text;
    text += "cmake_minimum_required(VERSION 3.20)\n";
    text += "project(" + data.target + " LANGUAGES CXX)\n";
    text += "\n";
    text += "find_package(EngineG CONFIG REQUIRED)\n";
    text += "engineg_add_project(" + data.target + ")\n";
    return text;
}

const char* const kProjectGitignore =
    "/Bin/\n"
    "/Generated/\n"
    "*.tmp\n";

const char* const kDefaultAudioPipeline =
    "{\n"
    "    \"format\": \"engineg.audiopipeline\",\n"
    "    \"version\": 1,\n"
    "    \"sampleRate\": 48000,\n"
    "    \"maxVoices\": 64,\n"
    "    \"acoustics\": {\n"
    "        \"quality\": \"medium\",\n"
    "        \"maxDistance\": 100.0,\n"
    "        \"hrtf\": false\n"
    "    },\n"
    "    \"doppler\": {\n"
    "        \"enabled\": true,\n"
    "        \"speedOfSound\": 343.0,\n"
    "        \"metersPerUnit\": 1.0,\n"
    "        \"maxShift\": 0.5\n"
    "    },\n"
    "    \"buses\": [\n"
    "        {\n"
    "            \"name\": \"SFX\",\n"
    "            \"parent\": \"Master\",\n"
    "            \"gain\": 1.0,\n"
    "            \"effects\": [],\n"
    "            \"sends\": []\n"
    "        },\n"
    "        {\n"
    "            \"name\": \"Music\",\n"
    "            \"parent\": \"Master\",\n"
    "            \"gain\": 0.7,\n"
    "            \"effects\": [],\n"
    "            \"sends\": []\n"
    "        },\n"
    "        {\n"
    "            \"name\": \"Voice\",\n"
    "            \"parent\": \"Master\",\n"
    "            \"gain\": 1.0,\n"
    "            \"effects\": [],\n"
    "            \"sends\": []\n"
    "        },\n"
    "        {\n"
    "            \"name\": \"UI\",\n"
    "            \"parent\": \"Master\",\n"
    "            \"gain\": 1.0,\n"
    "            \"effects\": [],\n"
    "            \"sends\": []\n"
    "        }\n"
    "    ]\n"
    "}\n";

bool createTemplateDirectories(
    const std::filesystem::path& root,
    std::string& error
){
    const char* const directories[] = {
        "Assets/Images",
        "Assets/Models",
        "Assets/Shaders",
        "Assets/Skyboxes",
        "Assets/Audio",
        "Assets/Audio/Clips",
        "Assets/Audio/IR",
        "Scripts",
        "Bin",
        "Generated",
        "Objects"
    };

    for(const char* directory : directories){
        std::error_code filesystemError;
        std::filesystem::create_directories(root / directory, filesystemError);
        if(filesystemError){
            error = Strings::format(
                "engineg.project_session.error.cannot_create_path",
                pathText(root / directory),
                filesystemError.message()
            );
            return false;
        }
    }
    return true;
}

bool copyShaderTemplates(
    const std::filesystem::path& templateDir,
    const std::filesystem::path& projectRoot,
    std::string& error
){
    if(templateDir.empty()){
        return true;
    }

    std::error_code filesystemError;
    if(!std::filesystem::is_directory(templateDir, filesystemError)){
        error = Strings::format(
            "engineg.project_session.error.shader_template_missing",
            pathText(templateDir)
        );
        return false;
    }

    const std::filesystem::path target = projectRoot / "Assets" / "Shaders";
    std::filesystem::directory_iterator iterator(templateDir, filesystemError);
    const std::filesystem::directory_iterator end;
    if(filesystemError){
        error = Strings::format(
            "engineg.project_session.error.cannot_list_shader_templates",
            pathText(templateDir),
            filesystemError.message()
        );
        return false;
    }

    for(; iterator != end; iterator.increment(filesystemError)){
        if(filesystemError){
            error = Strings::format(
                "engineg.project_session.error.cannot_list_shader_templates",
                pathText(templateDir),
                filesystemError.message()
            );
            return false;
        }
        if(!iterator->is_regular_file(filesystemError)){
            filesystemError.clear();
            continue;
        }

        const std::filesystem::path destination =
            target / iterator->path().filename();
        std::filesystem::copy_file(
            iterator->path(),
            destination,
            std::filesystem::copy_options::overwrite_existing,
            filesystemError
        );
        if(filesystemError){
            error = Strings::format(
                "engineg.project_session.error.cannot_copy_shader_template",
                pathText(iterator->path()),
                filesystemError.message()
            );
            return false;
        }
    }

    return true;
}

bool loadObjectDirectory(
    const std::filesystem::path& root,
    Project& project,
    ValidationResult& issues,
    std::string& error
){
    const std::filesystem::path objectsDir = root / "Objects";
    std::error_code filesystemError;
    std::filesystem::directory_iterator iterator(objectsDir, filesystemError);
    const std::filesystem::directory_iterator end;
    if(filesystemError){
        error = Strings::format(
            "engineg.project_session.error.cannot_list_directory",
            pathText(objectsDir),
            filesystemError.message()
        );
        return false;
    }

    bool fatal = false;
    for(; iterator != end; iterator.increment(filesystemError)){
        if(filesystemError){
            error = Strings::format(
                "engineg.project_session.error.cannot_list_directory",
                pathText(objectsDir),
                filesystemError.message()
            );
            return false;
        }
        if(!iterator->is_regular_file(filesystemError)){
            filesystemError.clear();
            continue;
        }

        const std::string filename = iterator->path().filename().string();
        if(filename == "engine.json"){
            continue;
        }
        if(iterator->path().extension() != ".json"){
            continue;
        }

        int fileId = 0;
        if(!isNumericObjectFilename(filename, fileId)){
            issues.addError(
                "Objects/" + filename,
                Strings::getString(
                    "engineg.project_session.error.object_file_name_invalid"
                )
            );
            fatal = true;
            continue;
        }

        std::string text;
        if(!readTextFile(iterator->path(), text, error)){
            fatal = true;
            continue;
        }

        ObjectData object;
        const std::string location = "Objects/" + filename;
        if(!parseObject(text, object, issues, location)){
            fatal = true;
            continue;
        }

        if(object.id != fileId){
            issues.addError(
                location,
                Strings::format(
                    "engineg.project_session.error.object_id_mismatch",
                    object.id,
                    filename
                )
            );
            fatal = true;
            continue;
        }
        if(project.objects.count(object.id) != 0){
            issues.addError(
                location,
                Strings::format(
                    "engineg.project_session.error.duplicate_object_id",
                    object.id
                )
            );
            fatal = true;
            continue;
        }

        project.objects.emplace(object.id, std::move(object));
    }

    return !fatal;
}

} // namespace

bool ProjectSession::create(
    const std::filesystem::path& root,
    const ProjectCreateOptions& options,
    std::string& error
){
    error.clear();

    const std::filesystem::path normalized = normalizedRoot(root);
    Project newProject = makeNewProject(options.data);

    const ValidationResult initialValidation = validateProject(newProject, normalized);
    if(initialValidation.hasErrors()){
        error = Strings::format(
            "engineg.project_session.error.project_settings_invalid",
            initialValidation.summary()
        );
        return false;
    }

    std::error_code filesystemError;
    if(!options.shaderTemplateDir.empty() &&
       !std::filesystem::is_directory(options.shaderTemplateDir, filesystemError)){
        error = Strings::format(
            "engineg.project_session.error.shader_template_missing",
            pathText(options.shaderTemplateDir)
        );
        return false;
    }

    if(std::filesystem::exists(normalized, filesystemError)){
        if(filesystemError){
            error = Strings::format(
                "engineg.project_session.error.cannot_inspect",
                pathText(normalized),
                filesystemError.message()
            );
            return false;
        }
        if(!std::filesystem::is_directory(normalized, filesystemError)){
            error = Strings::format(
                "engineg.project_session.error.project_path_not_directory",
                pathText(normalized)
            );
            return false;
        }
        const bool empty = std::filesystem::is_empty(normalized, filesystemError);
        if(filesystemError){
            error = Strings::format(
                "engineg.project_session.error.cannot_inspect",
                pathText(normalized),
                filesystemError.message()
            );
            return false;
        }
        if(!empty){
            error = Strings::format(
                "engineg.project_session.error.project_directory_not_empty",
                pathText(normalized)
            );
            return false;
        }
    }else{
        std::filesystem::create_directories(normalized, filesystemError);
        if(filesystemError){
            error = Strings::format(
                "engineg.project_session.error.cannot_create_path",
                pathText(normalized),
                filesystemError.message()
            );
            return false;
        }
    }

    if(!createTemplateDirectories(normalized, error)){
        return false;
    }
    if(!copyShaderTemplates(options.shaderTemplateDir, normalized, error)){
        return false;
    }

    if(!writeTextFileAtomic(
           normalized / "data.json",
           serializeProjectData(newProject.data),
           error
       )){
        return false;
    }
    if(!writeTextFileAtomic(
           normalized / "Assets" / "Audio" / "pipeline.json",
           kDefaultAudioPipeline,
           error
       )){
        return false;
    }
    if(!writeTextFileAtomic(
           normalized / "Objects" / "engine.json",
           serializeEngineState(newProject.engine),
           error
       )){
        return false;
    }
    for(const auto& entry : newProject.objects){
        if(!writeTextFileAtomic(
               normalized / "Objects"
                   / (std::to_string(entry.first) + ".json"),
               serializeObject(entry.second),
               error
           )){
            return false;
        }
    }

    if(!writeTextFileAtomic(
           normalized / "CMakeLists.txt",
           cmakeListsText(newProject.data),
           error
       )){
        return false;
    }
    if(!writeTextFileAtomic(
           normalized / ".gitignore",
           kProjectGitignore,
           error
       )){
        return false;
    }

    root_ = normalized;
    project_ = std::move(newProject);
    open_ = true;
    validation_ = validateProject(project_, root_);
    return true;
}

bool ProjectSession::open(
    const std::filesystem::path& root,
    std::string& error
){
    error.clear();

    const std::filesystem::path normalized = normalizedRoot(root);
    std::error_code filesystemError;
    const std::filesystem::path dataPath = normalized / "data.json";
    const std::filesystem::path enginePath = normalized / "Objects" / "engine.json";

    if(!std::filesystem::is_regular_file(dataPath, filesystemError)){
        error = Strings::format(
            "engineg.project_session.error.missing_data_json",
            pathText(normalized)
        );
        return false;
    }
    if(!std::filesystem::is_regular_file(enginePath, filesystemError)){
        error = Strings::format(
            "engineg.project_session.error.missing_engine_json",
            pathText(normalized)
        );
        return false;
    }

    Project loaded;
    ValidationResult loadIssues;
    bool fatal = false;
    std::string readError;

    std::string text;
    if(!readTextFile(dataPath, text, readError)){
        loadIssues.addError("data.json", readError);
        fatal = true;
    }else if(!parseProjectData(text, loaded.data, loadIssues, "data.json")){
        fatal = true;
    }

    if(!readTextFile(enginePath, text, readError)){
        loadIssues.addError("Objects/engine.json", readError);
        fatal = true;
    }else if(!parseEngineState(text, loaded.engine, loadIssues, "Objects/engine.json")){
        fatal = true;
    }

    if(!loadObjectDirectory(normalized, loaded, loadIssues, readError)){
        if(!readError.empty()){
            loadIssues.addError("Objects", readError);
        }
        fatal = true;
    }

    if(fatal){
        error = Strings::format(
            "engineg.project_session.error.failed_to_load",
            loadIssues.summary()
        );
        return false;
    }

    // Skyboxes are a standard project folder. Older projects predate the
    // folder, so create it on open without touching existing assets.
    std::error_code skyboxFolderError;
    std::filesystem::create_directories(
        normalized / "Assets" / "Skyboxes",
        skyboxFolderError
    );

    loaded.refreshNextObjectId();
    const ValidationResult validation = validateProject(loaded, normalized);

    root_ = normalized;
    project_ = std::move(loaded);
    validation_ = validation;
    open_ = true;
    return true;
}

bool ProjectSession::save(std::string& error){
    error.clear();
    if(!open_){
        error = Strings::getString(
            "engineg.project_session.error.no_project_open"
        );
        return false;
    }

    for(const auto& entry : project_.objects){
        if(entry.second.id != entry.first){
            error = Strings::format(
                "engineg.project_session.error.save_key_mismatch",
                entry.first,
                entry.second.id
            );
            return false;
        }
    }

    if(!writeTextFileAtomic(
           root_ / "data.json",
           serializeProjectData(project_.data),
           error
       )){
        return false;
    }
    if(!writeTextFileAtomic(
           root_ / "Objects" / "engine.json",
           serializeEngineState(project_.engine),
           error
       )){
        return false;
    }

    for(const auto& entry : project_.objects){
        if(!writeTextFileAtomic(
               root_ / "Objects" / (std::to_string(entry.first) + ".json"),
               serializeObject(entry.second),
               error
           )){
            return false;
        }
    }

    // Remove files for objects that were deleted from the in-memory project.
    std::error_code filesystemError;
    const std::filesystem::path objectsDir = root_ / "Objects";
    std::filesystem::directory_iterator iterator(objectsDir, filesystemError);
    const std::filesystem::directory_iterator end;
    if(filesystemError){
        error = Strings::format(
            "engineg.project_session.error.cannot_list_directory",
            pathText(objectsDir),
            filesystemError.message()
        );
        return false;
    }

    for(; iterator != end; iterator.increment(filesystemError)){
        if(filesystemError){
            error = Strings::format(
                "engineg.project_session.error.cannot_list_directory",
                pathText(objectsDir),
                filesystemError.message()
            );
            return false;
        }
        if(!iterator->is_regular_file(filesystemError)){
            filesystemError.clear();
            continue;
        }

        const std::string filename = iterator->path().filename().string();
        int id = 0;
        if(filename == "engine.json" || !isNumericObjectFilename(filename, id)){
            continue;
        }
        if(project_.objects.count(id) != 0){
            continue;
        }

        std::filesystem::remove(iterator->path(), filesystemError);
        if(filesystemError){
            error = Strings::format(
                "engineg.project_session.error.cannot_remove_obsolete",
                pathText(iterator->path()),
                filesystemError.message()
            );
            return false;
        }
    }

    validation_ = validateProject(project_, root_);
    return true;
}

void ProjectSession::close(){
    root_.clear();
    project_ = Project{};
    validation_ = ValidationResult{};
    open_ = false;
}

ValidationResult ProjectSession::validate() const{
    return validateProject(project_, root_);
}

} // namespace editor
