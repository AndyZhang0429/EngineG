#ifndef EDITOR_PIPELINE_PIPELINEMODEL_HPP
#define EDITOR_PIPELINE_PIPELINEMODEL_HPP

#include "editor/project/ProjectData.hpp"
#include "editor/project/ProjectValidation.hpp"

#include <string>
#include <vector>

namespace editor {

// Image pipes carry a dynamic image. Integer ports are property connections,
// not parts of the dynamic render graph. The canvas width and height are
// exposed as two separate integer ports.
enum class PipelinePortKind {
    Image,
    Integer
};

enum class PipelineNodeCategory {
    Object,
    Tool,
    Source
};

inline const char* pipelinePortKindName(PipelinePortKind kind){
    return kind == PipelinePortKind::Image ? "image" : "int";
}

struct PipelinePort {
    std::string id;
    std::string label;
    PipelinePortKind kind = PipelinePortKind::Image;
    // True for dynamic image content (used for topological ordering). Integer
    // IO inputs can be dynamic=false while still being drawn in the IO box.
    bool dynamic = true;
    bool required = false;
    bool connected = false;
    std::string value;
};

struct PipelineProperty {
    std::string label;
    std::string value;
};

struct PipelineNode {
    // Positive object ids are project objects; negative ids are pipeline-only
    // tools/sources stored in engine.json.pipelineTools.
    int objectId = 0;
    std::string name;
    std::string className;
    PipelineNodeCategory category = PipelineNodeCategory::Object;
    World world = World::ThreeD;
    std::vector<PipelinePort> inputs;
    std::vector<PipelinePort> outputs;
    std::vector<PipelineProperty> properties;
    // Parameters copied from engine.json.pipelineTools when this is a
    // pipeline-only tool/source node.
    PipelineToolKind toolKind = PipelineToolKind::Invert;
    float toolFactor = 0.5f;
    std::array<double, 4> toolColor = {1.0, 1.0, 1.0, 1.0};
    int toolValue = 0;
    std::string toolImage;
    int canvasPixelWidth = 0;
    int canvasPixelHeight = 0;
};

struct PipelineLink {
    bool dynamic = true;
    PipelinePortKind kind = PipelinePortKind::Image;
    int pipeId = 0;
    int fromObjectId = 0;
    std::string fromPort;
    int toObjectId = 0;
    std::string toPort;
};

// Presentation-only viewport used to turn normalized canvas rectangles into
// pixel sizes. Runtime rendering resolves the real size from the active view.
struct PipelineViewportReference {
    int width = 0;
    int height = 0;
};

struct PipelineGraph {
    std::vector<PipelineNode> nodes;
    // Dynamic links are the image graph used for topological ordering. Property
    // links expose values such as the canvas size but are not dynamic edges.
    std::vector<PipelineLink> dynamicLinks;
    std::vector<PipelineLink> propertyLinks;
    std::vector<int> topoOrder;
    ValidationResult issues;

    bool valid() const{
        return !issues.hasErrors();
    }
};

PipelineGraph buildPipelineGraph(
    const Project& project,
    PipelineViewportReference reference = {}
);

} // namespace editor

#endif
