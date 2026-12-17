#ifndef ENGINE_PIPELINE_MAPPING_GRAPH_HPP
#define ENGINE_PIPELINE_MAPPING_GRAPH_HPP

#include <array>
#include <vector>
#include <string>

class BasicObject;
class BasicObject2D;

// The validated mapping logic the editor builds for the renderer. Nodes point
// at existing scene objects; the renderer never creates cameras or canvases
// from this graph. Image pipes have no fixed resolution: the connected
// canvas's runtime size is the render target.
enum class PipelineMappingPortKind {
    Image,
    Integer
};

enum class PipelineMappingNodeKind {
    Camera,
    Canvas,
    Invert,
    Blend,
    Split,
    Copy,
    ColorSource,
    ValueSource,
    ImageSource
};

struct PipelineMappingNode {
    // A camera node uses object3D; a canvas node uses object2D.
    BasicObject* object3D = nullptr;
    BasicObject2D* object2D = nullptr;
    // Pipeline-only nodes leave both pointers null and use kind.
    PipelineMappingNodeKind kind = PipelineMappingNodeKind::Camera;
    float factor = 0.5f;
    std::array<float, 4> color = {1.0f, 1.0f, 1.0f, 1.0f};
    int value = 0;
    std::string image;
};

struct PipelineMappingLink {
    int from = -1;
    int to = -1;
    PipelineMappingPortKind kind = PipelineMappingPortKind::Image;
    // Integer links carry property values (for example canvas width/height into
    // camera IO inputs) and do not participate in dynamic render ordering.
    bool dynamic = true;
    // Image links fill the canvas rectangle; a source/target size mismatch is
    // stretched to the canvas target.
    bool stretch = true;
    // Port names make integer links meaningful to the renderer: the source
    // canvas's actualWidth/actualHeight feeds targetWidth/targetHeight.
    std::string fromPort;
    std::string toPort;
};

struct PipelineMappingGraph {
    std::vector<PipelineMappingNode> nodes;
    std::vector<PipelineMappingLink> links;
    // Topological order of the dynamic connections, as node indices.
    std::vector<int> order;
};

#endif
