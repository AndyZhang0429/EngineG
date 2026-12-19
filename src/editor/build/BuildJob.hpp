#ifndef EDITOR_BUILD_BUILDJOB_HPP
#define EDITOR_BUILD_BUILDJOB_HPP

#include <atomic>
#include <filesystem>
#include <string>
#include <vector>

namespace editor {

// Shared state of one background editor build. The worker fills the
// non-atomic fields before storing done=true with release semantics.
struct BuildJob {
    enum Stage {
        Generating = 0,
        Compiling = 1,
        Packaging = 2
    };

    std::atomic<int> stage{Generating};
    std::atomic<bool> done{false};
    bool startRuntime = false;
    bool rebuild = false;
    bool package = false;
    bool packageAttempted = false;
    bool packageSuccess = false;
    bool fullGeneration = false;
    bool codegenAttempted = false;
    bool codegenSuccess = true;
    bool buildAttempted = false;
    bool buildSuccess = false;
    bool success = false;
    int selectedObjectId = 0;
    std::vector<int> objectIds;
    std::string projectTarget;
    std::filesystem::path packageRoot;
    std::string error;
    std::string packageError;
    std::string buildLog;
};

} // namespace editor

#endif
