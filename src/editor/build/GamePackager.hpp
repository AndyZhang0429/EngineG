#ifndef EDITOR_BUILD_GAMEPACKAGER_HPP
#define EDITOR_BUILD_GAMEPACKAGER_HPP

#include <filesystem>
#include <string>

namespace editor {

// Destination checks shared by the UI and the background packaging job.
// The destination must be an existing, empty directory outside the project.
bool validateGamePackageDestination(
    const std::filesystem::path& projectRoot,
    const std::filesystem::path& destination,
    std::string& error
);

// Copies the current-platform game executable, its runtime libraries, and the
// project's Assets/ tree into destination, producing a directly runnable
// package. The runtime-only editor module is not copied.
bool packageGameBinary(
    const std::filesystem::path& projectRoot,
    const std::string& projectTarget,
    const std::filesystem::path& destination,
    std::string& error
);

} // namespace editor

#endif
