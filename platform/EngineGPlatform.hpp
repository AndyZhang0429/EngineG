#ifndef ENGINEG_PLATFORM_HPP
#define ENGINEG_PLATFORM_HPP

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace engineg::platform {

// File naming helpers for build outputs.
std::string sharedLibraryFileName(const std::string& baseName);
std::string executableFileName(const std::string& baseName);
std::filesystem::path userConfigPath(
    const std::string& application,
    const std::string& fileName
);

// Opens the operating system's folder chooser. Returns true and fills
// selectedPath when a folder is chosen. A cancelled chooser returns false with
// an empty error; failures return false with a user-readable error.
bool pickFolder(
    const std::filesystem::path& initialPath,
    std::filesystem::path& selectedPath,
    std::string& error,
    const std::string& title = "Select Project Folder"
);

// Loads a generated project's in-process runtime module and resolves its C ABI.
class RuntimeLibrary {
    public:
        RuntimeLibrary();
        ~RuntimeLibrary();

        RuntimeLibrary(const RuntimeLibrary&) = delete;
        RuntimeLibrary& operator=(const RuntimeLibrary&) = delete;

        bool load(const std::filesystem::path& path, std::string& error);
        void unload();
        bool loaded() const;

        void* createState(std::string& error);
        void destroyState(void* state);
        void* root3D(void* state) const;
        void* root2D(void* state) const;
        // Optional export: applies the generated pipeline mapping graph to the
        // renderer. Older runtime modules simply do not provide it.
        void applyPipelineMappingGraph(void* state, void* engine) const;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
};

bool replaceFileAtomically(
    const std::filesystem::path& temporary,
    const std::filesystem::path& target,
    std::string& error
);

// Runs a child process without a shell and redirects stdout/stderr to a log.
// extraPathDirectory, when non-empty, is prepended to the child's PATH.
bool runProcess(
    const std::vector<std::string>& arguments,
    const std::filesystem::path& workingDirectory,
    const std::filesystem::path& outputLog,
    bool appendLog,
    const std::filesystem::path& extraPathDirectory,
    const std::filesystem::path& tempDirectory,
    int& exitCode,
    std::string& error
);

} // namespace engineg::platform

#endif
