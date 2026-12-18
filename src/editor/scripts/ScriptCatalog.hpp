#ifndef EDITOR_SCRIPTS_SCRIPTCATALOG_HPP
#define EDITOR_SCRIPTS_SCRIPTCATALOG_HPP

#include "project/ProjectData.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace editor {

struct ScriptInfo {
    // Project-relative behavior path without the .hpp suffix, for example
    // "Scripts/Spin" or "Scripts/Gameplay/Enemy".
    std::string relativePath;
    std::string className;
    World world = World::ThreeD;
    bool worldKnown = false;
    bool hasSourceFile = false;
};

// Recursively finds Scripts/**/*.hpp and classifies each by its base class.
std::vector<ScriptInfo> collectProjectScripts(
    const std::filesystem::path& projectRoot
);

bool isValidScriptClassName(const std::string& name);

// Behavior entries may have been stored with or without the .hpp suffix.
std::string normalizeBehaviorPath(const std::string& raw);

bool behaviorMatchesScript(
    const std::string& behavior,
    const ScriptInfo& script
);

} // namespace editor

#endif
