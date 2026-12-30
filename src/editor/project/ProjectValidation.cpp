#include "ProjectValidation.hpp"
#include "editor/Strings.hpp"
#include "engine/audio/AudioPipeline.hpp"

#include "editor/pipeline/PipelineModel.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <functional>
#include <sstream>
#include <queue>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include <nlohmann/json.hpp>

namespace editor {

void ValidationResult::addError(
    const std::string& location,
    const std::string& message
){
    issues.push_back(ValidationIssue{Severity::Error, location, message});
}

void ValidationResult::addWarning(
    const std::string& location,
    const std::string& message
){
    issues.push_back(ValidationIssue{Severity::Warning, location, message});
}

bool ValidationResult::hasErrors() const{
    return errorCount() > 0;
}

bool ValidationResult::hasWarnings() const{
    return warningCount() > 0;
}

std::size_t ValidationResult::errorCount() const{
    return static_cast<std::size_t>(std::count_if(
        issues.begin(),
        issues.end(),
        [](const ValidationIssue& issue){
            return issue.severity == Severity::Error;
        }
    ));
}

std::size_t ValidationResult::warningCount() const{
    return static_cast<std::size_t>(std::count_if(
        issues.begin(),
        issues.end(),
        [](const ValidationIssue& issue){
            return issue.severity == Severity::Warning;
        }
    ));
}

std::string ValidationResult::summary() const{
    std::string text;
    for(const ValidationIssue& issue : issues){
        text += issue.severity == Severity::Error
            ? Strings::getString("engineg.validation.severity.error")
            : Strings::getString("engineg.validation.severity.warning");
        if(!issue.location.empty()){
            text += issue.location;
            text += ": ";
        }
        text += issue.message;
        text += '\n';
    }
    return text;
}

namespace {

constexpr double kPi = 3.14159265358979323846;

std::string objectLocation(int id){
    return "Objects/" + std::to_string(id) + ".json";
}

bool isAsciiAlpha(char character){
    return (character >= 'a' && character <= 'z') ||
           (character >= 'A' && character <= 'Z');
}

bool isAsciiDigit(char character){
    return character >= '0' && character <= '9';
}

bool isIdentifier(const std::string& value){
    if(value.empty() || (!isAsciiAlpha(value.front()) && value.front() != '_')){
        return false;
    }
    for(char character : value){
        if(!isAsciiAlpha(character) &&
           !isAsciiDigit(character) &&
           character != '_'){
            return false;
        }
    }
    return true;
}

std::string lowerAscii(std::string value){
    for(char& character : value){
        if(character >= 'A' && character <= 'Z'){
            character = static_cast<char>(character - 'A' + 'a');
        }
    }
    return value;
}

std::string trimCopy(const std::string& value){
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

bool hasSuffix(const std::string& value, const std::string& suffix){
    return value.size() >= suffix.size() &&
           value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
}

const std::unordered_set<std::string>& cppKeywords(){
    static const std::unordered_set<std::string> keywords = {
        "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand",
        "bitor", "bool", "break", "case", "catch", "char", "char16_t",
        "char32_t", "class", "compl", "const", "constexpr", "const_cast",
        "continue", "decltype", "default", "delete", "do", "double",
        "dynamic_cast", "else", "enum", "explicit", "export", "extern",
        "false", "float", "for", "friend", "goto", "if", "inline", "int",
        "long", "mutable", "namespace", "new", "noexcept", "not", "not_eq",
        "nullptr", "operator", "or", "or_eq", "private", "protected",
        "public", "register", "reinterpret_cast", "return", "short",
        "signed", "sizeof", "static", "static_assert", "static_cast",
        "struct", "switch", "template", "this", "thread_local", "throw",
        "true", "try", "typedef", "typeid", "typename", "union", "unsigned",
        "using", "virtual", "void", "volatile", "wchar_t", "while", "xor",
        "xor_eq"
    };
    return keywords;
}

const std::unordered_set<std::string>& reservedTypeNames(){
    static const std::unordered_set<std::string> names = {
        "engine", "basicobject", "basicobject2d", "transform", "transformprop",
        "transform2d", "transform2dprop", "mesh", "meshprop", "camera",
        "cameraprop", "light", "lightprop", "shader", "shaderprop",
        "monobehavior", "monobehavior2d", "canvas", "canvasprop", "canvas2d",
        "root2d", "graphicpipe", "graphicpipeinputprop", "rect2dprop",
        "animatorprop", "face", "submesh", "meshmaterial", "meshtexture",
        "alphamode", "lighttype", "enginestate",
        "audioemitterprop", "audiosource2dprop", "acousticprop",
        "recorderprop", "audiocontrol", "audiopipeline", "audiosystem"
    };
    return names;
}

bool isReservedTypeName(const std::string& value){
    const std::string lower = lowerAscii(value);
    return cppKeywords().count(lower) != 0 ||
           reservedTypeNames().count(lower) != 0;
}

// Accepts only relative file paths without ".", "..", empty or drive-rooted
// components. Backslashes are treated as separators.
bool normalizeRelativePath(const std::string& raw, std::string& normalized){
    if(raw.empty()){
        return false;
    }

    std::string path = raw;
    std::replace(path.begin(), path.end(), '\\', '/');

    if(path.front() == '/' ||
       (path.size() >= 2 && path[1] == ':') ||
       path.find('\0') != std::string::npos){
        return false;
    }

    std::vector<std::string> components;
    std::size_t start = 0;
    while(start <= path.size()){
        const std::size_t slash = path.find('/', start);
        const std::size_t end = slash == std::string::npos ? path.size() : slash;
        const std::string component = path.substr(start, end - start);
        if(component.empty() || component == "." || component == ".."){
            return false;
        }
        components.push_back(component);
        if(slash == std::string::npos){
            break;
        }
        start = slash + 1;
    }

    if(components.empty()){
        return false;
    }

    normalized = components.front();
    for(std::size_t index = 1; index < components.size(); ++index){
        normalized += '/';
        normalized += components[index];
    }
    return true;
}

bool normalizeBehaviorPath(const std::string& raw, std::string& normalized){
    std::string value = raw;
    if(hasSuffix(value, ".hpp")){
        value.resize(value.size() - 4);
    }
    if(value.rfind("Scripts/", 0) != 0){
        return false;
    }
    if(!normalizeRelativePath(value, normalized)){
        return false;
    }

    const std::size_t slash = normalized.rfind('/');
    const std::string stem =
        slash == std::string::npos ? normalized : normalized.substr(slash + 1);
    return isIdentifier(stem) && !isReservedTypeName(stem);
}

bool isRegularFile(const std::filesystem::path& path){
    std::error_code error;
    return std::filesystem::is_regular_file(path, error);
}

bool readRayTracingShaderConfig(
    const std::filesystem::path& path,
    std::string& shaderFile,
    std::string& error
){
    shaderFile.clear();
    error.clear();
    std::ifstream file(path, std::ios::binary);
    if(!file){
        error = Strings::format(
            "engineg.validation.rt_config.unreadable",
            path.generic_string()
        );
        return false;
    }
    nlohmann::json document = nlohmann::json::parse(file, nullptr, false);
    if(document.is_discarded() || !document.is_object()){
        error = Strings::format(
            "engineg.validation.rt_config.invalid_json",
            path.generic_string()
        );
        return false;
    }
    const auto shader = document.find("shader");
    if(shader == document.end() || !shader->is_string()){
        error = Strings::format(
            "engineg.validation.rt_config.missing_shader",
            path.generic_string()
        );
        return false;
    }
    shaderFile = shader->get<std::string>();
    if(shaderFile.empty()){
        error = Strings::format(
            "engineg.validation.rt_config.empty_shader",
            path.generic_string()
        );
        return false;
    }
    return true;
}

template <std::size_t N>
bool allFinite(const std::array<double, N>& values){
    return std::all_of(values.begin(), values.end(), [](double value){
        return std::isfinite(value);
    });
}

std::filesystem::path resolveSkyboxReference(
    const std::filesystem::path& skyboxJsonPath,
    const std::string& value,
    bool& valid
){
    valid = false;
    std::string normalized;
    if(!normalizeRelativePath(value, normalized)){
        return {};
    }
    const std::filesystem::path resolved = (
        skyboxJsonPath.parent_path() / std::filesystem::u8path(normalized)
    ).lexically_normal();
    valid = true;
    return resolved;
}

void validateSkyboxAsset(
    const std::filesystem::path& projectRoot,
    const std::filesystem::path& skyboxJsonPath,
    SkyboxMode mode,
    const std::string& location,
    ValidationResult& result
){
    std::ifstream file(skyboxJsonPath, std::ios::binary);
    if(!file){
        result.addWarning(
            location,
            Strings::format(
                "engineg.validation.skybox.unreadable",
                skyboxJsonPath.generic_string()
            )
        );
        return;
    }

    nlohmann::json document =
        nlohmann::json::parse(file, nullptr, false);
    if(document.is_discarded() || !document.is_object()){
        result.addWarning(
            location,
            Strings::format(
                "engineg.validation.skybox.invalid_json",
                skyboxJsonPath.generic_string()
            )
        );
        return;
    }

    const std::string expectedFormat = mode == SkyboxMode::Cubemap
        ? "engineg.skybox.cubemap"
        : "engineg.skybox.shader";
    const auto format = document.find("format");
    if(format == document.end() || !format->is_string() ||
       format->get<std::string>() != expectedFormat){
        result.addWarning(
            location,
            Strings::format(
                "engineg.validation.skybox.expected_format",
                expectedFormat
            )
        );
        return;
    }
    const auto version = document.find("version");
    if(version != document.end() &&
       (!version->is_number_integer() ||
        version->get<long long>() != 1)){
        result.addWarning(
            location,
            Strings::getString(
                "engineg.validation.skybox.expected_version"
            )
        );
        return;
    }

    const std::filesystem::path skyboxesRoot =
        projectRoot / "Assets" / "Skyboxes";
    const auto validateReference =
        [&](const std::string& raw, const char* label){
            if(raw.empty()){
                return;
            }
            bool valid = false;
            const std::filesystem::path resolved =
                resolveSkyboxReference(skyboxJsonPath, raw, valid);
            if(!valid){
                result.addWarning(
                    location,
                    Strings::format(
                        "engineg.validation.skybox.relative_reference",
                        label
                    )
                );
                return;
            }
            const std::filesystem::path relativeToRoot =
                resolved.lexically_relative(skyboxesRoot);
            if(relativeToRoot.empty() ||
               *relativeToRoot.begin() == ".."){
                result.addWarning(
                    location,
                    Strings::format(
                        "engineg.validation.skybox.escapes",
                        label
                    )
                );
                return;
            }
            if(!isRegularFile(resolved)){
                result.addWarning(
                    location,
                    Strings::format(
                        "engineg.validation.skybox.reference_missing",
                        label,
                        raw
                    )
                );
            }
        };

    if(mode == SkyboxMode::Cubemap){
        const auto faces = document.find("faces");
        if(faces == document.end() || !faces->is_object()){
            result.addWarning(
                location,
                Strings::getString(
                    "engineg.validation.skybox.faces_required"
                )
            );
            return;
        }
        static const char* const faceNames[] = {
            "positiveX", "negativeX", "positiveY",
            "negativeY", "positiveZ", "negativeZ"
        };
        for(const char* faceName : faceNames){
            const auto face = faces->find(faceName);
            if(face == faces->end() || face->is_null()){
                continue;
            }
            if(!face->is_string()){
                result.addWarning(
                    location,
                    Strings::format(
                        "engineg.validation.skybox.face_type",
                        faceName
                    )
                );
                continue;
            }
            validateReference(
                face->get<std::string>(),
                (std::string("faces.") + faceName).c_str()
            );
        }
        return;
    }

    const auto fragment = document.find("fragment");
    if(fragment == document.end() || !fragment->is_string() ||
       fragment->get<std::string>().empty()){
        result.addWarning(
            location,
            Strings::getString(
                "engineg.validation.skybox.fragment_required"
            )
        );
        return;
    }
    validateReference(fragment->get<std::string>(), "fragment");
    const auto vertex = document.find("vertex");
    if(vertex != document.end() && !vertex->is_null()){
        if(!vertex->is_string()){
            result.addWarning(
                location,
                Strings::getString(
                    "engineg.validation.skybox.vertex_type"
                )
            );
        }else{
            validateReference(vertex->get<std::string>(), "vertex");
        }
    }
}

std::string joinIds(const std::vector<int>& ids){
    std::ostringstream stream;
    for(std::size_t index = 0; index < ids.size(); ++index){
        if(index != 0){
            stream << ", ";
        }
        stream << ids[index];
    }
    return stream.str();
}

void validateProjectHeader(const ProjectData& data, ValidationResult& result){
    if(data.format != kProjectDataFormat){
        result.addError(
            "data.json",
            Strings::format(
                "engineg.validation.project.format",
                kProjectDataFormat
            )
        );
    }
    if(data.version != kProjectFormatVersion){
        result.addError(
            "data.json",
            Strings::format(
                "engineg.validation.project.version",
                data.version
            )
        );
    }
    if(trimCopy(data.name).empty()){
        result.addError(
            "data.json",
            Strings::getString("engineg.validation.project.name_empty")
        );
    }
    if(!isIdentifier(data.target)){
        result.addError(
            "data.json",
            Strings::getString("engineg.validation.project.target_invalid")
        );
    }
    EngineWindowData window;
    WindowData mirror;
    resolveProjectWindow(data, window, mirror);
    if(window.width <= 0){
        result.addError(
            "data.json",
            "engine.graphics.window.width: must be greater than zero"
        );
    }
    if(window.height <= 0){
        result.addError(
            "data.json",
            "engine.graphics.window.height: must be greater than zero"
        );
    }
    const EngineAudioData& audio = data.engine.audio;
    if(!std::isfinite(audio.masterVolume) ||
       audio.masterVolume < 0.0 || audio.masterVolume > 1.0){
        result.addError(
            "data.json",
            "engine.audio.masterVolume: must be in [0, 1]"
        );
    }
    const double logicFrameRate = data.engine.logic.frameRate;
    if(!isValidEngineLogicFrameRate(logicFrameRate)){
        result.addError(
            "data.json",
            Strings::getString(
                "engineg.validation.project.logic_frame_rate_min"
            )
        );
    }
}

void validateEngineHeader(const EngineStateData& engine, ValidationResult& result){
    const std::string location = "Objects/engine.json";

    if(engine.format != kEngineStateFormat){
        result.addError(
            location,
            Strings::format(
                "engineg.validation.engine.format",
                kEngineStateFormat
            )
        );
    }
    if(engine.version != kEngineStateFormatVersion){
        result.addError(
            location,
            Strings::format(
                "engineg.validation.engine.version",
                engine.version
            )
        );
    }
    if(engine.world3D <= 0){
        result.addError(
            location,
            Strings::getString("engineg.validation.engine.world3d_root")
        );
    }
    if(engine.ui2D <= 0){
        result.addError(
            location,
            Strings::getString("engineg.validation.engine.ui2d_root")
        );
    }

    std::unordered_set<int> pipeIds;
    for(std::size_t index = 0; index < engine.pipes.size(); ++index){
        const PipeData& pipe = engine.pipes[index];
        const std::string prefix = "pipes[" + std::to_string(index) + "]";

        if(pipe.id <= 0){
            result.addError(
                location,
                prefix + ".id: " + Strings::getString(
                    "engineg.validation.field.id_positive"
                )
            );
        }else if(!pipeIds.insert(pipe.id).second){
            result.addError(
                location,
                prefix + ".id: " + Strings::format(
                    "engineg.validation.field.duplicate_pipe_id",
                    pipe.id
                )
            );
        }
    }
    for(std::size_t index = 0; index < engine.propertyPipes.size(); ++index){
        const PropertyPipeData& pipe = engine.propertyPipes[index];
        const std::string prefix =
            "propertyPipes[" + std::to_string(index) + "]";

        if(pipe.id <= 0){
            result.addError(
                location,
                prefix + ".id: " + Strings::getString(
                    "engineg.validation.field.id_positive"
                )
            );
        }else if(!pipeIds.insert(pipe.id).second){
            result.addError(
                location,
                prefix + ".id: " + Strings::format(
                    "engineg.validation.field.pipe_id_used",
                    pipe.id
                )
            );
        }
        if(pipe.sourceObject <= 0){
            result.addError(
                location,
                prefix + ".sourceObject: " + Strings::getString(
                    "engineg.validation.field.must_reference_object"
                )
            );
        }
        if(pipe.sourcePort.empty()){
            result.addError(
                location,
                prefix + ".sourcePort: " + Strings::getString(
                    "engineg.validation.field.must_not_be_empty"
                )
            );
        }
        if(pipe.targetObject <= 0){
            result.addError(
                location,
                prefix + ".targetObject: " + Strings::getString(
                    "engineg.validation.field.must_reference_object"
                )
            );
        }
        if(pipe.targetPort.empty()){
            result.addError(
                location,
                prefix + ".targetPort: " + Strings::getString(
                    "engineg.validation.field.must_not_be_empty"
                )
            );
        }
    }

    std::unordered_set<int> toolIds;
    for(std::size_t index = 0; index < engine.pipelineTools.size(); ++index){
        const PipelineToolData& tool = engine.pipelineTools[index];
        const std::string prefix =
            "pipelineTools[" + std::to_string(index) + "]";

        if(tool.id >= 0){
            result.addError(
                location,
                prefix + ".id: " + Strings::getString(
                    "engineg.validation.tool.id_negative"
                )
            );
        }else if(!toolIds.insert(tool.id).second){
            result.addError(
                location,
                prefix + ".id: " + Strings::format(
                    "engineg.validation.tool.duplicate_id",
                    tool.id
                )
            );
        }
        if(!std::isfinite(tool.factor) ||
           tool.factor < 0.0f || tool.factor > 1.0f){
            result.addError(
                location,
                prefix + ".factor: " + Strings::getString(
                    "engineg.validation.tool.factor_range"
                )
            );
        }
        for(const double component : tool.color){
            if(!std::isfinite(component) ||
               component < 0.0 || component > 1.0){
                result.addError(
                    location,
                    prefix + ".color: " + Strings::getString(
                        "engineg.validation.tool.color_components"
                    )
                );
                break;
            }
        }
        if(tool.kind == PipelineToolKind::Image && tool.image.empty()){
            result.addError(
                location,
                prefix + ".image: " + Strings::getString(
                    "engineg.validation.tool.image_empty"
                )
            );
        }
    }

    for(std::size_t index = 0; index < engine.pipelineLinks.size(); ++index){
        const PipelineLinkData& link = engine.pipelineLinks[index];
        const std::string prefix =
            "pipelineLinks[" + std::to_string(index) + "]";

        if(link.id <= 0){
            result.addError(
                location,
                prefix + ".id: " + Strings::getString(
                    "engineg.validation.field.id_positive"
                )
            );
        }else if(!pipeIds.insert(link.id).second){
            result.addError(
                location,
                prefix + ".id: " + Strings::format(
                    "engineg.validation.field.pipe_id_used",
                    link.id
                )
            );
        }
        if(link.sourceNode == 0){
            result.addError(
                location,
                prefix + ".source: " + Strings::getString(
                    "engineg.validation.link.source_ref"
                )
            );
        }
        if(link.sourcePort.empty()){
            result.addError(
                location,
                prefix + ".sourcePort: " + Strings::getString(
                    "engineg.validation.field.must_not_be_empty"
                )
            );
        }
        if(link.targetNode == 0){
            result.addError(
                location,
                prefix + ".target: " + Strings::getString(
                    "engineg.validation.link.target_ref"
                )
            );
        }
        if(link.targetPort.empty()){
            result.addError(
                location,
                prefix + ".targetPort: " + Strings::getString(
                    "engineg.validation.field.must_not_be_empty"
                )
            );
        }
    }
}

void validateBehaviorList(
    const ObjectData& object,
    const std::filesystem::path& projectRoot,
    const std::string& location,
    ValidationResult& result
){
    std::unordered_set<std::string> seen;
    for(const std::string& raw : object.behaviors){
        std::string normalized;
        if(!normalizeBehaviorPath(raw, normalized)){
            result.addError(
                location,
                Strings::format(
                    "engineg.validation.behavior.invalid",
                    raw
                )
            );
            continue;
        }

        if(!seen.insert(lowerAscii(normalized)).second){
            result.addError(
                location,
                Strings::format(
                    "engineg.validation.behavior.duplicate",
                    normalized
                )
            );
            continue;
        }

        if(projectRoot.empty()){
            continue;
        }

        const std::filesystem::path header =
            projectRoot / std::filesystem::path(normalized + ".hpp");
        const std::filesystem::path source =
            projectRoot / std::filesystem::path(normalized + ".cpp");

        if(!isRegularFile(header)){
            result.addError(
                location,
                Strings::format(
                    "engineg.validation.behavior.header_missing",
                    normalized
                )
            );
        }
        if(!isRegularFile(source)){
            result.addError(
                location,
                Strings::format(
                    "engineg.validation.behavior.source_missing",
                    normalized
                )
            );
        }
    }
}

void validateHierarchy(const Project& project, ValidationResult& result){
    const std::string engineLocation = "Objects/engine.json";

    const auto checkRoot = [&](const char* key, int rootId, World expected){
        if(rootId <= 0){
            return;
        }
        const auto it = project.objects.find(rootId);
        if(it == project.objects.end()){
            result.addError(
                engineLocation,
                Strings::format(
                    "engineg.validation.hierarchy.root_missing",
                    key,
                    rootId
                )
            );
            return;
        }
        if(it->second.world != expected){
            result.addError(
                engineLocation,
                Strings::format(
                    "engineg.validation.hierarchy.root_wrong_world",
                    key,
                    rootId,
                    worldName(expected)
                )
            );
        }
        if(it->second.parent != 0){
            result.addError(
                objectLocation(rootId),
                Strings::format(
                    "engineg.validation.hierarchy.root_parent",
                    key
                )
            );
        }
    };

    checkRoot("world3D", project.engine.world3D, World::ThreeD);
    checkRoot("ui2D", project.engine.ui2D, World::TwoD);

    for(const auto& entry : project.objects){
        const int id = entry.first;
        const ObjectData& object = entry.second;
        const std::string location = objectLocation(id);

        if(object.parent < 0){
            result.addError(
                location,
                Strings::getString(
                    "engineg.validation.hierarchy.parent_negative"
                )
            );
        }

        if(object.parent > 0){
            const auto parentIt = project.objects.find(object.parent);
            if(parentIt == project.objects.end()){
                result.addError(
                    location,
                    Strings::format(
                        "engineg.validation.hierarchy.parent_missing",
                        object.parent
                    )
                );
            }else{
                const ObjectData& parent = parentIt->second;
                if(parent.world != object.world){
                    result.addError(
                        location,
                        Strings::format(
                            "engineg.validation.hierarchy.parent_other_world",
                            object.parent
                        )
                    );
                }
                if(std::find(
                       parent.children.begin(),
                       parent.children.end(),
                       id
                ) == parent.children.end()){
                    result.addError(
                        location,
                        Strings::format(
                            "engineg.validation.hierarchy.parent_not_listed",
                            object.parent,
                            id
                        )
                    );
                }
            }
        }else if(object.parent == 0){
            const int expectedRoot =
                object.world == World::ThreeD
                    ? project.engine.world3D
                    : project.engine.ui2D;
            if(id != expectedRoot){
                result.addError(
                    location,
                    Strings::format(
                        "engineg.validation.hierarchy.parent_zero_not_root",
                        worldName(object.world),
                        expectedRoot
                    )
                );
            }
        }

        std::unordered_set<int> seenChildren;
        for(const int childId : object.children){
            if(childId <= 0){
                result.addError(
                    location,
                    Strings::format(
                        "engineg.validation.hierarchy.child_invalid",
                        childId
                    )
                );
                continue;
            }
            if(!seenChildren.insert(childId).second){
                result.addError(
                    location,
                    Strings::format(
                        "engineg.validation.hierarchy.child_duplicate",
                        childId
                    )
                );
                continue;
            }

            const auto childIt = project.objects.find(childId);
            if(childIt == project.objects.end()){
                result.addError(
                    location,
                    Strings::format(
                        "engineg.validation.hierarchy.child_missing",
                        childId
                    )
                );
                continue;
            }

            const ObjectData& child = childIt->second;
            if(child.world != object.world){
                result.addError(
                    location,
                    Strings::format(
                        "engineg.validation.hierarchy.child_other_world",
                        childId
                    )
                );
            }
            if(child.parent != id){
                result.addError(
                    location,
                    Strings::format(
                        "engineg.validation.hierarchy.child_parent_mismatch",
                        childId,
                        child.parent,
                        id
                    )
                );
            }
        }
    }

    // Detect cycles that are disconnected from the roots.
    std::unordered_set<int> processed;
    for(const auto& entry : project.objects){
        const int id = entry.first;
        if(processed.count(id) != 0){
            continue;
        }

        std::vector<int> chain;
        std::unordered_set<int> inChain;
        int current = id;
        bool cycle = false;
        while(current > 0 && processed.count(current) == 0){
            if(!inChain.insert(current).second){
                cycle = true;
                break;
            }
            chain.push_back(current);
            const auto it = project.objects.find(current);
            if(it == project.objects.end() || it->second.parent <= 0){
                break;
            }
            current = it->second.parent;
        }
        if(cycle){
            result.addError(
                objectLocation(chain.back()),
                Strings::getString(
                    "engineg.validation.hierarchy.parent_cycle"
                )
            );
        }
        for(const int node : chain){
            processed.insert(node);
        }
    }

    // Every object must be reachable from its world root. This also reports
    // hierarchy cycles connected through children that are not backed by
    // matching parent links.
    std::unordered_set<int> visited;
    std::function<void(int)> visit = [&](int id){
        const auto it = project.objects.find(id);
        if(it == project.objects.end()){
            return;
        }
        if(!visited.insert(id).second){
            result.addError(
                objectLocation(id),
                Strings::getString(
                    "engineg.validation.hierarchy.hierarchy_cycle"
                )
            );
            return;
        }
        for(const int childId : it->second.children){
            visit(childId);
        }
    };

    if(project.objects.find(project.engine.world3D) != project.objects.end() &&
       visited.count(project.engine.world3D) == 0){
        visit(project.engine.world3D);
    }
    if(project.objects.find(project.engine.ui2D) != project.objects.end() &&
       visited.count(project.engine.ui2D) == 0){
        visit(project.engine.ui2D);
    }

    for(const auto& entry : project.objects){
        if(visited.count(entry.first) == 0){
            result.addError(
                objectLocation(entry.first),
                Strings::getString(
                    "engineg.validation.hierarchy.unreachable"
                )
            );
        }
    }
}

bool hasParentTraversal(const std::string& raw){
    std::string text = raw;
    std::replace(text.begin(), text.end(), '\\', '/');
    std::size_t start = 0;
    while(start <= text.size()){
        const std::size_t slash = text.find('/', start);
        const std::string component = text.substr(
            start,
            slash == std::string::npos ? std::string::npos : slash - start
        );
        if(component == ".."){
            return true;
        }
        if(slash == std::string::npos){
            break;
        }
        start = slash + 1;
    }
    return false;
}

void validateAudioProject(
    const Project& project,
    const std::filesystem::path& projectRoot,
    ValidationResult& result
){
    for(const AudioPipelineDiagnostic& diagnostic :
        validateAudioPipeline(project.engine.audioPipeline)){
        const std::string message = "audioPipeline" +
            (diagnostic.path.empty()
                ? std::string()
                : "." + diagnostic.path) +
            ": " + diagnostic.message;
        if(diagnostic.severity == AudioDiagnosticSeverity::Error){
            result.addError("Objects/engine.json", message);
        }else{
            result.addWarning("Objects/engine.json", message);
        }
    }
    const auto validateClip = [&](const std::string& field,
                                  const std::string& clip,
                                  const std::string& location){
        if(clip.empty()){
            return;
        }
        const std::filesystem::path path = std::filesystem::u8path(clip);
        if(path.is_absolute() || path.has_root_name() || hasParentTraversal(clip)){
            result.addError(
                location,
                field + ": must be a relative path inside Assets/Audio/"
            );
            return;
        }
        if(!projectRoot.empty()){
            std::error_code error;
            const std::filesystem::path audioPath =
                projectRoot / "Assets" / "Audio" / path;
            const std::filesystem::path directPath =
                projectRoot / "Assets" / path;
            if(!std::filesystem::is_regular_file(audioPath, error) &&
               !std::filesystem::is_regular_file(directPath, error)){
                result.addWarning(
                    location,
                    field + ": audio clip file is missing"
                );
            }
        }
    };
    const auto finiteRange = [](double value, double minimum, double maximum){
        return std::isfinite(value) && value >= minimum && value <= maximum;
    };

    int recorderCount = 0;
    int spatialEmitterCount = 0;
    for(const auto& entry : project.objects){
        const int id = entry.first;
        const ObjectData& object = entry.second;
        const std::string location = objectLocation(id);
        const bool is3D = object.world == World::ThreeD;
        const bool hasEmitter = object.props.audioEmitter.has_value();
        const bool hasSource2D = object.props.audioSource2D.has_value();
        const bool hasAcoustic = object.props.acoustic.has_value();
        const bool hasRecorder = object.props.recorder.has_value();

        if(is3D && hasSource2D){
            result.addError(
                location,
                "audioSource2D: only allowed on 2D objects"
            );
        }
        if(!is3D && hasEmitter){
            result.addError(
                location,
                "audioEmitter: only allowed on 3D objects"
            );
        }
        if(!is3D && hasAcoustic){
            result.addError(
                location,
                "acoustic: only allowed on 3D objects"
            );
        }
        if(!is3D && hasRecorder){
            result.addError(
                location,
                "recorder: only allowed on 3D objects"
            );
        }

        if(hasEmitter){
            const AudioEmitterPropData& emitter = *object.props.audioEmitter;
            validateClip("audioEmitter.clip", emitter.clip, location);
            if(emitter.attenuationModel != "inverse" &&
               emitter.attenuationModel != "linear" &&
               emitter.attenuationModel != "exponential"){
                result.addError(
                    location,
                    "audioEmitter.attenuationModel: must be \"inverse\", "
                    "\"linear\" or \"exponential\""
                );
            }
            if(!(emitter.minDistance > 0.0f) || !std::isfinite(emitter.minDistance)){
                result.addError(
                    location,
                    "audioEmitter.minDistance: must be greater than zero"
                );
            }
            if(!(emitter.maxDistance > 0.0f) || !std::isfinite(emitter.maxDistance)){
                result.addError(
                    location,
                    "audioEmitter.maxDistance: must be greater than zero"
                );
            }else if(emitter.maxDistance < emitter.minDistance){
                result.addError(
                    location,
                    "audioEmitter.maxDistance: must not be less than minDistance"
                );
            }
            if(!(emitter.rolloff >= 0.0f) || !std::isfinite(emitter.rolloff)){
                result.addError(
                    location,
                    "audioEmitter.rolloff: must not be negative"
                );
            }
            if(!finiteRange(emitter.innerAngle, 0.0, 360.0) ||
               !finiteRange(emitter.outerAngle, 0.0, 360.0)){
                result.addError(
                    location,
                    "audioEmitter.innerAngle/outerAngle: must be in [0, 360]"
                );
            }else if(emitter.outerAngle < emitter.innerAngle){
                result.addError(
                    location,
                    "audioEmitter.outerAngle: must not be less than innerAngle"
                );
            }
            if(!finiteRange(emitter.outerGain, 0.0, 1.0)){
                result.addError(
                    location,
                    "audioEmitter.outerGain: must be in [0, 1]"
                );
            }
            if(!finiteRange(emitter.doppler, 0.0, 2.0)){
                result.addError(
                    location,
                    "audioEmitter.doppler: must be in [0, 2]"
                );
            }
            if(!(emitter.volume >= 0.0f) || !std::isfinite(emitter.volume)){
                result.addError(
                    location,
                    "audioEmitter.volume: must not be negative"
                );
            }
            if(!(emitter.pitch > 0.0f) || !std::isfinite(emitter.pitch)){
                result.addError(
                    location,
                    "audioEmitter.pitch: must be greater than zero"
                );
            }
            if(is3D){
                ++spatialEmitterCount;
            }
        }

        if(hasSource2D){
            const AudioSource2DPropData& source = *object.props.audioSource2D;
            validateClip("audioSource2D.clip", source.clip, location);
            if(!finiteRange(source.pan, -1.0, 1.0)){
                result.addError(
                    location,
                    "audioSource2D.pan: must be in [-1, 1]"
                );
            }
            if(!(source.volume >= 0.0f) || !std::isfinite(source.volume)){
                result.addError(
                    location,
                    "audioSource2D.volume: must not be negative"
                );
            }
            if(!(source.pitch > 0.0f) || !std::isfinite(source.pitch)){
                result.addError(
                    location,
                    "audioSource2D.pitch: must be greater than zero"
                );
            }
        }

        if(hasAcoustic){
            const AcousticPropData& acoustic = *object.props.acoustic;
            if(acoustic.geometry != "auto" &&
               acoustic.geometry != "mesh" &&
               acoustic.geometry != "box"){
                result.addError(
                    location,
                    "acoustic.geometry: must be \"auto\", \"mesh\" or \"box\""
                );
            }
            for(std::size_t band = 0; band < 3; ++band){
                const double absorption = acoustic.absorption[band];
                const double transmission = acoustic.transmission[band];
                if(!finiteRange(absorption, 0.0, 1.0)){
                    result.addError(
                        location,
                        "acoustic.absorption: must contain values in [0, 1]"
                    );
                    break;
                }
                if(!finiteRange(transmission, 0.0, 1.0)){
                    result.addError(
                        location,
                        "acoustic.transmission: must contain values in [0, 1]"
                    );
                    break;
                }
                if(absorption + transmission > 1.0 + 1.0e-9){
                    result.addError(
                        location,
                        "acoustic.absorption + acoustic.transmission: "
                        "must not exceed 1 in any frequency band"
                    );
                    break;
                }
            }
            if(!finiteRange(acoustic.scattering, 0.0, 1.0)){
                result.addError(
                    location,
                    "acoustic.scattering: must be in [0, 1]"
                );
            }
            if(acoustic.geometry == "mesh" && !object.props.mesh.has_value()){
                result.addWarning(
                    location,
                    "acoustic.geometry: \"mesh\" requires a mesh prop; "
                    "using a box proxy"
                );
            }
        }

        if(hasRecorder && is3D){
            ++recorderCount;
        }
    }

    if(recorderCount > 1){
        result.addWarning(
            "data.json",
            "multiple recorder components found; the runtime uses the first one"
        );
    }
    if(spatialEmitterCount > 0 && recorderCount == 0){
        result.addWarning(
            "data.json",
            "project has 3D audio emitters but no recorder; 3D audio is silent"
        );
    }

    // Audio node graph (mirrors the image pipeline tools/links flow).
    struct AudioNodeCheck {
        std::string label;
        // 0 emitter, 1 source2D, 2 recorder, 3 tool, 4 output, 5 empty source.
        int kind = 0;
        std::string location;
        bool copyNode = false;
        bool mixNode = false;
    };
    std::unordered_map<int, AudioNodeCheck> audioNodes;
    for(const auto& entry : project.objects){
        const ObjectData& object = entry.second;
        const std::string location = objectLocation(entry.first);
        if(object.props.audioSource2D.has_value()){
            audioNodes[audioComponentNodeId(
                entry.first, AudioComponentKind::Source2D
            )] = AudioNodeCheck{
                object.name + " (audioSource2D)", 1, location
            };
        }
        if(object.props.recorder.has_value()){
            audioNodes[audioComponentNodeId(
                entry.first, AudioComponentKind::Recorder
            )] = AudioNodeCheck{
                object.name + " (recorder)", 2, location
            };
        }
    }
    audioNodes[kAudioLeftOutputNodeId] = AudioNodeCheck{
        "Left channel output", 4, "audio graph"
    };
    audioNodes[kAudioRightOutputNodeId] = AudioNodeCheck{
        "Right channel output", 4, "audio graph"
    };
    for(std::size_t index = 0; index < project.engine.audioTools.size(); ++index){
        const AudioToolData& tool = project.engine.audioTools[index];
        const std::string location =
            "audioTools[" + std::to_string(index) + "]";
        if(tool.id > kFirstAudioEffectNodeId){
            result.addError(
                "engine.json",
                location + ".id: processing node ids must be <= -3"
            );
        }else if(audioNodes.count(tool.id) != 0){
            result.addError(
                "engine.json",
                location + ".id: duplicate audio node id " +
                    std::to_string(tool.id)
            );
        }
        if(tool.id <= kFirstAudioEffectNodeId){
            const bool emptyTool = tool.effect.type == "empty";
            audioNodes[tool.id] = AudioNodeCheck{
                emptyTool ? "Empty audio" : "audio effect " + tool.effect.type,
                emptyTool ? 5 : 3,
                location,
                tool.effect.type == "copy",
                tool.effect.type == "mix"
            };
        }
        if(tool.effect.type == "copy" || tool.effect.type == "mix" ||
           tool.effect.type == "empty"){
            if(!tool.effect.params.empty()){
                result.addError(
                    "engine.json",
                    location + ": a " + tool.effect.type +
                    " node takes no parameters"
                );
            }
        }else{
            for(const AudioPipelineDiagnostic& diagnostic :
                validateAudioEffectConfig(tool.effect, location)){
                const std::string message = "audio graph " + diagnostic.path +
                    ": " + diagnostic.message;
                if(diagnostic.severity == AudioDiagnosticSeverity::Error){
                    result.addError(location, message);
                }else{
                    result.addWarning(location, message);
                }
            }
        }
        if(!tool.eqCurve.empty()){
            if(tool.effect.type != "equalizer"){
                result.addError(
                    "engine.json",
                    location + ".curve: only equalizer tools have an EQ curve"
                );
            }else{
                if(tool.eqCurve.size() < 2){
                    result.addError(
                        "engine.json",
                        location + ".curve: an EQ curve needs at least two points"
                    );
                }
                double previousFrequency = 0.0;
                for(std::size_t pointIndex = 0;
                    pointIndex < tool.eqCurve.size();
                    ++pointIndex){
                    const AudioEqPointData& point = tool.eqCurve[pointIndex];
                    const std::string pointPath = location + ".curve[" +
                        std::to_string(pointIndex) + "]";
                    if(!std::isfinite(point.frequency) ||
                       point.frequency < 20.0 || point.frequency > 20000.0){
                        result.addError(
                            "engine.json",
                            pointPath + ".frequency: must be in [20, 20000]"
                        );
                    }else if(point.frequency <= previousFrequency){
                        result.addError(
                            "engine.json",
                            pointPath + ".frequency: points must be strictly "
                            "increasing"
                        );
                    }else{
                        previousFrequency = point.frequency;
                    }
                    if(!std::isfinite(point.gainDb) ||
                       point.gainDb < -18.0 || point.gainDb > 18.0){
                        result.addError(
                            "engine.json",
                            pointPath + ".gainDb: must be in [-18, 18]"
                        );
                    }
                }
            }
        }
    }

    std::unordered_map<int, std::vector<int>> audioOutgoing;
    std::unordered_set<std::uint64_t> audioLinkKeys;
    std::unordered_set<std::string> usedOutputPorts;
    const auto nodeOutputs = [](const AudioNodeCheck& node){
        std::vector<std::string> ports;
        if(node.kind == 1){
            ports.push_back("outL");
            ports.push_back("outR");
        }else if(node.kind == 2 || node.kind == 5){
            ports.push_back("out");
        }else if(node.kind == 3){
            if(node.copyNode){
                ports.push_back("out1");
                ports.push_back("out2");
            }else{
                ports.push_back("out");
            }
        }
        return ports;
    };
    const auto nodeInputs = [](const AudioNodeCheck& node){
        std::vector<std::string> ports;
        if(node.kind == 2 || node.kind == 4){
            ports.push_back("in");
        }else if(node.kind == 3){
            if(node.mixNode){
                ports.push_back("in1");
                ports.push_back("in2");
            }else{
                ports.push_back("in");
            }
        }
        return ports;
    };
    std::unordered_set<std::string> usedInputPorts;
    for(std::size_t index = 0; index < project.engine.audioLinks.size(); ++index){
        const AudioLinkData& link = project.engine.audioLinks[index];
        const std::string location =
            "audioLinks[" + std::to_string(index) + "]";
        const auto sourceIt = audioNodes.find(link.sourceNode);
        const auto targetIt = audioNodes.find(link.targetNode);
        if(sourceIt == audioNodes.end()){
            result.addError(
                "engine.json",
                location + ".source: unknown audio node " +
                    std::to_string(link.sourceNode)
            );
        }
        if(targetIt == audioNodes.end()){
            result.addError(
                "engine.json",
                location + ".target: unknown audio node " +
                    std::to_string(link.targetNode)
            );
        }
        if(sourceIt == audioNodes.end() || targetIt == audioNodes.end()){
            continue;
        }
        if(sourceIt->second.kind == 4){
            result.addError(
                "engine.json",
                location + ".source: an output channel has no audio output"
            );
        }
        if(targetIt->second.kind == 0 || targetIt->second.kind == 1 ||
           targetIt->second.kind == 5){
            result.addError(
                "engine.json",
                location + ".target: audio players and the Empty audio "
                "source have no input; connect only to processing nodes, "
                "recorders or outputs"
            );
        }
        const std::vector<std::string> outputs = nodeOutputs(sourceIt->second);
        const bool sourcePortValid =
            std::find(outputs.begin(), outputs.end(), link.sourcePort) !=
            outputs.end();
        if(!sourcePortValid){
            result.addError(
                "engine.json",
                location + ".sourcePort: node " +
                    std::to_string(link.sourceNode) +
                    " has no output port \"" + link.sourcePort + "\""
            );
        }
        {
            const std::vector<std::string> inputPorts =
                nodeInputs(targetIt->second);
            if(std::find(
                   inputPorts.begin(),
                   inputPorts.end(),
                   link.targetPort
               ) == inputPorts.end()){
                result.addError(
                    "engine.json",
                    location + ".targetPort: node " +
                        std::to_string(link.targetNode) +
                        " has no input port \"" + link.targetPort + "\""
                );
            }else if(!usedInputPorts.insert(
                          std::to_string(link.targetNode) + ":" +
                          link.targetPort
                      ).second){
                result.addError(
                    "engine.json",
                    location + ": input port is connected more than once; "
                    "insert a Mix node to combine signals"
                );
            }
        }
        if(!usedOutputPorts.insert(
               std::to_string(link.sourceNode) + ":" + link.sourcePort
           ).second){
            result.addError(
                "engine.json",
                location + ": output port is connected more than once; "
                "insert a Copy node to branch a mono signal"
            );
        }
        if(link.sourceNode == link.targetNode){
            result.addError(
                "engine.json",
                location + ": an audio node cannot connect to itself"
            );
        }
        std::uint64_t key = (
            static_cast<std::uint64_t>(static_cast<std::uint32_t>(link.sourceNode)) << 32
        ) | static_cast<std::uint32_t>(link.targetNode);
        const std::uint64_t portHash =
            std::hash<std::string>{}(link.sourcePort + "->" + link.targetPort);
        key ^= portHash;
        if(!audioLinkKeys.insert(key).second){
            result.addError(
                "engine.json",
                location + ": duplicate audio link"
            );
        }
        audioOutgoing[link.sourceNode].push_back(link.targetNode);
    }

    // When the audio graph has any content, every node input must be connected
    // exactly once. Unused inputs are filled with an Empty audio node added to
    // the graph; an audio-free project keeps its graph empty and remains valid.
    bool hasAudioGraphContent = !project.engine.audioLinks.empty();
    for(const auto& entry : audioNodes){
        if((entry.second.kind >= 1 && entry.second.kind <= 3) ||
           entry.second.kind == 5){
            hasAudioGraphContent = true;
            break;
        }
    }
    for(const auto& entry : audioNodes){
        const AudioNodeCheck& node = entry.second;
        if(!hasAudioGraphContent){
            continue;
        }
        if(node.kind != 2 && node.kind != 3 && node.kind != 4){
            continue;
        }
        for(const std::string& port : nodeInputs(node)){
            if(usedInputPorts.count(
                   std::to_string(entry.first) + ":" + port
               ) == 0){
                result.addError(
                    "engine.json",
                    node.location + ": input port \"" + port +
                    "\" is not connected; connect a source, an upstream "
                    "node, a Mix node or Empty audio"
                );
            }
        }
    }

    // Cycle detection.
    std::unordered_set<int> visitingAudio;
    std::unordered_set<int> visitedAudio;
    bool audioCycleFound = false;
    const auto visitAudio = [&](auto&& self, int nodeId) -> void {
        if(audioCycleFound || visitedAudio.count(nodeId) != 0){
            return;
        }
        if(!visitingAudio.insert(nodeId).second){
            audioCycleFound = true;
            result.addError(
                "engine.json",
                "audio graph contains a cycle"
            );
            return;
        }
        for(const int next : audioOutgoing[nodeId]){
            if(visitingAudio.count(next) != 0){
                audioCycleFound = true;
                result.addError(
                    "engine.json",
                    "audio graph contains a cycle"
                );
                return;
            }
            self(self, next);
        }
        visitingAudio.erase(nodeId);
        visitedAudio.insert(nodeId);
    };
    for(const auto& entry : audioOutgoing){
        visitAudio(visitAudio, entry.first);
        if(audioCycleFound){
            break;
        }
    }

    // While graph routing is active, sources without a path to an output are
    // silent.
    if(!audioCycleFound){
        for(const auto& entry : audioNodes){
            if(entry.second.kind != 1){
                continue;
            }
            bool reachesOutput = false;
            std::queue<int> pending;
            std::unordered_set<int> seen;
            pending.push(entry.first);
            seen.insert(entry.first);
            while(!pending.empty() && !reachesOutput){
                const int current = pending.front();
                pending.pop();
                for(const int next : audioOutgoing[current]){
                    if(!seen.insert(next).second){
                        continue;
                    }
                    const auto nodeIt = audioNodes.find(next);
                    if(nodeIt != audioNodes.end() && nodeIt->second.kind == 4){
                        reachesOutput = true;
                        break;
                    }
                    pending.push(next);
                }
            }
            if(!reachesOutput){
                result.addWarning(
                    entry.second.location,
                    "audio graph: \"" + entry.second.label +
                    "\" is not connected to Left or Right and will be silent"
                );
            }
        }
    }
}

template <std::size_t ShapeSize>
void validateParticleFields(
    const std::string& texture,
    int maxParticles,
    double duration,
    double emissionRate,
    int burstCount,
    const std::array<double, 2>& lifetime,
    const std::array<double, 2>& startSpeed,
    const std::array<double, 2>& startSize,
    const std::array<double, 4>& startColor,
    const std::array<double, 4>& endColor,
    const std::string& shape,
    bool twoDimensional,
    const std::array<double, ShapeSize>& shapeSize,
    const std::string& blendMode,
    const std::string& location,
    const std::filesystem::path& projectRoot,
    ValidationResult& result
){
    if(!texture.empty()){
        std::string normalized;
        if(!normalizeRelativePath(texture, normalized)){
            result.addError(
                location,
                "particles.texture: must be a relative path inside Assets/Images/"
            );
        }else if(!projectRoot.empty() &&
                 !isRegularFile(
                     projectRoot / "Assets" / "Images" /
                     std::filesystem::path(texture)
                 )){
            result.addError(
                location,
                "particles.texture: image file is missing"
            );
        }
    }
    if(maxParticles < 1 || maxParticles > 16384){
        result.addError(
            location,
            "particles.maxParticles: must be in [1, 16384]"
        );
    }
    if(!std::isfinite(duration) || !(duration > 0.0)){
        result.addError(
            location,
            "particles.duration: must be greater than zero"
        );
    }
    if(!std::isfinite(emissionRate) || emissionRate < 0.0){
        result.addError(
            location,
            "particles.emissionRate: must not be negative"
        );
    }
    if(burstCount < 0){
        result.addError(
            location,
            "particles.burstCount: must not be negative"
        );
    }
    if(!allFinite(lifetime) || !(lifetime[0] > 0.0) ||
       !(lifetime[1] > 0.0)){
        result.addError(
            location,
            "particles.lifetime: both values must be greater than zero"
        );
    }else if(lifetime[1] < lifetime[0]){
        result.addError(
            location,
            "particles.lifetime: maximum must not be less than minimum"
        );
    }
    if(!allFinite(startSpeed) || startSpeed[1] < startSpeed[0]){
        result.addError(
            location,
            "particles.startSpeed: must contain finite values with min <= max"
        );
    }
    if(!allFinite(startSize) || !(startSize[0] > 0.0) ||
       !(startSize[1] > 0.0) || startSize[1] < startSize[0]){
        result.addError(
            location,
            "particles.startSize: both values must be positive with min <= max"
        );
    }
    if(!allFinite(startColor) || !allFinite(endColor)){
        result.addError(
            location,
            "particles.startColor/endColor: must contain finite numbers"
        );
    }
    const bool validShape = twoDimensional
        ? (shape == "point" || shape == "circle" || shape == "rect")
        : (shape == "point" || shape == "sphere" || shape == "box");
    if(!validShape){
        result.addError(
            location,
            twoDimensional
                ? "particles.shape: must be \"point\", \"circle\" or \"rect\""
                : "particles.shape: must be \"point\", \"sphere\" or \"box\""
        );
    }
    if(!allFinite(shapeSize)){
        result.addError(
            location,
            "particles.shapeSize: must contain finite numbers"
        );
    }else{
        for(const double value : shapeSize){
            if(value < 0.0){
                result.addError(
                    location,
                    "particles.shapeSize: values must not be negative"
                );
                break;
            }
        }
    }
    if(blendMode != "alpha" && blendMode != "additive"){
        result.addError(
            location,
            "particles.blendMode: must be \"alpha\" or \"additive\""
        );
    }
}

} // namespace

ValidationResult validateProject(
    const Project& project,
    const std::filesystem::path& projectRoot
){
    ValidationResult result;

    validateProjectHeader(project.data, result);
    validateEngineHeader(project.engine, result);
    validateAudioProject(project, projectRoot, result);

    for(std::size_t index = 0; index < project.engine.pipelineTools.size();
        ++index){
        const PipelineToolData& tool = project.engine.pipelineTools[index];
        if(tool.kind != PipelineToolKind::Image || tool.image.empty()){
            continue;
        }
        const std::filesystem::path imagePath =
            std::filesystem::u8path(tool.image);
        const std::string location =
            "Objects/engine.json.pipelineTools[" +
            std::to_string(index) + "].image";
        if(imagePath.is_absolute() ||
           tool.image.find("..") != std::string::npos){
            result.addError(
                location,
                Strings::getString("engineg.validation.image.relative")
            );
        }else if(!projectRoot.empty() &&
                 !std::filesystem::is_regular_file(
                     projectRoot / "Assets" / "Images" / imagePath
                 )){
            result.addError(
                location,
                Strings::getString("engineg.validation.image.not_found")
            );
        }
    }

    std::unordered_set<int> pipeIds;
    for(const PipeData& pipe : project.engine.pipes){
        if(pipe.id > 0){
            pipeIds.insert(pipe.id);
        }
    }

    std::unordered_map<int, std::vector<int>> cameraRefs;
    std::unordered_map<int, std::vector<int>> canvasRefs;
    std::unordered_set<int> pipelineImageSources;
    std::unordered_set<int> pipelineImageTargets;
    for(const PipelineLinkData& link : project.engine.pipelineLinks){
        if(!link.image){
            continue;
        }
        pipelineImageSources.insert(link.sourceNode);
        pipelineImageTargets.insert(link.targetNode);
    }
    std::unordered_map<std::string, int> classNames;
    std::vector<CameraPropData> cameras;
    int lightCount = 0;

    // z groups are kept separate for rect and canvas props.
    std::map<double, std::vector<int>> rectZ;
    std::map<double, std::vector<int>> canvasZ;

    for(const auto& entry : project.objects){
        const int id = entry.first;
        const ObjectData& object = entry.second;
        const std::string location = objectLocation(id);
        const bool is3D = object.world == World::ThreeD;

        if(id <= 0){
            result.addError(
                location,
                Strings::getString("engineg.validation.object.id_positive")
            );
        }
        if(object.id != id){
            result.addError(
                location,
                Strings::format(
                    "engineg.validation.object.id_mismatch",
                    object.id
                )
            );
        }
        if(trimCopy(object.name).empty()){
            result.addError(
                location,
                Strings::getString("engineg.validation.object.name_empty")
            );
        }
        if(!isIdentifier(object.className)){
            result.addError(
                location,
                Strings::format(
                    "engineg.validation.object.class_invalid",
                    object.className
                )
            );
        }else if(isReservedTypeName(object.className)){
            result.addError(
                location,
                Strings::format(
                    "engineg.validation.object.class_reserved",
                    object.className
                )
            );
        }else{
            const std::string lower = lowerAscii(object.className);
            const auto inserted = classNames.emplace(lower, id);
            if(!inserted.second){
                result.addError(
                    location,
                    Strings::format(
                        "engineg.validation.object.class_used",
                        object.className,
                        inserted.first->second
                    )
                );
            }
        }

        if(is3D){
            if(!object.transform.has_value()){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.transform.missing_3d"
                    )
                );
            }else{
                const TransformData& transform = *object.transform;
                if(!allFinite(transform.translate) ||
                   !allFinite(transform.rotate) ||
                   !allFinite(transform.scale)){
                    result.addError(
                        location,
                        Strings::getString(
                            "engineg.validation.transform.values_finite"
                        )
                    );
                }
            }
            if(object.transform2D.has_value()){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.transform2d.forbidden_on_3d"
                    )
                );
            }
            if(object.props.rect.has_value()){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.props.rect_only_2d"
                    )
                );
            }
            if(object.props.canvas.has_value()){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.props.canvas_only_2d"
                    )
                );
            }
            if(object.props.sprite.has_value()){
                result.addError(location, "sprite: only allowed on 2D objects");
            }
            if(object.props.svg.has_value()){
                result.addError(location, "svg: only allowed on 2D objects");
            }
            if(object.props.video.has_value()){
                result.addError(location, "video: only allowed on 2D objects");
            }
            if(object.props.text.has_value()){
                result.addError(location, "text: only allowed on 2D objects");
            }
            if(object.props.particleSystem2D.has_value()){
                result.addError(
                    location,
                    "particleSystem2D: only allowed on 2D objects"
                );
            }
        }else{
            if(!object.transform2D.has_value()){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.transform2d.missing_2d"
                    )
                );
            }else{
                const Transform2DData& transform = *object.transform2D;
                if(!allFinite(transform.position) ||
                   !std::isfinite(transform.width) ||
                   !std::isfinite(transform.height)){
                    result.addError(
                        location,
                        Strings::getString(
                            "engineg.validation.transform2d.values_finite"
                        )
                    );
                }
                if(transform.width <= 0.0){
                    result.addError(
                        location,
                        Strings::getString(
                            "engineg.validation.transform2d.width_positive"
                        )
                    );
                }
                if(transform.height <= 0.0){
                    result.addError(
                        location,
                        Strings::getString(
                            "engineg.validation.transform2d.height_positive"
                        )
                    );
                }
            }
            if(object.transform.has_value()){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.transform.forbidden_on_2d"
                    )
                );
            }
            if(object.props.mesh.has_value()){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.props.mesh_only_3d"
                    )
                );
            }
            if(object.props.shader.has_value()){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.props.shader_only_3d"
                    )
                );
            }
            if(object.props.camera.has_value()){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.props.camera_only_3d"
                    )
                );
            }
            if(object.props.light.has_value()){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.props.light_only_3d"
                    )
                );
            }
            if(object.props.graphicPipeInput.has_value()){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.props.graphic_pipe_only_3d"
                    )
                );
            }
            if(object.props.animator.has_value()){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.props.animator_only_3d"
                    )
                );
            }
        }
        if(!is3D && object.props.particleSystem.has_value()){
            result.addError(
                location,
                "particleSystem: only allowed on 3D objects"
            );
        }
        if(!is3D && object.props.text3D.has_value()){
            result.addError(
                location,
                "text3D: only allowed on 3D objects"
            );
        }

        if(is3D && object.props.mesh.has_value()){
            const MeshPropData& mesh = *object.props.mesh;
            std::string normalized;
            if(mesh.source.empty()){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.mesh.source_empty"
                    )
                );
            }else if(!normalizeRelativePath(mesh.source, normalized)){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.mesh.source_relative"
                    )
                );
            }else if(!projectRoot.empty() &&
                     !isRegularFile(
                         projectRoot / "Assets" / "Models" / std::filesystem::path(mesh.source)
                     )){
                result.addWarning(
                    location,
                    Strings::format(
                        "engineg.validation.mesh.source_missing",
                        mesh.source
                    )
                );
            }
            if(!allFinite(mesh.color)){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.mesh.color_finite"
                    )
                );
            }
            if(!object.props.shader.has_value()){
                result.addWarning(
                    location,
                    Strings::getString(
                        "engineg.validation.mesh.no_shader"
                    )
                );
            }
        }

        if(is3D && object.props.shader.has_value()){
            const ShaderPropData& shader = *object.props.shader;
            std::string normalized;
            if(shader.config.empty()){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.shader.config_empty"
                    )
                );
            }else if(!normalizeRelativePath(shader.config, normalized)){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.shader.config_relative"
                    )
                );
            }else if(!projectRoot.empty() &&
                     !isRegularFile(
                         projectRoot / "Assets" / "Shaders"
                             / std::filesystem::path(shader.config)
                     )){
                result.addWarning(
                    location,
                    Strings::format(
                        "engineg.validation.shader.config_missing",
                        shader.config
                    )
                );
            }
        }

        if(is3D && object.props.camera.has_value()){
            const CameraPropData& camera = *object.props.camera;
            if(!std::isfinite(camera.fov) ||
               camera.fov <= 0.0 ||
               camera.fov >= kPi){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.camera.fov_range"
                    )
                );
            }
            if(!std::isfinite(camera.nearPlane) || camera.nearPlane <= 0.0){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.camera.near_positive"
                    )
                );
            }
            if(!std::isfinite(camera.farPlane) ||
               camera.farPlane <= camera.nearPlane){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.camera.far_gt_near"
                    )
                );
            }
            if(camera.rayTracingSupersampling < 1){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.camera.supersampling"
                    )
                );
            }

            if(!camera.raytracingShader.empty()){
                std::string normalized;
                if(!normalizeRelativePath(
                       camera.raytracingShader,
                       normalized
                   )){
                    result.addError(
                        location,
                        Strings::getString(
                            "engineg.validation.camera.rt_shader_relative"
                        )
                    );
                }else if(!projectRoot.empty()){
                    const std::filesystem::path configPath =
                        projectRoot / "Assets" / "Shaders" /
                        std::filesystem::path(normalized);
                    if(!isRegularFile(configPath)){
                        result.addWarning(
                            location,
                            Strings::format(
                                "engineg.validation.camera.rt_shader_missing",
                                camera.raytracingShader
                            )
                        );
                    }else{
                        std::string computeFile;
                        std::string configError;
                        if(!readRayTracingShaderConfig(
                               configPath,
                               computeFile,
                               configError
                           )){
                            result.addWarning(
                                location,
                                Strings::format(
                                    "engineg.validation.camera.rt_shader_error",
                                    configError
                                )
                            );
                        }else{
                            std::filesystem::path computePath(computeFile);
                            if(computePath.is_relative()){
                                computePath =
                                    configPath.parent_path() / computePath;
                            }
                            computePath = computePath.lexically_normal();
                            if(!isRegularFile(computePath)){
                                result.addWarning(
                                    location,
                                    Strings::format(
                                        "engineg.validation.camera.rt_compute_missing",
                                        computeFile
                                    )
                                );
                            }
                        }
                    }
                }
            }

            if(!allFinite(camera.clearColor)){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.camera.clear_color_finite"
                    )
                );
            }
            if(std::isfinite(camera.clearColor[3]) &&
               (camera.clearColor[3] < 0.0 ||
                camera.clearColor[3] > 1.0)){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.camera.clear_alpha_range"
                    )
                );
            }
            if(camera.skyboxMode != SkyboxMode::SolidColor){
                if(camera.skybox.empty()){
                    result.addWarning(
                        location,
                        Strings::getString(
                            "engineg.validation.camera.skybox_unset"
                        )
                    );
                }else{
                    std::string normalizedSkybox;
                    if(!normalizeRelativePath(
                           camera.skybox,
                           normalizedSkybox
                       )){
                        result.addError(
                            location,
                            Strings::getString(
                                "engineg.validation.camera.skybox_relative"
                            )
                        );
                    }else if(!projectRoot.empty()){
                        if(std::filesystem::path(normalizedSkybox)
                               .extension() != ".json"){
                            result.addWarning(
                                location,
                                Strings::getString(
                                    "engineg.validation.camera.skybox_json_ext"
                                )
                            );
                        }else{
                            const std::filesystem::path skyboxJsonPath =
                                projectRoot / "Assets" / "Skyboxes" /
                                std::filesystem::u8path(normalizedSkybox);
                            if(!isRegularFile(skyboxJsonPath)){
                                result.addWarning(
                                    location,
                                    Strings::format(
                                        "engineg.validation.camera.skybox_missing",
                                        camera.skybox
                                    )
                                );
                            }else{
                                validateSkyboxAsset(
                                    projectRoot,
                                    skyboxJsonPath,
                                    camera.skyboxMode,
                                    location,
                                    result
                                );
                            }
                        }
                    }
                }
            }

            cameras.push_back(camera);

            if(!object.props.graphicPipeInput.has_value()){
                result.addWarning(
                    location,
                    Strings::getString(
                        "engineg.validation.camera.no_pipe_input"
                    )
                );
            }
        }

        if(is3D && object.props.graphicPipeInput.has_value()){
            if(!object.props.camera.has_value()){
                result.addWarning(
                    location,
                    Strings::getString(
                        "engineg.validation.camera.graphic_pipe_no_camera"
                    )
                );
            }

            const int pipeId = object.props.graphicPipeInput->pipe;
            if(pipeId <= 0){
                if(pipelineImageSources.count(id) == 0){
                    result.addWarning(
                        location,
                        Strings::getString(
                            "engineg.validation.camera.pipe_unbound"
                        )
                    );
                }
            }else{
                cameraRefs[pipeId].push_back(id);
                if(pipeIds.count(pipeId) == 0){
                    result.addError(
                        location,
                        Strings::format(
                            "engineg.validation.camera.pipe_missing",
                            pipeId
                        )
                    );
                }
            }
        }

        if(is3D && object.props.light.has_value()){
            const LightPropData& light = *object.props.light;
            ++lightCount;
            if(light.type != "directional" && light.type != "point"){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.light.type_invalid"
                    )
                );
            }
            if(!allFinite(light.color)){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.light.color_finite"
                    )
                );
            }
            if(!std::isfinite(light.intensity) || light.intensity < 0.0){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.light.intensity_nonneg"
                    )
                );
            }
            if(!std::isfinite(light.range) || light.range < 0.0){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.light.range_nonneg"
                    )
                );
            }
        }

        if(is3D && object.props.animator.has_value()){
            const AnimatorPropData& animator = *object.props.animator;
            if(!std::isfinite(animator.speed)){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.animator.speed_finite"
                    )
                );
            }
            if(!object.props.mesh.has_value()){
                result.addWarning(
                    location,
                    Strings::getString(
                        "engineg.validation.animator.no_mesh"
                    )
                );
            }else{
                std::string extension =
                    std::filesystem::path(object.props.mesh->source).extension().string();
                if(lowerAscii(extension) == ".egm"){
                    result.addWarning(
                        location,
                        Strings::getString(
                            "engineg.validation.animator.egm_unsupported"
                        )
                    );
                }
            }
        }

        if(!is3D && object.props.rect.has_value()){
            if(!allFinite(object.props.rect->color)){
                result.addError(
                    location,
                    Strings::getString(
                        "engineg.validation.rect.color_finite"
                    )
                );
            }
            if(object.transform2D.has_value()){
                rectZ[object.transform2D->position[2]].push_back(id);
            }
        }

        if(!is3D){
            int primaryContentCount = 0;
            if(object.props.rect.has_value()){
                ++primaryContentCount;
            }
            if(object.props.sprite.has_value()){
                ++primaryContentCount;
            }
            if(object.props.svg.has_value()){
                ++primaryContentCount;
            }
            if(object.props.video.has_value()){
                ++primaryContentCount;
            }
            if(object.props.text.has_value()){
                ++primaryContentCount;
            }
            if(primaryContentCount > 1){
                result.addError(
                    location,
                    "props: only one 2D primary-content property is allowed "
                    "(rect, text, sprite, svg or video)"
                );
            }
        }

        const auto validateText = [&](const auto& text, const std::string& prefix){
            std::string normalizedFont;
            std::string fontExtension =
                std::filesystem::path(text.font).extension().string();
            std::transform(
                fontExtension.begin(), fontExtension.end(), fontExtension.begin(),
                [](unsigned char c){ return static_cast<char>(std::tolower(c)); }
            );
            const bool fontOk = text.font.empty() ||
                (normalizeRelativePath(text.font, normalizedFont) &&
                 normalizedFont.rfind("Assets/Fonts/", 0) == 0 &&
                 (fontExtension == ".ttf" || fontExtension == ".otf"));
            if(!text.font.empty() && !fontOk){
                result.addError(
                    location,
                    prefix + ".font: must be a project-relative TTF/OTF path under Assets/Fonts/"
                );
            }else if(!text.font.empty() && !projectRoot.empty() &&
                     !isRegularFile(
                         projectRoot / std::filesystem::u8path(normalizedFont)
                     )){
                result.addError(
                    location,
                    prefix + ".font: font file is missing"
                );
            }
            if(!std::isfinite(text.fontSize) || !(text.fontSize > 0.0)){
                result.addError(location, prefix + ".fontSize: must be greater than zero");
            }
            if(!allFinite(text.color)){
                result.addError(location, prefix + ".color: must contain finite numbers");
            }
            if(!std::isfinite(text.lineSpacing) || !(text.lineSpacing > 0.0)){
                result.addError(location, prefix + ".lineSpacing: must be greater than zero");
            }
            if(!std::isfinite(text.maxWidth) || text.maxWidth < 0.0){
                result.addError(location, prefix + ".maxWidth: must not be negative");
            }
            if(text.hAlign != "left" && text.hAlign != "center" && text.hAlign != "right"){
                result.addError(
                    location,
                    prefix + ".hAlign: must be \"left\", \"center\" or \"right\""
                );
            }
            if(text.vAlign != "top" && text.vAlign != "middle" && text.vAlign != "bottom"){
                result.addError(
                    location,
                    prefix + ".vAlign: must be \"top\", \"middle\" or \"bottom\""
                );
            }
        };
        if(!is3D && object.props.text.has_value()){
            validateText(*object.props.text, "text");
        }
        if(is3D && object.props.text3D.has_value()){
            validateText(*object.props.text3D, "text3D");
        }

        if(!is3D && object.props.sprite.has_value()){
            const SpritePropData& sprite = *object.props.sprite;
            if(sprite.source.empty()){
                result.addError(location, "sprite.source: must not be empty");
            }else{
                std::string normalized;
                if(!normalizeRelativePath(sprite.source, normalized)){
                    result.addError(
                        location,
                        "sprite.source: must be a relative path inside Assets/Images/"
                    );
                }else if(!projectRoot.empty()){
                    const std::string extension = lowerAscii(
                        std::filesystem::path(sprite.source).extension().string()
                    );
                    if(extension != ".png" && extension != ".jpg" &&
                       extension != ".jpeg" && extension != ".bmp" &&
                       extension != ".tga" && extension != ".gif" &&
                       extension != ".psd" && extension != ".hdr" &&
                       extension != ".pic" && extension != ".pnm"){
                        result.addError(
                            location,
                            "sprite.source: unsupported image format"
                        );
                    }else if(!isRegularFile(
                        projectRoot / "Assets" / "Images" /
                        std::filesystem::path(sprite.source)
                    )){
                        result.addError(
                            location,
                            "sprite.source: image file is missing"
                        );
                    }
                }
            }
            if(!allFinite(sprite.color)){
                result.addError(
                    location,
                    "sprite.color: must contain finite numbers"
                );
            }
            if(!allFinite(sprite.uv)){
                result.addError(
                    location,
                    "sprite.uv: must contain finite numbers"
                );
            }else if(!(sprite.uv[0] < sprite.uv[2]) ||
                    !(sprite.uv[1] < sprite.uv[3])){
                result.addError(
                    location,
                    "sprite.uv: requires u0 < u1 and v0 < v1"
                );
            }
            if(sprite.filter != "linear" && sprite.filter != "nearest"){
                result.addError(
                    location,
                    "sprite.filter: must be \"linear\" or \"nearest\""
                );
            }
        }

        if(!is3D && object.props.svg.has_value()){
            const SvgPropData& svg = *object.props.svg;
            if(svg.source.empty()){
                result.addError(location, "svg.source: must not be empty");
            }else{
                std::string normalized;
                const std::string extension = lowerAscii(
                    std::filesystem::path(svg.source).extension().string()
                );
                if(!normalizeRelativePath(svg.source, normalized)){
                    result.addError(
                        location,
                        "svg.source: must be a relative path inside Assets/Images/"
                    );
                }else if(extension != ".svg"){
                    result.addError(
                        location,
                        "svg.source: file must have the .svg extension"
                    );
                }else if(!projectRoot.empty() &&
                         !isRegularFile(
                             projectRoot / "Assets" / "Images" /
                             std::filesystem::path(svg.source)
                         )){
                    result.addError(
                        location,
                        "svg.source: SVG file is missing"
                    );
                }
            }
            if(!allFinite(svg.color)){
                result.addError(
                    location,
                    "svg.color: must contain finite numbers"
                );
            }
        }

        if(!is3D && object.props.video.has_value()){
            const VideoPropData& video = *object.props.video;
            if(video.source.empty()){
                result.addError(location, "video.source: must not be empty");
            }else{
                std::string normalized;
                if(!normalizeRelativePath(video.source, normalized)){
                    result.addError(
                        location,
                        "video.source: must be a relative path inside Assets/Videos/"
                    );
                }else if(!projectRoot.empty() &&
                         !isRegularFile(
                             projectRoot / "Assets" / "Videos" /
                             std::filesystem::path(video.source)
                         )){
                    result.addError(
                        location,
                        "video.source: video file is missing"
                    );
                }
            }
            if(!std::isfinite(video.speed) || !(video.speed > 0.0)){
                result.addError(
                    location,
                    "video.speed: must be greater than zero"
                );
            }
            if(!(video.opacity >= 0.0 && video.opacity <= 1.0) ||
               !std::isfinite(video.opacity)){
                result.addError(
                    location,
                    "video.opacity: must be in [0, 1]"
                );
            }
            if(video.fit != "stretch" && video.fit != "contain" &&
               video.fit != "cover"){
                result.addError(
                    location,
                    "video.fit: must be \"stretch\", \"contain\" or \"cover\""
                );
            }
        }

        if(!is3D && object.props.particleSystem2D.has_value()){
            const ParticleSystem2DPropData& particles =
                *object.props.particleSystem2D;
            validateParticleFields(
                particles.texture,
                particles.maxParticles,
                particles.duration,
                particles.emissionRate,
                particles.burstCount,
                particles.lifetime,
                particles.startSpeed,
                particles.startSize,
                particles.startColor,
                particles.endColor,
                particles.shape,
                true,
                particles.shapeSize,
                particles.blendMode,
                location,
                projectRoot,
                result
            );
        }
        if(is3D && object.props.particleSystem.has_value()){
            const ParticleSystemPropData& particles =
                *object.props.particleSystem;
            validateParticleFields(
                particles.texture,
                particles.maxParticles,
                particles.duration,
                particles.emissionRate,
                particles.burstCount,
                particles.lifetime,
                particles.startSpeed,
                particles.startSize,
                particles.startColor,
                particles.endColor,
                particles.shape,
                false,
                particles.shapeSize,
                particles.blendMode,
                location,
                projectRoot,
                result
            );
        }

        if(!is3D && object.props.canvas.has_value()){
            const int pipeId = object.props.canvas->pipe;
            if(pipeId <= 0){
                if(pipelineImageTargets.count(id) == 0){
                    result.addWarning(
                        location,
                        Strings::getString(
                            "engineg.validation.canvas.pipe_unbound"
                        )
                    );
                }
            }else{
                canvasRefs[pipeId].push_back(id);
                if(pipeIds.count(pipeId) == 0){
                    result.addError(
                        location,
                        Strings::format(
                            "engineg.validation.canvas.pipe_missing",
                            pipeId
                        )
                    );
                }
            }
            if(object.transform2D.has_value()){
                canvasZ[object.transform2D->position[2]].push_back(id);
            }
        }

        validateBehaviorList(object, projectRoot, location, result);
    }

    // Pipe references: one camera per pipe and one canvas per pipe.
    for(const PipeData& pipe : project.engine.pipes){
        if(pipe.id <= 0){
            continue;
        }

        const auto cameraIt = cameraRefs.find(pipe.id);
        if(cameraIt == cameraRefs.end() || cameraIt->second.empty()){
            const auto canvasIt = canvasRefs.find(pipe.id);
            if(canvasIt == canvasRefs.end() || canvasIt->second.empty()){
                result.addWarning(
                    "Objects/engine.json",
                    Strings::format(
                        "engineg.validation.pipe.unreferenced",
                        pipe.id
                    )
                );
            }else{
                result.addWarning(
                    "Objects/engine.json",
                    Strings::format(
                        "engineg.validation.pipe.no_camera",
                        pipe.id
                    )
                );
            }
        }else if(cameraIt->second.size() > 1){
            result.addError(
                objectLocation(cameraIt->second[1]),
                Strings::format(
                    "engineg.validation.pipe.camera_multiple",
                    pipe.id,
                    joinIds(cameraIt->second)
                )
            );
        }

        const auto canvasIt = canvasRefs.find(pipe.id);
        if(canvasIt == canvasRefs.end() || canvasIt->second.empty()){
            const auto cameraItForOutput = cameraRefs.find(pipe.id);
            if(cameraItForOutput != cameraRefs.end() &&
               !cameraItForOutput->second.empty()){
                result.addWarning(
                    "Objects/engine.json",
                    Strings::format(
                        "engineg.validation.pipe.no_canvas",
                        pipe.id
                    )
                );
            }
        }else if(canvasIt->second.size() > 1){
            result.addError(
                objectLocation(canvasIt->second[1]),
                Strings::format(
                    "engineg.validation.pipe.canvas_multiple",
                    pipe.id,
                    joinIds(canvasIt->second)
                )
            );
        }
    }

    if(lightCount > 8){
        result.addWarning(
            "Objects/engine.json",
            Strings::format(
                "engineg.validation.project.too_many_lights",
                lightCount
            )
        );
    }

    const auto validateZDuplicates = [&](
        const std::map<double, std::vector<int>>& groups,
        const std::string& propName
    ){
        for(const auto& group : groups){
            if(group.second.size() <= 1){
                continue;
            }
            result.addWarning(
                objectLocation(group.second.front()),
                Strings::format(
                    "engineg.validation.project.z_duplicate",
                    group.first,
                    propName,
                    joinIds(group.second)
                )
            );
        }
    };
    validateZDuplicates(
        rectZ,
        Strings::getString("engineg.validation.zprop.rect")
    );
    validateZDuplicates(
        canvasZ,
        Strings::getString("engineg.validation.zprop.canvas")
    );

    validateHierarchy(project, result);

    const PipelineGraph pipeline = buildPipelineGraph(project);
    result.issues.insert(
        result.issues.end(),
        pipeline.issues.issues.begin(),
        pipeline.issues.issues.end()
    );

    return result;
}

} // namespace editor
