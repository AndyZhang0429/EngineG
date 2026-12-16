#ifndef EDITOR_PROJECT_PROJECTVALIDATION_HPP
#define EDITOR_PROJECT_PROJECTVALIDATION_HPP

#include "ProjectData.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace editor {

enum class Severity {
    Error,
    Warning
};

struct ValidationIssue {
    Severity severity = Severity::Error;
    // Project-relative file path, e.g. "Objects/3.json".
    std::string location;
    std::string message;
};

struct ValidationResult {
    std::vector<ValidationIssue> issues;

    void addError(const std::string& location, const std::string& message);
    void addWarning(const std::string& location, const std::string& message);

    bool hasErrors() const;
    bool hasWarnings() const;
    std::size_t errorCount() const;
    std::size_t warningCount() const;

    // Human-readable multi-line report ("error: <location>: <message>").
    std::string summary() const;
};

// Validates schema-level semantics, hierarchy, property combinations, pipe
// bindings, behavior paths and cross-object warnings. When projectRoot is
// provided, missing scripts (error) and missing model/shader assets (warning)
// are checked as well. Load-time JSON/format errors are reported separately by
// the parser.
ValidationResult validateProject(
    const Project& project,
    const std::filesystem::path& projectRoot = {}
);

} // namespace editor

#endif
