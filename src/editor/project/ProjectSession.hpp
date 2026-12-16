#ifndef EDITOR_PROJECT_PROJECTSESSION_HPP
#define EDITOR_PROJECT_PROJECTSESSION_HPP

#include "ProjectData.hpp"
#include "ProjectValidation.hpp"

#include <filesystem>
#include <string>

namespace editor {

struct ProjectCreateOptions {
    ProjectData data;
    // Directory whose top-level files are copied into Assets/Shaders. When
    // empty, no shader templates are copied.
    std::filesystem::path shaderTemplateDir;
};

// Owns one open project and its on-disk truth under Objects/ and data.json.
// P0 covers creation, loading, saving and validation; code generation, build
// and run are layered on top by later editor milestones.
class ProjectSession {
    public:
        ProjectSession() = default;

        // Creates a new project at an empty (or not yet existing) directory.
        // Required directories, root objects, CMakeLists.txt, .gitignore and
        // shader templates are written. Existing non-empty directories are
        // rejected and never overwritten.
        bool create(
            const std::filesystem::path& root,
            const ProjectCreateOptions& options,
            std::string& error
        );

        // Loads data.json, Objects/engine.json and all Objects/<id>.json.
        // Malformed JSON, wrong formats/versions and file naming errors are
        // fatal. Semantic validation problems (missing links, duplicate
        // classes, invalid props, ...) still open the project and are exposed
        // through validation() so the user can repair them.
        bool open(const std::filesystem::path& root, std::string& error);

        // Writes data.json, engine.json and every object atomically; obsolete
        // numeric object files are removed. Semantic validation does not block
        // saving (it blocks Build in later milestones).
        bool save(std::string& error);

        void close();

        bool isOpen() const{
            return open_;
        }

        const std::filesystem::path& root() const{
            return root_;
        }

        Project& project(){
            return project_;
        }

        const Project& project() const{
            return project_;
        }

        ValidationResult validate() const;

        const ValidationResult& validation() const{
            return validation_;
        }

    private:
        std::filesystem::path root_;
        Project project_;
        ValidationResult validation_;
        bool open_ = false;
};

} // namespace editor

#endif
