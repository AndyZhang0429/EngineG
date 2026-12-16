#ifndef EDITOR_CODEGEN_CODEGENERATOR_HPP
#define EDITOR_CODEGEN_CODEGENERATOR_HPP

#include "editor/project/ProjectData.hpp"

#include <filesystem>
#include <string>

namespace editor {

// Basic code generator: Objects/ -> Generated/Classes, EngineState, main.
// The generated project is rebuilt through the project's CMakeLists.txt.
class CodeGenerator {
    public:
        static bool generate(
            const Project& project,
            const std::filesystem::path& projectRoot,
            std::string& error
        );

        // Regenerates one object's class files plus EngineState. Used by the
        // editor for incremental, per-object generation.
        static bool generateObject(
            const Project& project,
            const std::filesystem::path& projectRoot,
            int objectId,
            std::string& error
        );
};

} // namespace editor

#endif
