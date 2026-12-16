#ifndef EDITOR_PROJECT_PROJECTJSON_HPP
#define EDITOR_PROJECT_PROJECTJSON_HPP

#include "ProjectData.hpp"
#include "ProjectValidation.hpp"

#include <string>

namespace editor {

// Serializers always emit UTF-8, 4-space indentation and a trailing newline.
std::string serializeProjectData(const ProjectData& data);
std::string serializeEngineState(const EngineStateData& engine);
std::string serializeObject(const ObjectData& object);

// Parsers check JSON structure, field types, unknown fields and format/version
// headers. They do not check semantic constraints such as identifier validity,
// hierarchy links or pipe references; validateProject() does that.
bool parseProjectData(
    const std::string& text,
    ProjectData& data,
    ValidationResult& issues,
    const std::string& location = "data.json"
);

bool parseEngineState(
    const std::string& text,
    EngineStateData& engine,
    ValidationResult& issues,
    const std::string& location = "Objects/engine.json"
);

bool parseObject(
    const std::string& text,
    ObjectData& object,
    ValidationResult& issues,
    const std::string& location
);

} // namespace editor

#endif
