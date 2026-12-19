#include "ProjectValidation.hpp"

#include "editor/pipeline/PipelineModel.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <fstream>
#include <functional>
#include <sstream>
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
        text += issue.severity == Severity::Error ? "error: " : "warning: ";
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
        "alphamode", "lighttype", "enginestate"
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
        error = "shader config " + path.generic_string() + " cannot be read";
        return false;
    }
    nlohmann::json document = nlohmann::json::parse(file, nullptr, false);
    if(document.is_discarded() || !document.is_object()){
        error = "shader config " + path.generic_string() + " is not valid JSON";
        return false;
    }
    const auto shader = document.find("shader");
    if(shader == document.end() || !shader->is_string()){
        error = "shader config " + path.generic_string() +
            " does not declare a 'shader' compute shader";
        return false;
    }
    shaderFile = shader->get<std::string>();
    if(shaderFile.empty()){
        error = "shader config " + path.generic_string() +
            " has an empty 'shader' value";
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
            "props.camera.skybox: skybox JSON " +
                skyboxJsonPath.generic_string() + " cannot be read"
        );
        return;
    }

    nlohmann::json document =
        nlohmann::json::parse(file, nullptr, false);
    if(document.is_discarded() || !document.is_object()){
        result.addWarning(
            location,
            "props.camera.skybox: " +
                skyboxJsonPath.generic_string() +
                " is not valid JSON"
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
            "props.camera.skybox: expected format \"" +
                expectedFormat + "\""
        );
        return;
    }
    const auto version = document.find("version");
    if(version != document.end() &&
       (!version->is_number_integer() ||
        version->get<long long>() != 1)){
        result.addWarning(
            location,
            "props.camera.skybox: expected version 1"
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
                    std::string("props.camera.skybox: ") + label +
                        " must be a relative path under Assets/Skyboxes"
                );
                return;
            }
            const std::filesystem::path relativeToRoot =
                resolved.lexically_relative(skyboxesRoot);
            if(relativeToRoot.empty() ||
               *relativeToRoot.begin() == ".."){
                result.addWarning(
                    location,
                    std::string("props.camera.skybox: ") + label +
                        " escapes Assets/Skyboxes"
                );
                return;
            }
            if(!isRegularFile(resolved)){
                result.addWarning(
                    location,
                    std::string("props.camera.skybox: ") + label +
                        " file " + raw + " was not found"
                );
            }
        };

    if(mode == SkyboxMode::Cubemap){
        const auto faces = document.find("faces");
        if(faces == document.end() || !faces->is_object()){
            result.addWarning(
                location,
                "props.camera.skybox: cubemap JSON requires a faces object"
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
                    std::string("props.camera.skybox: faces.") + faceName +
                        " must be a string or null"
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
            "props.camera.skybox: shader JSON requires a fragment shader"
        );
        return;
    }
    validateReference(fragment->get<std::string>(), "fragment");
    const auto vertex = document.find("vertex");
    if(vertex != document.end() && !vertex->is_null()){
        if(!vertex->is_string()){
            result.addWarning(
                location,
                "props.camera.skybox: vertex must be a string or null"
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
            std::string("format: expected \"") + kProjectDataFormat + "\""
        );
    }
    if(data.version != kProjectFormatVersion){
        result.addError(
            "data.json",
            "version: unsupported version " + std::to_string(data.version)
        );
    }
    if(trimCopy(data.name).empty()){
        result.addError("data.json", "name: must not be empty");
    }
    if(!isIdentifier(data.target)){
        result.addError(
            "data.json",
            "target: must match [A-Za-z_][A-Za-z0-9_]*"
        );
    }
    if(data.window.width <= 0){
        result.addError("data.json", "window.width: must be greater than zero");
    }
    if(data.window.height <= 0){
        result.addError("data.json", "window.height: must be greater than zero");
    }
}

void validateEngineHeader(const EngineStateData& engine, ValidationResult& result){
    const std::string location = "Objects/engine.json";

    if(engine.format != kEngineStateFormat){
        result.addError(
            location,
            std::string("format: expected \"") + kEngineStateFormat + "\""
        );
    }
    if(engine.version != kProjectFormatVersion){
        result.addError(
            location,
            "version: unsupported version " + std::to_string(engine.version)
        );
    }
    if(engine.world3D <= 0){
        result.addError(location, "roots.world3D: must reference an object id");
    }
    if(engine.ui2D <= 0){
        result.addError(location, "roots.ui2D: must reference an object id");
    }

    std::unordered_set<int> pipeIds;
    for(std::size_t index = 0; index < engine.pipes.size(); ++index){
        const PipeData& pipe = engine.pipes[index];
        const std::string prefix = "pipes[" + std::to_string(index) + "]";

        if(pipe.id <= 0){
            result.addError(location, prefix + ".id: must be a positive integer");
        }else if(!pipeIds.insert(pipe.id).second){
            result.addError(
                location,
                prefix + ".id: duplicate GraphicPipe id " + std::to_string(pipe.id)
            );
        }
    }
    for(std::size_t index = 0; index < engine.propertyPipes.size(); ++index){
        const PropertyPipeData& pipe = engine.propertyPipes[index];
        const std::string prefix =
            "propertyPipes[" + std::to_string(index) + "]";

        if(pipe.id <= 0){
            result.addError(location, prefix + ".id: must be a positive integer");
        }else if(!pipeIds.insert(pipe.id).second){
            result.addError(
                location,
                prefix + ".id: pipe id " + std::to_string(pipe.id) +
                    " is already used by another pipe"
            );
        }
        if(pipe.sourceObject <= 0){
            result.addError(
                location,
                prefix + ".sourceObject: must reference an object"
            );
        }
        if(pipe.sourcePort.empty()){
            result.addError(location, prefix + ".sourcePort: must not be empty");
        }
        if(pipe.targetObject <= 0){
            result.addError(
                location,
                prefix + ".targetObject: must reference an object"
            );
        }
        if(pipe.targetPort.empty()){
            result.addError(location, prefix + ".targetPort: must not be empty");
        }
    }

    std::unordered_set<int> toolIds;
    for(std::size_t index = 0; index < engine.pipelineTools.size(); ++index){
        const PipelineToolData& tool = engine.pipelineTools[index];
        const std::string prefix =
            "pipelineTools[" + std::to_string(index) + "]";

        if(tool.id >= 0){
            result.addError(location, prefix + ".id: must be a negative node id");
        }else if(!toolIds.insert(tool.id).second){
            result.addError(
                location,
                prefix + ".id: duplicate pipeline tool id " +
                    std::to_string(tool.id)
            );
        }
        if(!std::isfinite(tool.factor) ||
           tool.factor < 0.0f || tool.factor > 1.0f){
            result.addError(location, prefix + ".factor: must be in [0, 1]");
        }
        for(const double component : tool.color){
            if(!std::isfinite(component) ||
               component < 0.0 || component > 1.0){
                result.addError(
                    location,
                    prefix + ".color: components must be in [0, 1]"
                );
                break;
            }
        }
        if(tool.kind == PipelineToolKind::Image && tool.image.empty()){
            result.addError(location, prefix + ".image: must not be empty");
        }
    }

    for(std::size_t index = 0; index < engine.pipelineLinks.size(); ++index){
        const PipelineLinkData& link = engine.pipelineLinks[index];
        const std::string prefix =
            "pipelineLinks[" + std::to_string(index) + "]";

        if(link.id <= 0){
            result.addError(location, prefix + ".id: must be a positive integer");
        }else if(!pipeIds.insert(link.id).second){
            result.addError(
                location,
                prefix + ".id: pipe id " + std::to_string(link.id) +
                    " is already used by another pipe"
            );
        }
        if(link.sourceNode == 0){
            result.addError(location, prefix + ".source: must reference a node");
        }
        if(link.sourcePort.empty()){
            result.addError(location, prefix + ".sourcePort: must not be empty");
        }
        if(link.targetNode == 0){
            result.addError(location, prefix + ".target: must reference a node");
        }
        if(link.targetPort.empty()){
            result.addError(location, prefix + ".targetPort: must not be empty");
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
                "behavior: \"" + raw + "\" must be a script header path under "
                    "Scripts/ whose file name is a valid class name"
            );
            continue;
        }

        if(!seen.insert(lowerAscii(normalized)).second){
            result.addError(
                location,
                "behavior: duplicate script \"" + normalized + "\""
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
                "behavior: script header " + normalized + ".hpp was not found"
            );
        }
        if(!isRegularFile(source)){
            result.addError(
                location,
                "behavior: script source " + normalized + ".cpp was not found"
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
                std::string("roots.") + key + ": object " + std::to_string(rootId)
                    + " does not exist"
            );
            return;
        }
        if(it->second.world != expected){
            result.addError(
                engineLocation,
                std::string("roots.") + key + ": object " + std::to_string(rootId)
                    + " is not in the " + worldName(expected) + " world"
            );
        }
        if(it->second.parent != 0){
            result.addError(
                objectLocation(rootId),
                std::string("root object in roots.") + key + " must have parent 0"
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
            result.addError(location, "parent: must not be negative");
        }

        if(object.parent > 0){
            const auto parentIt = project.objects.find(object.parent);
            if(parentIt == project.objects.end()){
                result.addError(
                    location,
                    "parent: object " + std::to_string(object.parent)
                        + " does not exist"
                );
            }else{
                const ObjectData& parent = parentIt->second;
                if(parent.world != object.world){
                    result.addError(
                        location,
                        "parent: object " + std::to_string(object.parent)
                            + " belongs to a different world"
                    );
                }
                if(std::find(
                       parent.children.begin(),
                       parent.children.end(),
                       id
                   ) == parent.children.end()){
                    result.addError(
                        location,
                        "parent: object " + std::to_string(object.parent)
                            + " does not list object " + std::to_string(id)
                            + " in children"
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
                    std::string("object has parent 0 but is not the ")
                        + worldName(object.world) + " root (root is "
                        + std::to_string(expectedRoot) + ")"
                );
            }
        }

        std::unordered_set<int> seenChildren;
        for(const int childId : object.children){
            if(childId <= 0){
                result.addError(
                    location,
                    "children: contains invalid object id " + std::to_string(childId)
                );
                continue;
            }
            if(!seenChildren.insert(childId).second){
                result.addError(
                    location,
                    "children: contains duplicate object id " + std::to_string(childId)
                );
                continue;
            }

            const auto childIt = project.objects.find(childId);
            if(childIt == project.objects.end()){
                result.addError(
                    location,
                    "children: object " + std::to_string(childId) + " does not exist"
                );
                continue;
            }

            const ObjectData& child = childIt->second;
            if(child.world != object.world){
                result.addError(
                    location,
                    "children: object " + std::to_string(childId)
                        + " belongs to a different world"
                );
            }
            if(child.parent != id){
                result.addError(
                    location,
                    "children: object " + std::to_string(childId)
                        + " has parent " + std::to_string(child.parent)
                        + ", expected " + std::to_string(id)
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
                "parent chain contains a cycle"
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
                "hierarchy contains a cycle or a child reachable through two parents"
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
                "object is not reachable from either root"
            );
        }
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
                "must be a relative path under Assets/Images"
            );
        }else if(!projectRoot.empty() &&
                 !std::filesystem::is_regular_file(
                     projectRoot / "Assets" / "Images" / imagePath
                 )){
            result.addError(
                location,
                "image file not found under Assets/Images"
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
            result.addError(location, "id: must be a positive integer");
        }
        if(object.id != id){
            result.addError(
                location,
                "id: field " + std::to_string(object.id)
                    + " does not match the file name"
            );
        }
        if(trimCopy(object.name).empty()){
            result.addError(location, "name: must not be empty");
        }
        if(!isIdentifier(object.className)){
            result.addError(
                location,
                "class: \"" + object.className + "\" is not a valid identifier"
            );
        }else if(isReservedTypeName(object.className)){
            result.addError(
                location,
                "class: \"" + object.className + "\" is a reserved name"
            );
        }else{
            const std::string lower = lowerAscii(object.className);
            const auto inserted = classNames.emplace(lower, id);
            if(!inserted.second){
                result.addError(
                    location,
                    "class: \"" + object.className + "\" is already used by object "
                        + std::to_string(inserted.first->second)
                );
            }
        }

        if(is3D){
            if(!object.transform.has_value()){
                result.addError(location, "transform: 3D object is missing transform");
            }else{
                const TransformData& transform = *object.transform;
                if(!allFinite(transform.translate) ||
                   !allFinite(transform.rotate) ||
                   !allFinite(transform.scale)){
                    result.addError(location, "transform: values must be finite");
                }
            }
            if(object.transform2D.has_value()){
                result.addError(
                    location,
                    "transform2D: 3D object must not have transform2D"
                );
            }
            if(object.props.rect.has_value()){
                result.addError(location, "props.rect: only allowed on 2D objects");
            }
            if(object.props.canvas.has_value()){
                result.addError(location, "props.canvas: only allowed on 2D objects");
            }
        }else{
            if(!object.transform2D.has_value()){
                result.addError(
                    location,
                    "transform2D: 2D object is missing transform2D"
                );
            }else{
                const Transform2DData& transform = *object.transform2D;
                if(!allFinite(transform.position) ||
                   !std::isfinite(transform.width) ||
                   !std::isfinite(transform.height)){
                    result.addError(location, "transform2D: values must be finite");
                }
                if(transform.width <= 0.0){
                    result.addError(
                        location,
                        "transform2D.width: must be greater than zero"
                    );
                }
                if(transform.height <= 0.0){
                    result.addError(
                        location,
                        "transform2D.height: must be greater than zero"
                    );
                }
            }
            if(object.transform.has_value()){
                result.addError(
                    location,
                    "transform: 2D object must not have transform"
                );
            }
            if(object.props.mesh.has_value()){
                result.addError(location, "props.mesh: only allowed on 3D objects");
            }
            if(object.props.shader.has_value()){
                result.addError(location, "props.shader: only allowed on 3D objects");
            }
            if(object.props.camera.has_value()){
                result.addError(location, "props.camera: only allowed on 3D objects");
            }
            if(object.props.light.has_value()){
                result.addError(location, "props.light: only allowed on 3D objects");
            }
            if(object.props.graphicPipeInput.has_value()){
                result.addError(
                    location,
                    "props.graphicPipeInput: only allowed on 3D objects"
                );
            }
            if(object.props.animator.has_value()){
                result.addError(
                    location,
                    "props.animator: only allowed on 3D objects"
                );
            }
        }

        if(is3D && object.props.mesh.has_value()){
            const MeshPropData& mesh = *object.props.mesh;
            std::string normalized;
            if(mesh.source.empty()){
                result.addError(location, "props.mesh.source: must not be empty");
            }else if(!normalizeRelativePath(mesh.source, normalized)){
                result.addError(
                    location,
                    "props.mesh.source: must be a relative path under Assets/Models"
                );
            }else if(!projectRoot.empty() &&
                     !isRegularFile(
                         projectRoot / "Assets" / "Models" / std::filesystem::path(mesh.source)
                     )){
                result.addWarning(
                    location,
                    "props.mesh.source: model " + mesh.source
                        + " was not found under Assets/Models"
                );
            }
            if(!allFinite(mesh.color)){
                result.addError(location, "props.mesh.color: values must be finite");
            }
            if(!object.props.shader.has_value()){
                result.addWarning(
                    location,
                    "props.mesh: object has a mesh but no shader; the engine will not render it"
                );
            }
        }

        if(is3D && object.props.shader.has_value()){
            const ShaderPropData& shader = *object.props.shader;
            std::string normalized;
            if(shader.config.empty()){
                result.addError(location, "props.shader.config: must not be empty");
            }else if(!normalizeRelativePath(shader.config, normalized)){
                result.addError(
                    location,
                    "props.shader.config: must be a relative path under Assets/Shaders"
                );
            }else if(!projectRoot.empty() &&
                     !isRegularFile(
                         projectRoot / "Assets" / "Shaders"
                             / std::filesystem::path(shader.config)
                     )){
                result.addWarning(
                    location,
                    "props.shader.config: shader config " + shader.config
                        + " was not found under Assets/Shaders"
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
                    "props.camera.fov: must be in the range (0, pi) radians"
                );
            }
            if(!std::isfinite(camera.nearPlane) || camera.nearPlane <= 0.0){
                result.addError(
                    location,
                    "props.camera.near: must be greater than zero"
                );
            }
            if(!std::isfinite(camera.farPlane) ||
               camera.farPlane <= camera.nearPlane){
                result.addError(
                    location,
                    "props.camera.far: must be greater than near"
                );
            }
            if(camera.rayTracingSupersampling < 1){
                result.addError(
                    location,
                    "props.camera.rayTracingSupersampling: must be an integer >= 1"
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
                        "props.camera.raytracingShader: must be a relative path under Assets/Shaders"
                    );
                }else if(!projectRoot.empty()){
                    const std::filesystem::path configPath =
                        projectRoot / "Assets" / "Shaders" /
                        std::filesystem::path(normalized);
                    if(!isRegularFile(configPath)){
                        result.addWarning(
                            location,
                            "props.camera.raytracingShader: shader config " +
                                camera.raytracingShader +
                                " was not found under Assets/Shaders"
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
                                "props.camera.raytracingShader: " +
                                    configError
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
                                    "props.camera.raytracingShader: compute shader " +
                                        computeFile +
                                        " was not found"
                                );
                            }
                        }
                    }
                }
            }

            if(!allFinite(camera.clearColor)){
                result.addError(
                    location,
                    "props.camera.clearColor: values must be finite"
                );
            }
            if(std::isfinite(camera.clearColor[3]) &&
               (camera.clearColor[3] < 0.0 ||
                camera.clearColor[3] > 1.0)){
                result.addError(
                    location,
                    "props.camera.clearColor: alpha must be in the range [0, 1]"
                );
            }
            if(camera.skyboxMode != SkyboxMode::SolidColor){
                if(camera.skybox.empty()){
                    result.addWarning(
                        location,
                        "props.camera.skybox: skybox mode has no JSON path; using clearColor"
                    );
                }else{
                    std::string normalizedSkybox;
                    if(!normalizeRelativePath(
                           camera.skybox,
                           normalizedSkybox
                       )){
                        result.addError(
                            location,
                            "props.camera.skybox: must be a relative path under Assets/Skyboxes"
                        );
                    }else if(!projectRoot.empty()){
                        if(std::filesystem::path(normalizedSkybox)
                               .extension() != ".json"){
                            result.addWarning(
                                location,
                                "props.camera.skybox: skybox asset must be a .json file"
                            );
                        }else{
                            const std::filesystem::path skyboxJsonPath =
                                projectRoot / "Assets" / "Skyboxes" /
                                std::filesystem::u8path(normalizedSkybox);
                            if(!isRegularFile(skyboxJsonPath)){
                                result.addWarning(
                                    location,
                                    "props.camera.skybox: skybox JSON " +
                                        camera.skybox +
                                        " was not found under Assets/Skyboxes"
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
                    "props.camera: camera has no graphicPipeInput; it is not bound to a pipe"
                );
            }
        }

        if(is3D && object.props.graphicPipeInput.has_value()){
            if(!object.props.camera.has_value()){
                result.addWarning(
                    location,
                    "props.graphicPipeInput: object has no camera prop"
                );
            }

            const int pipeId = object.props.graphicPipeInput->pipe;
            if(pipeId <= 0){
                if(pipelineImageSources.count(id) == 0){
                    result.addWarning(
                        location,
                        "props.graphicPipeInput.pipe: pipe is empty (unbound)"
                    );
                }
            }else{
                cameraRefs[pipeId].push_back(id);
                if(pipeIds.count(pipeId) == 0){
                    result.addError(
                        location,
                        "props.graphicPipeInput.pipe: GraphicPipe "
                            + std::to_string(pipeId) + " does not exist"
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
                    "props.light.type: must be \"directional\" or \"point\""
                );
            }
            if(!allFinite(light.color)){
                result.addError(location, "props.light.color: values must be finite");
            }
            if(!std::isfinite(light.intensity) || light.intensity < 0.0){
                result.addError(
                    location,
                    "props.light.intensity: must be a finite, non-negative number"
                );
            }
            if(!std::isfinite(light.range) || light.range < 0.0){
                result.addError(
                    location,
                    "props.light.range: must be a finite, non-negative number"
                );
            }
        }

        if(is3D && object.props.animator.has_value()){
            const AnimatorPropData& animator = *object.props.animator;
            if(!std::isfinite(animator.speed)){
                result.addError(location, "props.animator.speed: must be finite");
            }
            if(!object.props.mesh.has_value()){
                result.addWarning(
                    location,
                    "props.animator: object has no mesh; the animator will be skipped"
                );
            }else{
                std::string extension =
                    std::filesystem::path(object.props.mesh->source).extension().string();
                if(lowerAscii(extension) == ".egm"){
                    result.addWarning(
                        location,
                        "props.animator: .egm models have no skeleton/animation data yet"
                    );
                }
            }
        }

        if(!is3D && object.props.rect.has_value()){
            if(!allFinite(object.props.rect->color)){
                result.addError(location, "props.rect.color: values must be finite");
            }
            if(object.transform2D.has_value()){
                rectZ[object.transform2D->position[2]].push_back(id);
            }
        }

        if(!is3D && object.props.canvas.has_value()){
            const int pipeId = object.props.canvas->pipe;
            if(pipeId <= 0){
                if(pipelineImageTargets.count(id) == 0){
                    result.addWarning(
                        location,
                        "props.canvas.pipe: pipe is empty (unbound)"
                    );
                }
            }else{
                canvasRefs[pipeId].push_back(id);
                if(pipeIds.count(pipeId) == 0){
                    result.addError(
                        location,
                        "props.canvas.pipe: GraphicPipe " + std::to_string(pipeId)
                            + " does not exist"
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
                    "GraphicPipe " + std::to_string(pipe.id)
                        + " is not referenced by any camera or canvas"
                );
            }else{
                result.addWarning(
                    "Objects/engine.json",
                    "GraphicPipe " + std::to_string(pipe.id)
                        + " has no camera input (props.graphicPipeInput.pipe)"
                );
            }
        }else if(cameraIt->second.size() > 1){
            result.addError(
                objectLocation(cameraIt->second[1]),
                "props.graphicPipeInput.pipe: GraphicPipe "
                    + std::to_string(pipe.id)
                    + " is referenced as camera input by objects "
                    + joinIds(cameraIt->second)
            );
        }

        const auto canvasIt = canvasRefs.find(pipe.id);
        if(canvasIt == canvasRefs.end() || canvasIt->second.empty()){
            const auto cameraItForOutput = cameraRefs.find(pipe.id);
            if(cameraItForOutput != cameraRefs.end() &&
               !cameraItForOutput->second.empty()){
                result.addWarning(
                    "Objects/engine.json",
                    "GraphicPipe " + std::to_string(pipe.id)
                        + " has no canvas output (props.canvas.pipe)"
                );
            }
        }else if(canvasIt->second.size() > 1){
            result.addError(
                objectLocation(canvasIt->second[1]),
                "props.canvas.pipe: GraphicPipe " + std::to_string(pipe.id)
                    + " is referenced as canvas output by objects "
                    + joinIds(canvasIt->second)
            );
        }
    }

    if(cameras.empty()){
        result.addWarning(
            "Objects/engine.json",
            "project has no 3D camera; the engine will use its default camera"
        );
    }

    if(lightCount > 8){
        result.addWarning(
            "Objects/engine.json",
            "project has " + std::to_string(lightCount)
                + " lights; the engine renderer supports at most 8"
        );
    }

    const auto validateZDuplicates = [&](const std::map<double, std::vector<int>>& groups,
                                         const char* propName){
        for(const auto& group : groups){
            if(group.second.size() <= 1){
                continue;
            }
            result.addWarning(
                objectLocation(group.second.front()),
                std::string("transform2D.position[2]: z=")
                    + std::to_string(group.first) + " is duplicated by "
                    + propName + " objects " + joinIds(group.second)
                    + " (draw order is undefined)"
            );
        }
    };
    validateZDuplicates(rectZ, "rect");
    validateZDuplicates(canvasZ, "canvas");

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
