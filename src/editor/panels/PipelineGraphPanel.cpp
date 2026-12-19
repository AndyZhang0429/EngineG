// Blender-like view of the project's object pipeline. Object properties are
// shown separately from typed dynamic ports. Dynamic image pipes carry no
// fixed size: the target canvas supplies the runtime size.
#include "panels/PipelineGraphPanel.hpp"

#include "EditorShared.hpp"
#include "pipeline/PipelineModel.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace editor {

namespace {

constexpr float kNodeWidth = 330.0f;
constexpr float kHeaderHeight = 44.0f;
constexpr float kSectionHeight = 18.0f;
constexpr float kPropertyRowHeight = 20.0f;
constexpr float kPortRowHeight = 24.0f;
constexpr float kNodePadding = 8.0f;
constexpr float kColumnGap = 150.0f;
constexpr float kNodeGap = 22.0f;
constexpr float kBoxGap = 10.0f;
constexpr float kPortHitRadius = 12.0f;

constexpr ImU32 kCanvasBackground = IM_COL32(24, 27, 32, 255);
constexpr ImU32 kGridColor = IM_COL32(40, 45, 52, 255);
constexpr ImU32 kPropertyBoxFill = IM_COL32(43, 39, 32, 245);
constexpr ImU32 kDynamicBoxFill = IM_COL32(30, 36, 44, 245);
constexpr ImU32 kNodeBorder = IM_COL32(82, 92, 105, 255);
constexpr ImU32 kNodeBorderSelected = IM_COL32(125, 195, 255, 255);
constexpr ImU32 kNodeBorderError = IM_COL32(255, 98, 98, 255);
constexpr ImU32 kHeader3D = IM_COL32(49, 86, 128, 255);
constexpr ImU32 kHeader2D = IM_COL32(47, 104, 82, 255);
constexpr ImU32 kHeaderTool = IM_COL32(100, 76, 135, 255);
constexpr ImU32 kHeaderSource = IM_COL32(120, 88, 53, 255);
constexpr ImU32 kText = IM_COL32(225, 230, 238, 255);
constexpr ImU32 kTextDim = IM_COL32(145, 153, 166, 255);
constexpr ImU32 kTextValue = IM_COL32(190, 200, 214, 255);
constexpr ImU32 kSectionProperty = IM_COL32(235, 184, 90, 255);
constexpr ImU32 kSectionDynamic = IM_COL32(110, 175, 255, 255);
constexpr ImU32 kPipeColor = IM_COL32(115, 180, 255, 255);
constexpr ImU32 kErrorColor = IM_COL32(255, 100, 100, 255);

enum class RowKind {
    Section,
    Property,
    Port
};

struct NodeRow {
    RowKind kind = RowKind::Property;
    std::string label;
    std::string value;
    std::string typeName;
    bool input = false;
    bool required = false;
    bool connected = false;
    bool dynamicSection = false;
    float height = kPropertyRowHeight;
};

struct PortAnchor {
    std::string portId;
    ImVec2 position{0.0f, 0.0f}; // relative to the node's top-left
    bool input = false;
    bool dynamic = true;
    bool required = false;
    bool connected = false;
    PipelinePortKind kind = PipelinePortKind::Image;
};

struct NodeVisual {
    const PipelineNode* node = nullptr;
    std::vector<NodeRow> propertyRows;
    std::vector<NodeRow> dynamicRows;
    std::vector<PortAnchor> anchors;
    float propertyBoxHeight = 0.0f;
    float ioBoxHeight = 0.0f;
    float totalHeight = 0.0f;
    bool missingRequiredInput = false;
    bool cycleError = false;
};

struct LinkVisual {
    const PipelineLink* link = nullptr;
    ImVec2 p0{0.0f, 0.0f};
    ImVec2 p1{0.0f, 0.0f};
    ImVec2 p2{0.0f, 0.0f};
    ImVec2 p3{0.0f, 0.0f};
};

ImVec2 add(ImVec2 a, ImVec2 b){
    return ImVec2(a.x + b.x, a.y + b.y);
}

ImVec2 sub(ImVec2 a, ImVec2 b){
    return ImVec2(a.x - b.x, a.y - b.y);
}

ImVec2 mul(ImVec2 a, float value){
    return ImVec2(a.x * value, a.y * value);
}

float cubicValue(float p0, float p1, float p2, float p3, float t){
    const float inverse = 1.0f - t;
    return inverse * inverse * inverse * p0 +
        3.0f * inverse * inverse * t * p1 +
        3.0f * inverse * t * t * p2 +
        t * t * t * p3;
}

ImVec2 cubicPoint(const LinkVisual& link, float t){
    return ImVec2(
        cubicValue(link.p0.x, link.p1.x, link.p2.x, link.p3.x, t),
        cubicValue(link.p0.y, link.p1.y, link.p2.y, link.p3.y, t)
    );
}

float pointSegmentDistance(ImVec2 point, ImVec2 start, ImVec2 end){
    const float dx = end.x - start.x;
    const float dy = end.y - start.y;
    const float lengthSquared = dx * dx + dy * dy;
    float t = 0.0f;
    if(lengthSquared > 1.0e-6f){
        t = ((point.x - start.x) * dx + (point.y - start.y) * dy) /
            lengthSquared;
        t = std::clamp(t, 0.0f, 1.0f);
    }
    const ImVec2 closest(
        start.x + dx * t,
        start.y + dy * t
    );
    const float ex = point.x - closest.x;
    const float ey = point.y - closest.y;
    return std::sqrt(ex * ex + ey * ey);
}

float cubicDistance(const LinkVisual& link, ImVec2 point){
    constexpr int kSegments = 28;
    float best = std::numeric_limits<float>::max();
    ImVec2 previous = link.p0;
    for(int index = 1; index <= kSegments; ++index){
        const ImVec2 current = cubicPoint(
            link,
            static_cast<float>(index) / static_cast<float>(kSegments)
        );
        best = std::min(best, pointSegmentDistance(point, previous, current));
        previous = current;
    }
    return best;
}

bool pointInRect(ImVec2 point, ImVec2 minimum, ImVec2 maximum){
    return point.x >= minimum.x && point.y >= minimum.y &&
        point.x <= maximum.x && point.y <= maximum.y;
}

float textWidth(const char* text, float fontSize){
    return ImGui::GetFont()->CalcTextSizeA(
        fontSize,
        std::numeric_limits<float>::max(),
        0.0f,
        text
    ).x;
}

void drawText(
    ImDrawList* drawList,
    ImVec2 position,
    ImU32 color,
    const std::string& text,
    float fontSize
){
    drawList->AddText(
        ImGui::GetFont(),
        fontSize,
        position,
        color,
        text.c_str()
    );
}

NodeVisual buildNodeVisual(const PipelineNode& node){
    NodeVisual visual;
    visual.node = &node;

    const auto addSection = [&](
        std::vector<NodeRow>& rows,
        const std::string& label,
        bool dynamicSection
    ){
        NodeRow row;
        row.kind = RowKind::Section;
        row.label = label;
        row.dynamicSection = dynamicSection;
        row.height = kSectionHeight;
        rows.push_back(std::move(row));
    };

    const auto addPropertyRow = [&](const PipelineProperty& property){
        NodeRow row;
        row.kind = RowKind::Property;
        row.label = property.label;
        row.value = property.value;
        row.height = kPropertyRowHeight;
        visual.propertyRows.push_back(std::move(row));
    };

    const auto addPortRow = [&](std::vector<NodeRow>& rows,
                                const PipelinePort& port,
                                bool input,
                                float rowY){
        NodeRow row;
        row.kind = RowKind::Port;
        row.label = port.label;
        row.typeName = pipelinePortKindName(port.kind);
        row.input = input;
        row.required = port.required;
        row.connected = port.connected;
        if(port.dynamic){
            row.value = port.value.empty()
                ? Strings::getString("engineg.pipeline.port.dynamic")
                : port.value;
        }else{
            row.value = port.connected
                ? port.value
                : (port.required
                    ? Strings::getString("engineg.pipeline.port.unconnected")
                    : port.value);
        }
        row.height = kPortRowHeight;
        rows.push_back(row);

        PortAnchor anchor;
        anchor.portId = port.id;
        anchor.position = ImVec2(
            input ? 0.0f : kNodeWidth,
            rowY + kPortRowHeight * 0.5f
        );
        anchor.input = input;
        anchor.dynamic = port.dynamic;
        anchor.required = port.required;
        anchor.connected = port.connected;
        anchor.kind = port.kind;
        visual.anchors.push_back(std::move(anchor));
    };

    float propertyY = kHeaderHeight;
    addSection(
        visual.propertyRows,
        Strings::getString("engineg.pipeline.section.properties"),
        false
    );
    propertyY += kSectionHeight;
    for(const PipelinePort& port : node.outputs){
        if(!port.dynamic){
            addPortRow(visual.propertyRows, port, false, propertyY);
            propertyY += kPortRowHeight;
        }
    }
    for(const PipelineProperty& property : node.properties){
        addPropertyRow(property);
        propertyY += kPropertyRowHeight;
    }
    visual.propertyBoxHeight = propertyY + kNodePadding;

    float dynamicY = 0.0f;
    addSection(
        visual.dynamicRows,
        Strings::getString("engineg.pipeline.section.dynamic_io"),
        true
    );
    dynamicY += kSectionHeight;
    for(const PipelinePort& port : node.inputs){
        addPortRow(
            visual.dynamicRows,
            port,
            true,
            visual.propertyBoxHeight + kBoxGap + dynamicY
        );
        dynamicY += kPortRowHeight;
    }
    for(const PipelinePort& port : node.outputs){
        if(port.dynamic){
            addPortRow(
                visual.dynamicRows,
                port,
                false,
                visual.propertyBoxHeight + kBoxGap + dynamicY
            );
            dynamicY += kPortRowHeight;
        }
    }
    visual.ioBoxHeight = dynamicY + kNodePadding;
    visual.totalHeight = visual.propertyBoxHeight + kBoxGap + visual.ioBoxHeight;

    for(const PipelinePort& port : node.inputs){
        if(port.required && !port.connected){
            visual.missingRequiredInput = true;
            break;
        }
    }
    return visual;
}

void applyAutoLayout(
    const PipelineGraph& graph,
    const std::vector<NodeVisual>& visuals,
    std::unordered_map<int, ImVec2>& positions
){
    std::unordered_map<int, int> depthById;
    for(const PipelineNode& node : graph.nodes){
        depthById[node.objectId] = node.world == World::TwoD ? 1 : 0;
    }
    for(const int objectId : graph.topoOrder){
        const auto fromDepth = depthById.find(objectId);
        if(fromDepth == depthById.end()){
            continue;
        }
        for(const PipelineLink& link : graph.dynamicLinks){
            if(link.fromObjectId != objectId){
                continue;
            }
            const auto toDepth = depthById.find(link.toObjectId);
            if(toDepth == depthById.end()){
                continue;
            }
            toDepth->second = std::max(
                toDepth->second,
                fromDepth->second + 1
            );
        }
    }

    std::unordered_map<int, float> columnHeights;
    positions.clear();
    for(std::size_t index = 0; index < graph.nodes.size(); ++index){
        const PipelineNode& node = graph.nodes[index];
        const int depth = depthById[node.objectId];
        const float x = 48.0f + static_cast<float>(depth) *
            (kNodeWidth + kColumnGap);
        float& nextY = columnHeights[depth];
        if(nextY == 0.0f){
            nextY = 48.0f;
        }
        positions[node.objectId] = ImVec2(x, nextY);
        nextY += visuals[index].totalHeight + kNodeGap;
    }
}

struct LinkEndpoints {
    ImVec2 from;
    ImVec2 to;
};

bool findLinkEndpoints(
    const PipelineGraph& graph,
    const std::vector<NodeVisual>& visuals,
    const PipelineLink& link,
    const std::unordered_map<int, ImVec2>& positions,
    ImVec2 origin,
    float zoom,
    float panX,
    float panY,
    LinkEndpoints& endpoints
){
    const NodeVisual* fromNode = nullptr;
    const NodeVisual* toNode = nullptr;
    for(const NodeVisual& visual : visuals){
        if(visual.node->objectId == link.fromObjectId){
            fromNode = &visual;
        }
        if(visual.node->objectId == link.toObjectId){
            toNode = &visual;
        }
    }
    if(fromNode == nullptr || toNode == nullptr){
        return false;
    }

    const auto fromPositionIt = positions.find(link.fromObjectId);
    const auto toPositionIt = positions.find(link.toObjectId);
    if(fromPositionIt == positions.end() || toPositionIt == positions.end()){
        return false;
    }

    const auto toScreen = [&](ImVec2 graphPosition){
        return ImVec2(
            origin.x + panX + graphPosition.x * zoom,
            origin.y + panY + graphPosition.y * zoom
        );
    };

    bool fromFound = false;
    ImVec2 fromRelative(0.0f, 0.0f);
    for(const PortAnchor& anchor : fromNode->anchors){
        if(!anchor.input && anchor.portId == link.fromPort){
            fromRelative = anchor.position;
            fromFound = true;
            break;
        }
    }
    bool toFound = false;
    ImVec2 toRelative(0.0f, 0.0f);
    for(const PortAnchor& anchor : toNode->anchors){
        if(anchor.input && anchor.portId == link.toPort){
            toRelative = anchor.position;
            toFound = true;
            break;
        }
    }
    if(!fromFound || !toFound){
        return false;
    }

    endpoints.from = toScreen(add(fromPositionIt->second, fromRelative));
    endpoints.to = toScreen(add(toPositionIt->second, toRelative));
    (void)graph;
    return true;
}

void makeLinkCurve(
    ImVec2 from,
    ImVec2 to,
    float zoom,
    float drop,
    LinkVisual& visual
){
    visual.p0 = from;
    visual.p3 = to;
    const float horizontal = to.x - from.x;
    if(horizontal >= 0.0f){
        const float bend = std::max(45.0f * zoom, horizontal * 0.45f);
        visual.p1 = ImVec2(from.x + bend, from.y);
        visual.p2 = ImVec2(to.x - bend, to.y);
    }else{
        // Backward links loop beneath the nodes so the direction remains
        // readable.
        const float bend = 55.0f * zoom;
        const float offset = drop * zoom;
        visual.p1 = ImVec2(from.x + bend, from.y + offset);
        visual.p2 = ImVec2(to.x - bend, to.y + offset);
    }
}

std::vector<LinkVisual> buildLinkVisuals(
    const PipelineGraph& graph,
    const std::vector<NodeVisual>& visuals,
    const std::unordered_map<int, ImVec2>& positions,
    ImVec2 origin,
    float zoom,
    float panX,
    float panY
){
    std::vector<LinkVisual> result;
    result.reserve(graph.dynamicLinks.size() + graph.propertyLinks.size());
    const auto append = [&](const std::vector<PipelineLink>& links){
        for(const PipelineLink& link : links){
            LinkEndpoints endpoints;
            if(!findLinkEndpoints(
                   graph,
                   visuals,
                   link,
                   positions,
                   origin,
                   zoom,
                   panX,
                   panY,
                   endpoints
               )){
                continue;
            }
            LinkVisual visual;
            visual.link = &link;
            float drop = 82.0f;
            if(!link.dynamic){
                if(link.fromPort == "actualWidth"){
                    drop = 76.0f;
                }else if(link.fromPort == "actualHeight"){
                    drop = 104.0f;
                }else{
                    drop = 90.0f;
                }
            }
            makeLinkCurve(endpoints.from, endpoints.to, zoom, drop, visual);
            result.push_back(visual);
        }
    };
    append(graph.propertyLinks);
    append(graph.dynamicLinks);
    return result;
}

std::string nodeNameById(const PipelineGraph& graph, int objectId){
    for(const PipelineNode& node : graph.nodes){
        if(node.objectId == objectId){
            return node.name;
        }
    }
    return std::to_string(objectId);
}

std::string joinTopoOrder(const PipelineGraph& graph){
    std::string text;
    for(std::size_t index = 0; index < graph.topoOrder.size(); ++index){
        if(index != 0){
            text += " -> ";
        }
        text += nodeNameById(graph, graph.topoOrder[index]);
    }
    return text;
}

std::string linkLabel(const PipelineLink& link){
    if(link.dynamic){
        if(link.fromPort == "r"){
            return "R";
        }
        if(link.fromPort == "g"){
            return "G";
        }
        if(link.fromPort == "b"){
            return "B";
        }
        if(link.fromPort == "image1"){
            return Strings::getString("engineg.pipeline.link.image_1");
        }
        if(link.fromPort == "image2"){
            return Strings::getString("engineg.pipeline.link.image_2");
        }
        return Strings::getString("engineg.pipeline.name.image");
    }
    if(link.fromPort == "actualWidth"){
        return Strings::getString("engineg.pipeline.link.width_int");
    }
    if(link.fromPort == "actualHeight"){
        return Strings::getString("engineg.pipeline.link.height_int");
    }
    if(link.fromPort == "value"){
        return Strings::getString("engineg.pipeline.link.value_int");
    }
    return Strings::getString("engineg.pipeline.link.int");
}

ObjectData* findObject(Project& project, int objectId){
    return project.findObject(objectId);
}

bool pipeExists(const Project& project, int pipeId){
    if(pipeId <= 0){
        return false;
    }
    if(project.findPipe(pipeId) != nullptr){
        return true;
    }
    for(const PropertyPipeData& pipe : project.engine.propertyPipes){
        if(pipe.id == pipeId){
            return true;
        }
    }
    for(const PipelineLinkData& link : project.engine.pipelineLinks){
        if(link.id == pipeId){
            return true;
        }
    }
    return false;
}

bool disconnectPipeById(Project& project, int pipeId){
    if(pipeId <= 0){
        return false;
    }
    bool removed = false;
    for(auto& entry : project.objects){
        ObjectData& object = entry.second;
        if(object.props.graphicPipeInput.has_value() &&
           object.props.graphicPipeInput->pipe == pipeId){
            object.props.graphicPipeInput->pipe = 0;
            removed = true;
        }
        if(object.props.canvas.has_value() &&
           object.props.canvas->pipe == pipeId){
            object.props.canvas->pipe = 0;
            removed = true;
        }
    }
    auto& imagePipes = project.engine.pipes;
    const std::size_t imageCount = imagePipes.size();
    imagePipes.erase(
        std::remove_if(
            imagePipes.begin(),
            imagePipes.end(),
            [pipeId](const PipeData& pipe){
                return pipe.id == pipeId;
            }
        ),
        imagePipes.end()
    );
    removed = removed || imagePipes.size() != imageCount;

    auto& propertyPipes = project.engine.propertyPipes;
    const std::size_t propertyCount = propertyPipes.size();
    propertyPipes.erase(
        std::remove_if(
            propertyPipes.begin(),
            propertyPipes.end(),
            [pipeId](const PropertyPipeData& pipe){
                return pipe.id == pipeId;
            }
        ),
        propertyPipes.end()
    );
    removed = removed || propertyPipes.size() != propertyCount;

    auto& pipelineLinks = project.engine.pipelineLinks;
    const std::size_t linkCount = pipelineLinks.size();
    pipelineLinks.erase(
        std::remove_if(
            pipelineLinks.begin(),
            pipelineLinks.end(),
            [pipeId](const PipelineLinkData& link){
                return link.id == pipeId;
            }
        ),
        pipelineLinks.end()
    );
    removed = removed || pipelineLinks.size() != linkCount;
    return removed;
}

int allocatePipeId(const Project& project){
    int next = 1;
    for(const PipeData& pipe : project.engine.pipes){
        next = std::max(next, pipe.id + 1);
    }
    for(const PropertyPipeData& pipe : project.engine.propertyPipes){
        next = std::max(next, pipe.id + 1);
    }
    for(const PipelineLinkData& link : project.engine.pipelineLinks){
        next = std::max(next, link.id + 1);
    }
    return next;
}

int allocateToolNodeId(const Project& project){
    int next = -1;
    for(const PipelineToolData& tool : project.engine.pipelineTools){
        next = std::min(next, tool.id - 1);
    }
    return next;
}

PipelineToolData* findPipelineTool(Project& project, int toolId){
    for(PipelineToolData& tool : project.engine.pipelineTools){
        if(tool.id == toolId){
            return &tool;
        }
    }
    return nullptr;
}

std::vector<int> portPipeIds(
    const Project& project,
    int nodeId,
    const std::string& portId,
    bool input
){
    std::vector<int> ids;
    const ObjectData* object = project.findObject(nodeId);
    if(object != nullptr){
        if(portId == "image"){
            if(input && object->props.canvas.has_value() &&
               object->props.canvas->pipe > 0){
                ids.push_back(object->props.canvas->pipe);
            }
            if(!input && object->props.graphicPipeInput.has_value() &&
               object->props.graphicPipeInput->pipe > 0){
                ids.push_back(object->props.graphicPipeInput->pipe);
            }
        }
        for(const PropertyPipeData& pipe : project.engine.propertyPipes){
            if(input && pipe.targetObject == nodeId &&
               pipe.targetPort == portId){
                ids.push_back(pipe.id);
            }
            if(!input && pipe.sourceObject == nodeId &&
               pipe.sourcePort == portId){
                ids.push_back(pipe.id);
            }
        }
    }
    for(const PipelineLinkData& link : project.engine.pipelineLinks){
        if(input && link.targetNode == nodeId &&
           link.targetPort == portId){
            ids.push_back(link.id);
        }
        if(!input && link.sourceNode == nodeId &&
           link.sourcePort == portId){
            ids.push_back(link.id);
        }
    }
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return ids;
}

void disconnectPortConnections(
    Project& project,
    int nodeId,
    const std::string& portId,
    bool input
){
    for(const int pipeId : portPipeIds(project, nodeId, portId, input)){
        disconnectPipeById(project, pipeId);
    }
}

bool removeToolNode(Project& project, int toolId){
    if(toolId >= 0){
        return false;
    }
    const auto toolIt = std::find_if(
        project.engine.pipelineTools.begin(),
        project.engine.pipelineTools.end(),
        [toolId](const PipelineToolData& tool){
            return tool.id == toolId;
        }
    );
    if(toolIt == project.engine.pipelineTools.end()){
        return false;
    }

    auto& links = project.engine.pipelineLinks;
    links.erase(
        std::remove_if(
            links.begin(),
            links.end(),
            [toolId](const PipelineLinkData& link){
                return link.sourceNode == toolId || link.targetNode == toolId;
            }
        ),
        links.end()
    );
    project.engine.pipelineTools.erase(toolIt);
    return true;
}

bool connectPorts(
    Project& project,
    int sourceNodeId,
    const std::string& sourcePort,
    int targetNodeId,
    const std::string& targetPort,
    PipelinePortKind kind
){
    if(sourceNodeId == 0 || targetNodeId == 0 ||
       sourceNodeId == targetNodeId){
        return false;
    }
    const PipelineGraph graph = buildPipelineGraph(project);
    const PipelineNode* sourceNode = nullptr;
    const PipelineNode* targetNode = nullptr;
    for(const PipelineNode& node : graph.nodes){
        if(node.objectId == sourceNodeId){
            sourceNode = &node;
        }
        if(node.objectId == targetNodeId){
            targetNode = &node;
        }
    }
    if(sourceNode == nullptr || targetNode == nullptr){
        return false;
    }
    const auto findPort = [](const std::vector<PipelinePort>& ports,
                             const std::string& portId)
        -> const PipelinePort*{
        for(const PipelinePort& port : ports){
            if(port.id == portId){
                return &port;
            }
        }
        return nullptr;
    };
    const PipelinePort* sourcePortSpec = findPort(
        sourceNode->outputs,
        sourcePort
    );
    const PipelinePort* targetPortSpec = findPort(
        targetNode->inputs,
        targetPort
    );
    if(sourcePortSpec == nullptr || targetPortSpec == nullptr ||
       sourcePortSpec->kind != kind || targetPortSpec->kind != kind){
        return false;
    }
    const bool imageKind = kind == PipelinePortKind::Image;
    if(sourcePortSpec->dynamic != imageKind ||
       targetPortSpec->dynamic != imageKind){
        return false;
    }

    disconnectPortConnections(project, sourceNodeId, sourcePort, false);
    disconnectPortConnections(project, targetNodeId, targetPort, true);

    ObjectData* source = findObject(project, sourceNodeId);
    ObjectData* target = findObject(project, targetNodeId);

    if(kind == PipelinePortKind::Image && source != nullptr &&
       target != nullptr){
        if(sourcePort != "image" || targetPort != "image" ||
           !source->props.graphicPipeInput.has_value() ||
           !source->props.camera.has_value() ||
           !target->props.canvas.has_value()){
            // Not a direct camera -> canvas image link; fall back to a generic
            // pipeline link below.
        }else{
            const int newPipeId = allocatePipeId(project);
            project.engine.pipes.push_back(PipeData{newPipeId});
            // Object references stay valid across pipe-list edits.
            source->props.graphicPipeInput->pipe = newPipeId;
            target->props.canvas->pipe = newPipeId;
            return true;
        }
    }

    if(kind == PipelinePortKind::Integer && source != nullptr &&
       target != nullptr){
        if((sourcePort != "actualWidth" && sourcePort != "actualHeight") ||
           (targetPort != "targetWidth" && targetPort != "targetHeight") ||
           !source->props.canvas.has_value() ||
           !target->props.camera.has_value() ||
           !target->props.graphicPipeInput.has_value()){
            // Not a direct canvas -> camera integer link; use a generic link.
        }else{
            const int newPipeId = allocatePipeId(project);
            project.engine.propertyPipes.push_back(PropertyPipeData{
                newPipeId,
                sourceNodeId,
                sourcePort,
                targetNodeId,
                targetPort
            });
            return true;
        }
    }

    const int newPipeId = allocatePipeId(project);
    project.engine.pipelineLinks.push_back(PipelineLinkData{
        newPipeId,
        sourceNodeId,
        sourcePort,
        targetNodeId,
        targetPort,
        kind == PipelinePortKind::Image
    });
    return true;
}
} // namespace

void PipelineGraphPanel::reset(){
    positions_.clear();
    panX_ = 0.0f;
    panY_ = 0.0f;
    zoom_ = 1.0f;
    lastCanvasWidth_ = 0.0f;
    lastCanvasHeight_ = 0.0f;
    autoLayoutRequested_ = true;
    fitRequested_ = true;
    selectedNodeId_ = 0;
    selectedPipeId_ = 0;
    draggingNodeId_ = 0;
    linkSourceNodeId_ = 0;
    linkSourcePort_.clear();
    linkSourceIsInput_ = false;
    linkSourceKind_ = PipelinePortKind::Image;
    lastActionError_.clear();
}

void PipelineGraphPanel::draw(
    Project& project,
    int& selectedObjectId,
    const ModifiedCallback& onModified
){
    const bool open = ImGui::Begin(
        uiTitle("engineg.panel.pipeline.title").c_str(),
        nullptr,
        ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoScrollWithMouse
    );
    if(!open){
        ImGui::End();
        return;
    }

    // Toolbar. A disconnect is applied before rebuilding the graph below.
    if(ImGui::Button(
           Strings::getString("engineg.pipeline.auto_layout").c_str()
       )){
        autoLayoutRequested_ = true;
    }
    ImGui::SameLine();
    if(ImGui::Button(Strings::getString("engineg.pipeline.fit").c_str())){
        fitRequested_ = true;
    }
    ImGui::SameLine();
    ImGui::TextDisabled(
        "%s",
        Strings::getString("engineg.pipeline.toolbar_hint").c_str()
    );
    if(selectedPipeId_ > 0 && pipeExists(project, selectedPipeId_)){
        ImGui::SameLine();
        const std::string pipeLabel = Strings::format(
            "engineg.pipeline.selected_pipe",
            selectedPipeId_
        );
        ImGui::TextUnformatted(pipeLabel.c_str());
        ImGui::SameLine();
        if(ImGui::Button(
               Strings::getString("engineg.pipeline.disconnect").c_str()
           )){
            disconnectPipeById(project, selectedPipeId_);
            selectedPipeId_ = 0;
            onModified();
        }
    }

    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled(
        "%s",
        Strings::getString("engineg.pipeline.help.connect").c_str()
    );
    ImGui::TextDisabled(
        "%s",
        Strings::getString("engineg.pipeline.help.sockets").c_str()
    );
    ImGui::PopTextWrapPos();
    if(!lastActionError_.empty()){
        ImGui::TextColored(
            ImVec4(1.0f, 0.5f, 0.5f, 1.0f),
            "%s",
            lastActionError_.c_str()
        );
    }

    if(selectedObjectId > 0){
        selectedNodeId_ = selectedObjectId;
    }else if(selectedNodeId_ > 0){
        selectedNodeId_ = 0;
    }
    if(selectedNodeId_ < 0 &&
       findPipelineTool(project, selectedNodeId_) == nullptr){
        selectedNodeId_ = 0;
    }

    if(selectedNodeId_ < 0){
        PipelineToolData* tool = findPipelineTool(project, selectedNodeId_);
        if(tool != nullptr){
            ImGui::Separator();
            ImGui::PushID(tool->id);
            bool changed = false;
            switch(tool->kind){
                case PipelineToolKind::Invert:
                case PipelineToolKind::Split:
                case PipelineToolKind::Copy:
                    ImGui::TextDisabled(
                        "%s",
                        Strings::getString(
                            "engineg.pipeline.tool.no_parameters"
                        ).c_str()
                    );
                    break;
                case PipelineToolKind::Blend:
                    changed = ImGui::SliderFloat(
                        Strings::getString(
                            "engineg.pipeline.property.factor"
                        ).c_str(),
                        &tool->factor,
                        0.0f,
                        1.0f,
                        "%.3f"
                    ) || changed;
                    break;
                case PipelineToolKind::Color:{
                    float color[4] = {
                        static_cast<float>(tool->color[0]),
                        static_cast<float>(tool->color[1]),
                        static_cast<float>(tool->color[2]),
                        static_cast<float>(tool->color[3])
                    };
                    if(ImGui::ColorEdit4(
                           Strings::getString(
                               "engineg.pipeline.property.color"
                           ).c_str(),
                           color
                       )){
                        for(std::size_t index = 0; index < 4; ++index){
                            tool->color[index] = color[index];
                        }
                        changed = true;
                    }
                    break;
                }
                case PipelineToolKind::Value:
                    changed = ImGui::InputInt(
                        Strings::getString(
                            "engineg.pipeline.property.value"
                        ).c_str(),
                        &tool->value
                    ) || changed;
                    break;
                case PipelineToolKind::Image:{
                    char buffer[512]{};
                    std::snprintf(
                        buffer,
                        sizeof(buffer),
                        "%s",
                        tool->image.c_str()
                    );
                    if(ImGui::InputTextWithHint(
                           Strings::getString(
                               "engineg.pipeline.tool.image_path"
                           ).c_str(),
                           Strings::getString(
                               "engineg.pipeline.tool.image_hint"
                           ).c_str(),
                           buffer,
                           sizeof(buffer)
                       )){
                        tool->image = buffer;
                        changed = true;
                    }
                    std::string dropped;
                    if(acceptFilePathDrop("Assets/Images/", dropped)){
                        tool->image = dropped;
                        changed = true;
                    }
                    break;
                }
            }
            ImGui::SameLine();
            if(ImGui::Button(
                   Strings::getString(
                       "engineg.pipeline.delete_node"
                   ).c_str()
               )){
                const int removedId = tool->id;
                if(removeToolNode(project, removedId)){
                    positions_.erase(removedId);
                    selectedNodeId_ = 0;
                    selectedObjectId = 0;
                    selectedPipeId_ = 0;
                    linkSourceNodeId_ = 0;
                    linkSourcePort_.clear();
                    onModified();
                    ImGui::PopID();
                    ImGui::Separator();
                    ImGui::End();
                    return;
                }
            }
            ImGui::PopID();
            ImGui::Separator();
            if(changed){
                onModified();
            }
        }
    }

    PipelineGraph graph = buildPipelineGraph(project);
    if(selectedPipeId_ > 0 && !pipeExists(project, selectedPipeId_)){
        selectedPipeId_ = 0;
    }

    int hiddenCameras = 0;
    for(const auto& entry : project.objects){
        const ObjectData& object = entry.second;
        if(object.world == World::ThreeD &&
           object.props.camera.has_value() &&
           !object.props.graphicPipeInput.has_value()){
            ++hiddenCameras;
        }
    }
    if(hiddenCameras > 0){
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(
            ImVec4(0.93f, 0.76f, 0.38f, 1.0f),
            "%s",
            Strings::format(
                "engineg.pipeline.hidden_cameras",
                hiddenCameras
            ).c_str()
        );
        ImGui::PopTextWrapPos();
        if(ImGui::Button(
               Strings::getString(
                   "engineg.pipeline.add_pipe_input_to_cameras"
               ).c_str()
           )){
            for(auto& entry : project.objects){
                ObjectData& object = entry.second;
                if(object.world == World::ThreeD &&
                   object.props.camera.has_value() &&
                   !object.props.graphicPipeInput.has_value()){
                    object.props.graphicPipeInput =
                        GraphicPipeInputPropData{};
                }
            }
            onModified();
        }
    }

    if(graph.valid()){
        ImGui::PushTextWrapPos(0.0f);
        const std::string validText = Strings::format(
            "engineg.pipeline.graph_valid",
            graph.nodes.size(),
            joinTopoOrder(graph)
        );
        ImGui::TextColored(
            ImVec4(0.48f, 0.80f, 0.56f, 1.0f),
            "%s",
            validText.c_str()
        );
        ImGui::PopTextWrapPos();
    }else{
        const std::string blockedText = Strings::format(
            "engineg.pipeline.graph_blocked",
            graph.issues.issues.size()
        );
        ImGui::TextColored(
            ImVec4(1.0f, 0.45f, 0.45f, 1.0f),
            "%s",
            blockedText.c_str()
        );
        const float issuesHeight = std::min(
            96.0f,
            ImGui::GetFrameHeightWithSpacing() * 4.0f
        );
        ImGui::BeginChild(
            "##PipelineIssues",
            ImVec2(0.0f, issuesHeight),
            ImGuiChildFlags_Borders
        );
        for(const ValidationIssue& issue : graph.issues.issues){
            ImGui::PushStyleColor(
                ImGuiCol_Text,
                ImVec4(1.0f, 0.58f, 0.58f, 1.0f)
            );
            ImGui::TextWrapped(
                "%s: %s",
                issue.location.c_str(),
                issue.message.c_str()
            );
            ImGui::PopStyleColor();
        }
        ImGui::EndChild();
    }

    std::unordered_set<int> nodeIds;
    nodeIds.reserve(graph.nodes.size());
    for(const PipelineNode& node : graph.nodes){
        nodeIds.insert(node.objectId);
    }
    for(auto it = positions_.begin(); it != positions_.end();){
        if(nodeIds.count(it->first) == 0){
            it = positions_.erase(it);
        }else{
            ++it;
        }
    }

    std::vector<NodeVisual> visuals;
    visuals.reserve(graph.nodes.size());
    for(const PipelineNode& node : graph.nodes){
        visuals.push_back(buildNodeVisual(node));
    }

    bool missingPosition = false;
    for(const PipelineNode& node : graph.nodes){
        if(positions_.count(node.objectId) == 0){
            missingPosition = true;
            break;
        }
    }
    if(autoLayoutRequested_ || missingPosition){
        applyAutoLayout(graph, visuals, positions_);
        autoLayoutRequested_ = false;
        fitRequested_ = true;
    }

    // The node visuals above use relative anchors; positions only affect hit
    // testing and drawing in the canvas child below.
    ImGui::BeginChild(
        "##PipelineCanvas",
        ImVec2(0.0f, 0.0f),
        ImGuiChildFlags_Borders,
        ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoScrollWithMouse |
            ImGuiWindowFlags_NoMove
    );
    const ImVec2 canvasSize = ImGui::GetContentRegionAvail();
    const ImVec2 canvasOrigin = ImGui::GetCursorScreenPos();
    const ImVec2 canvasMin = canvasOrigin;
    const ImVec2 canvasMax = add(canvasOrigin, canvasSize);
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->AddRectFilled(canvasMin, canvasMax, kCanvasBackground);

    if(std::fabs(canvasSize.x - lastCanvasWidth_) > 0.5f ||
       std::fabs(canvasSize.y - lastCanvasHeight_) > 0.5f){
        lastCanvasWidth_ = canvasSize.x;
        lastCanvasHeight_ = canvasSize.y;
        fitRequested_ = true;
    }

    if(fitRequested_ && !graph.nodes.empty() &&
       canvasSize.x > 20.0f && canvasSize.y > 20.0f){
        ImVec2 minimum(
            std::numeric_limits<float>::max(),
            std::numeric_limits<float>::max()
        );
        ImVec2 maximum(
            -std::numeric_limits<float>::max(),
            -std::numeric_limits<float>::max()
        );
        for(std::size_t index = 0; index < graph.nodes.size(); ++index){
            const ImVec2 position = positions_[graph.nodes[index].objectId];
            minimum.x = std::min(minimum.x, position.x);
            minimum.y = std::min(minimum.y, position.y);
            maximum.x = std::max(
                maximum.x,
                position.x + kNodeWidth
            );
            maximum.y = std::max(
                maximum.y,
                position.y + visuals[index].totalHeight
            );
        }
        const ImVec2 span = sub(maximum, minimum);
        const float margin = 28.0f;
        const float availableWidth = std::max(canvasSize.x - margin * 2.0f, 10.0f);
        const float availableHeight = std::max(canvasSize.y - margin * 2.0f, 10.0f);
        const float scale = std::min(
            availableWidth / std::max(span.x, 1.0f),
            availableHeight / std::max(span.y, 1.0f)
        );
        zoom_ = std::clamp(scale, 0.30f, 1.25f);
        panX_ = (canvasSize.x - span.x * zoom_) * 0.5f - minimum.x * zoom_;
        panY_ = (canvasSize.y - span.y * zoom_) * 0.5f - minimum.y * zoom_;
        fitRequested_ = false;
    }

    ImGui::InvisibleButton(
        "##PipelineCanvasInput",
        canvasSize,
        ImGuiButtonFlags_MouseButtonLeft |
            ImGuiButtonFlags_MouseButtonRight |
            ImGuiButtonFlags_MouseButtonMiddle
    );
    const bool canvasHovered = ImGui::IsItemHovered();
    const bool canvasActive = ImGui::IsItemActive();
    const ImGuiIO& io = ImGui::GetIO();

    const auto toScreen = [&](ImVec2 graphPosition){
        return ImVec2(
            canvasOrigin.x + panX_ + graphPosition.x * zoom_,
            canvasOrigin.y + panY_ + graphPosition.y * zoom_
        );
    };
    const auto toGraph = [&](ImVec2 screenPosition){
        return ImVec2(
            (screenPosition.x - canvasOrigin.x - panX_) / zoom_,
            (screenPosition.y - canvasOrigin.y - panY_) / zoom_
        );
    };

    // Background grid.
    drawList->PushClipRect(canvasMin, canvasMax, true);
    const float gridStep = 48.0f * zoom_;
    if(gridStep > 10.0f){
        const float startX = std::fmod(panX_, gridStep);
        const float startY = std::fmod(panY_, gridStep);
        for(float x = startX; x < canvasSize.x; x += gridStep){
            drawList->AddLine(
                ImVec2(canvasOrigin.x + x, canvasOrigin.y),
                ImVec2(canvasOrigin.x + x, canvasOrigin.y + canvasSize.y),
                kGridColor
            );
        }
        for(float y = startY; y < canvasSize.y; y += gridStep){
            drawList->AddLine(
                ImVec2(canvasOrigin.x, canvasOrigin.y + y),
                ImVec2(canvasOrigin.x + canvasSize.x, canvasOrigin.y + y),
                kGridColor
            );
        }
    }
    drawList->PopClipRect();

    if(graph.nodes.empty()){
        const std::string message = Strings::getString(
            "engineg.pipeline.empty_graph"
        );
        const float fontSize = 14.0f;
        const ImVec2 size = ImGui::GetFont()->CalcTextSizeA(
            fontSize,
            std::numeric_limits<float>::max(),
            0.0f,
            message.c_str()
        );
        drawText(
            drawList,
            ImVec2(
                canvasOrigin.x + (canvasSize.x - size.x) * 0.5f,
                canvasOrigin.y + canvasSize.y * 0.45f
            ),
            kTextDim,
            message,
            fontSize
        );
    }

    const auto findNodeVisual = [&](int objectId) -> NodeVisual*{
        for(NodeVisual& visual : visuals){
            if(visual.node->objectId == objectId){
                return &visual;
            }
        }
        return nullptr;
    };

    const auto nodeScreenRect = [&](const NodeVisual& visual,
                                    ImVec2& minimum,
                                    ImVec2& maximum){
        minimum = toScreen(positions_[visual.node->objectId]);
        maximum = ImVec2(
            minimum.x + kNodeWidth * zoom_,
            minimum.y + visual.totalHeight * zoom_
        );
    };

    const auto findPortAt = [&](ImVec2 mouse) -> const PortAnchor*{
        const PortAnchor* best = nullptr;
        float bestDistance = kPortHitRadius * std::max(zoom_, 0.6f);
        for(const NodeVisual& visual : visuals){
            const ImVec2 origin = toScreen(positions_[visual.node->objectId]);
            for(const PortAnchor& anchor : visual.anchors){
                const ImVec2 position = add(
                    origin,
                    mul(anchor.position, zoom_)
                );
                const float distance = std::sqrt(
                    (mouse.x - position.x) * (mouse.x - position.x) +
                    (mouse.y - position.y) * (mouse.y - position.y)
                );
                if(distance <= bestDistance){
                    bestDistance = distance;
                    best = &anchor;
                }
            }
        }
        return best;
    };

    const auto findPortOwner = [&](const PortAnchor* anchor) -> int{
        if(anchor == nullptr){
            return 0;
        }
        for(const NodeVisual& visual : visuals){
            for(const PortAnchor& candidate : visual.anchors){
                if(&candidate == anchor){
                    return visual.node->objectId;
                }
            }
        }
        return 0;
    };

    std::vector<LinkVisual> linkVisuals = buildLinkVisuals(
        graph,
        visuals,
        positions_,
        canvasOrigin,
        zoom_,
        panX_,
        panY_
    );

    const auto findLinkAt = [&](ImVec2 mouse) -> const LinkVisual*{
        const LinkVisual* best = nullptr;
        float bestDistance = std::max(7.0f, 8.0f * zoom_);
        for(const LinkVisual& link : linkVisuals){
            const float distance = cubicDistance(link, mouse);
            if(distance <= bestDistance){
                bestDistance = distance;
                best = &link;
            }
        }
        return best;
    };

    const auto disconnectSelected = [&](){
        if(selectedPipeId_ > 0 &&
           disconnectPipeById(project, selectedPipeId_)){
            selectedPipeId_ = 0;
            linkSourceNodeId_ = 0;
            linkSourcePort_.clear();
            onModified();
        }
    };

    // Pan and zoom use the invisible canvas item.
    if(ImGui::IsMouseDragging(ImGuiMouseButton_Middle) &&
       (canvasHovered || canvasActive)){
        panX_ += io.MouseDelta.x;
        panY_ += io.MouseDelta.y;
    }
    if(canvasHovered && io.MouseWheel != 0.0f){
        const ImVec2 mouse = io.MousePos;
        const ImVec2 before = ImVec2(
            (mouse.x - canvasOrigin.x - panX_) / zoom_,
            (mouse.y - canvasOrigin.y - panY_) / zoom_
        );
        zoom_ = std::clamp(
            zoom_ * (io.MouseWheel > 0.0f ? 1.12f : 0.89f),
            0.30f,
            1.60f
        );
        panX_ = mouse.x - canvasOrigin.x - before.x * zoom_;
        panY_ = mouse.y - canvasOrigin.y - before.y * zoom_;
    }

    if(ImGui::IsMouseClicked(ImGuiMouseButton_Left) && canvasHovered){
        const PortAnchor* port = findPortAt(io.MousePos);
        if(port != nullptr){
            selectedPipeId_ = 0;
            linkSourceNodeId_ = findPortOwner(port);
            linkSourcePort_ = port->portId;
            linkSourceIsInput_ = port->input;
            linkSourceKind_ = port->kind;
            lastActionError_.clear();
            selectedNodeId_ = linkSourceNodeId_;
            selectedObjectId = linkSourceNodeId_ > 0
                ? linkSourceNodeId_
                : 0;
        }else{
            const NodeVisual* hitNode = nullptr;
            ImVec2 hitMinimum;
            ImVec2 hitMaximum;
            for(auto it = visuals.rbegin(); it != visuals.rend(); ++it){
                nodeScreenRect(*it, hitMinimum, hitMaximum);
                if(pointInRect(io.MousePos, hitMinimum, hitMaximum)){
                    hitNode = &*it;
                    break;
                }
            }
            if(hitNode != nullptr){
                selectedNodeId_ = hitNode->node->objectId;
                selectedObjectId = hitNode->node->objectId > 0
                    ? hitNode->node->objectId
                    : 0;
                selectedPipeId_ = 0;
                draggingNodeId_ = hitNode->node->objectId;
                const ImVec2 graphMouse = toGraph(io.MousePos);
                dragGraphOffset_ = sub(
                    graphMouse,
                    positions_[draggingNodeId_]
                );
            }else{
                const LinkVisual* hitLink = findLinkAt(io.MousePos);
                if(hitLink != nullptr){
                    selectedPipeId_ = hitLink->link->pipeId;
                }else{
                    selectedNodeId_ = 0;
                    selectedObjectId = 0;
                    selectedPipeId_ = 0;
                }
            }
        }
    }

    bool openContextMenu = false;
    if(ImGui::IsMouseClicked(ImGuiMouseButton_Right) && canvasHovered){
        bool overNode = false;
        ImVec2 nodeMinimum;
        ImVec2 nodeMaximum;
        for(const NodeVisual& visual : visuals){
            nodeScreenRect(visual, nodeMinimum, nodeMaximum);
            if(pointInRect(io.MousePos, nodeMinimum, nodeMaximum)){
                overNode = true;
                break;
            }
        }
        const LinkVisual* hitLink = overNode
            ? nullptr
            : findLinkAt(io.MousePos);
        if(hitLink != nullptr &&
           disconnectPipeById(project, hitLink->link->pipeId)){
            if(selectedPipeId_ == hitLink->link->pipeId){
                selectedPipeId_ = 0;
            }
            lastActionError_.clear();
            onModified();
        }else{
            openContextMenu = true;
        }
    }
    if(openContextMenu){
        contextGraphPosition_ = toGraph(io.MousePos);
        ImGui::OpenPopup("##PipelineContext");
    }
    if(ImGui::BeginPopup("##PipelineContext")){
        const auto addToolNode = [&](PipelineToolKind kind){
            PipelineToolData tool;
            tool.id = allocateToolNodeId(project);
            tool.kind = kind;
            project.engine.pipelineTools.push_back(tool);
            positions_[tool.id] = ImVec2(
                contextGraphPosition_.x - kNodeWidth * 0.5f,
                contextGraphPosition_.y - 40.0f
            );
            selectedNodeId_ = tool.id;
            selectedObjectId = 0;
            selectedPipeId_ = 0;
            lastActionError_.clear();
            onModified();
        };
        if(ImGui::BeginMenu(
               Strings::getString(
                   "engineg.pipeline.context.add_tool"
               ).c_str()
           )){
            if(ImGui::MenuItem(
                   Strings::getString(
                       "engineg.pipeline.name.invert"
                   ).c_str()
               )){
                addToolNode(PipelineToolKind::Invert);
            }
            if(ImGui::MenuItem(
                   Strings::getString(
                       "engineg.pipeline.name.blend"
                   ).c_str()
               )){
                addToolNode(PipelineToolKind::Blend);
            }
            if(ImGui::MenuItem(
                   Strings::getString(
                       "engineg.pipeline.name.split"
                   ).c_str()
               )){
                addToolNode(PipelineToolKind::Split);
            }
            if(ImGui::MenuItem(
                   Strings::getString(
                       "engineg.pipeline.name.copy"
                   ).c_str()
               )){
                addToolNode(PipelineToolKind::Copy);
            }
            ImGui::EndMenu();
        }
        if(ImGui::BeginMenu(
               Strings::getString(
                   "engineg.pipeline.context.add_fixed_input"
               ).c_str()
           )){
            if(ImGui::MenuItem(
                   Strings::getString(
                       "engineg.pipeline.name.color"
                   ).c_str()
               )){
                addToolNode(PipelineToolKind::Color);
            }
            if(ImGui::MenuItem(
                   Strings::getString(
                       "engineg.pipeline.name.value"
                   ).c_str()
               )){
                addToolNode(PipelineToolKind::Value);
            }
            if(ImGui::MenuItem(
                   Strings::getString(
                       "engineg.pipeline.name.image"
                   ).c_str()
               )){
                addToolNode(PipelineToolKind::Image);
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if(ImGui::MenuItem(
               Strings::getString("engineg.pipeline.auto_layout").c_str()
           )){
            autoLayoutRequested_ = true;
        }
        if(ImGui::MenuItem(
               Strings::getString("engineg.pipeline.fit").c_str()
           )){
            fitRequested_ = true;
        }
        if(ImGui::MenuItem(
               Strings::getString(
                   "engineg.pipeline.context.cut_selected"
               ).c_str(),
               nullptr,
               false,
               selectedPipeId_ > 0
           )){
            disconnectSelected();
        }
        ImGui::EndPopup();
    }

    if(ImGui::IsMouseReleased(ImGuiMouseButton_Left) &&
       linkSourceNodeId_ != 0){
        const PortAnchor* target = findPortAt(io.MousePos);
        const int targetNodeId = findPortOwner(target);
        if(target != nullptr && targetNodeId != 0 &&
           targetNodeId != linkSourceNodeId_ &&
           target->input != linkSourceIsInput_){
            if(target->kind != linkSourceKind_){
                lastActionError_ = Strings::getString(
                    "engineg.pipeline.error.type_mismatch"
                );
            }else{
                const int outputNodeId = linkSourceIsInput_
                    ? targetNodeId
                    : linkSourceNodeId_;
                const int inputNodeId = linkSourceIsInput_
                    ? linkSourceNodeId_
                    : targetNodeId;
                const std::string outputPort = linkSourceIsInput_
                    ? target->portId
                    : linkSourcePort_;
                const std::string inputPort = linkSourceIsInput_
                    ? linkSourcePort_
                    : target->portId;
                if(connectPorts(
                       project,
                       outputNodeId,
                       outputPort,
                       inputNodeId,
                       inputPort,
                       linkSourceKind_
                   )){
                    lastActionError_.clear();
                    selectedPipeId_ = 0;
                    onModified();
                }else{
                    lastActionError_ = Strings::getString(
                        "engineg.pipeline.error.cannot_connect"
                    );
                }
            }
        }
        linkSourceNodeId_ = 0;
        linkSourcePort_.clear();
        linkSourceIsInput_ = false;
        linkSourceKind_ = PipelinePortKind::Image;
    }

    if(draggingNodeId_ != 0){
        if(ImGui::IsMouseDown(ImGuiMouseButton_Left)){
            const ImVec2 graphMouse = toGraph(io.MousePos);
            positions_[draggingNodeId_] = sub(graphMouse, dragGraphOffset_);
        }
        if(ImGui::IsMouseReleased(ImGuiMouseButton_Left)){
            draggingNodeId_ = 0;
        }
    }

    if(selectedPipeId_ > 0 &&
       ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
       !io.WantTextInput &&
       (ImGui::IsKeyPressed(ImGuiKey_Delete, false) ||
        ImGui::IsKeyPressed(ImGuiKey_Backspace, false))){
        disconnectSelected();
    }

    // Recompute links after node dragging so links stay attached.
    linkVisuals = buildLinkVisuals(
        graph,
        visuals,
        positions_,
        canvasOrigin,
        zoom_,
        panX_,
        panY_
    );

    // All pipes use the same solid line and socket notation; the selected pipe
    // is highlighted.
    const auto linkColor = [&](const PipelineLink& link){
        if(selectedPipeId_ == link.pipeId){
            return IM_COL32(180, 225, 255, 255);
        }
        (void)link;
        return kPipeColor;
    };

    // Draw links before nodes.
    for(const LinkVisual& visual : linkVisuals){
        const PipelineLink& link = *visual.link;
        const ImU32 color = linkColor(link);
        const float thickness = selectedPipeId_ == link.pipeId
            ? 2.4f
            : 1.7f;
        drawList->PushClipRect(canvasMin, canvasMax, true);
        drawList->AddBezierCubic(
            visual.p0,
            visual.p1,
            visual.p2,
            visual.p3,
            color,
            thickness
        );

        const ImVec2 tip = cubicPoint(visual, 0.985f);
        const ImVec2 beforeTip = cubicPoint(visual, 0.935f);
        ImVec2 direction = sub(tip, beforeTip);
        const float length = std::sqrt(
            direction.x * direction.x + direction.y * direction.y
        );
        if(length > 1.0e-4f){
            direction.x /= length;
            direction.y /= length;
            const ImVec2 normal(-direction.y, direction.x);
            const float size = (selectedPipeId_ == link.pipeId ? 8.0f : 6.0f) *
                std::max(zoom_, 0.65f);
            const ImVec2 base(
                tip.x - direction.x * size,
                tip.y - direction.y * size
            );
            drawList->AddTriangleFilled(
                tip,
                ImVec2(base.x + normal.x * size * 0.55f,
                       base.y + normal.y * size * 0.55f),
                ImVec2(base.x - normal.x * size * 0.55f,
                       base.y - normal.y * size * 0.55f),
                color
            );
        }

        const std::string label = linkLabel(link);
        const float fontSize = 10.5f * std::max(zoom_, 0.7f);
        const ImVec2 labelSize = ImGui::GetFont()->CalcTextSizeA(
            fontSize,
            std::numeric_limits<float>::max(),
            0.0f,
            label.c_str()
        );
        const ImVec2 middle = cubicPoint(visual, 0.5f);
        const ImVec2 labelMin(
            middle.x - labelSize.x * 0.5f - 3.0f,
            middle.y - labelSize.y - 6.0f
        );
        drawList->AddRectFilled(
            labelMin,
            ImVec2(labelMin.x + labelSize.x + 6.0f,
                   labelMin.y + labelSize.y + 2.0f),
            IM_COL32(24, 27, 32, 210),
            3.0f
        );
        drawText(
            drawList,
            ImVec2(labelMin.x + 3.0f, labelMin.y),
            color,
            label,
            fontSize
        );
        drawList->PopClipRect();
    }

    if(linkSourceNodeId_ != 0){
        NodeVisual* source = findNodeVisual(linkSourceNodeId_);
        if(source != nullptr){
            for(const PortAnchor& anchor : source->anchors){
                if(anchor.portId != linkSourcePort_ ||
                   anchor.input != linkSourceIsInput_){
                    continue;
                }
                const ImVec2 from = toScreen(add(
                    positions_[source->node->objectId],
                    anchor.position
                ));
                LinkVisual preview;
                preview.p0 = from;
                preview.p3 = io.MousePos;
                makeLinkCurve(from, io.MousePos, zoom_, 82.0f, preview);
                drawList->PushClipRect(canvasMin, canvasMax, true);
                drawList->AddBezierCubic(
                    preview.p0,
                    preview.p1,
                    preview.p2,
                    preview.p3,
                    kPipeColor,
                    2.0f
                );
                drawList->PopClipRect();
                break;
            }
        }
    }

    const bool graphHasCycle = graph.topoOrder.size() != graph.nodes.size();
    const std::unordered_set<int> topoNodes(
        graph.topoOrder.begin(),
        graph.topoOrder.end()
    );

    for(const NodeVisual& visual : visuals){
        const PipelineNode& node = *visual.node;
        const ImVec2 nodePosition = positions_[node.objectId];
        const ImVec2 minimum = toScreen(nodePosition);
        const ImVec2 maximum(
            minimum.x + kNodeWidth * zoom_,
            minimum.y + visual.totalHeight * zoom_
        );
        const ImVec2 propertyMaximum(
            maximum.x,
            minimum.y + visual.propertyBoxHeight * zoom_
        );
        const ImVec2 dynamicMinimum(
            minimum.x,
            minimum.y + (visual.propertyBoxHeight + kBoxGap) * zoom_
        );
        const ImVec2 dynamicMaximum = maximum;
        const bool selected = selectedNodeId_ == node.objectId;
        const bool cycleError = graphHasCycle &&
            topoNodes.count(node.objectId) == 0;
        const bool error = visual.missingRequiredInput || cycleError;
        const float corner = 8.0f * std::max(zoom_, 0.65f);
        const ImU32 headerColor =
            node.category == PipelineNodeCategory::Tool
                ? kHeaderTool
                : node.category == PipelineNodeCategory::Source
                    ? kHeaderSource
                    : node.world == World::ThreeD
                        ? kHeader3D
                        : kHeader2D;
        const ImU32 borderColor = error
            ? kNodeBorderError
            : (selected ? kNodeBorderSelected : kNodeBorder);

        // Two separate rounded boxes: properties on top, dynamic I/O below.
        drawList->AddRectFilled(
            ImVec2(minimum.x + 3.0f, minimum.y + 4.0f),
            ImVec2(propertyMaximum.x + 3.0f, propertyMaximum.y + 4.0f),
            IM_COL32(0, 0, 0, 90),
            corner
        );
        drawList->AddRectFilled(
            ImVec2(dynamicMinimum.x + 3.0f, dynamicMinimum.y + 4.0f),
            ImVec2(dynamicMaximum.x + 3.0f, dynamicMaximum.y + 4.0f),
            IM_COL32(0, 0, 0, 90),
            corner
        );
        drawList->AddRectFilled(
            minimum,
            propertyMaximum,
            kPropertyBoxFill,
            corner
        );
        drawList->AddRectFilled(
            dynamicMinimum,
            dynamicMaximum,
            kDynamicBoxFill,
            corner
        );
        drawList->AddRectFilled(
            minimum,
            ImVec2(maximum.x, minimum.y + kHeaderHeight * zoom_),
            headerColor,
            corner,
            ImDrawFlags_RoundCornersTop
        );
        drawList->AddRect(
            minimum,
            propertyMaximum,
            borderColor,
            corner,
            0,
            (selected || error) ? 2.0f : 1.0f
        );
        drawList->AddRect(
            dynamicMinimum,
            dynamicMaximum,
            borderColor,
            corner,
            0,
            (selected || error) ? 2.0f : 1.0f
        );

        const float titleSize = 15.0f * zoom_;
        const float classSize = 10.5f * zoom_;
        const float rowLabelSize = 12.0f * zoom_;
        const float rowValueSize = 11.0f * zoom_;
        const float sectionSize = 10.0f * zoom_;

        drawList->PushClipRect(minimum, propertyMaximum, true);
        drawText(
            drawList,
            ImVec2(minimum.x + 10.0f * zoom_, minimum.y + 6.0f * zoom_),
            kText,
            node.name,
            titleSize
        );
        const std::string classLine =
            node.category == PipelineNodeCategory::Object
                ? node.className + "  (" + (
                    node.world == World::ThreeD
                        ? Strings::getString("engineg.common.world_3d")
                        : Strings::getString("engineg.common.world_2d")
                  ) + ")"
                : node.className;
        const float classWidth = textWidth(classLine.c_str(), classSize);
        drawText(
            drawList,
            ImVec2(
                maximum.x - classWidth - 10.0f * zoom_,
                minimum.y + 25.0f * zoom_
            ),
            kTextDim,
            classLine,
            classSize
        );

        const auto drawRows = [&](const std::vector<NodeRow>& rows, float startY){
            float rowY = startY;
            for(const NodeRow& row : rows){
                const float rowHeight = row.height * zoom_;
                const float centerY = rowY + rowHeight * 0.5f;
                if(row.kind == RowKind::Section){
                    const ImU32 color = row.dynamicSection
                        ? kSectionDynamic
                        : kSectionProperty;
                    const ImVec2 labelMeasure = ImGui::GetFont()->CalcTextSizeA(
                        sectionSize,
                        std::numeric_limits<float>::max(),
                        0.0f,
                        row.label.c_str()
                    );
                    drawText(
                        drawList,
                        ImVec2(
                            minimum.x + 10.0f * zoom_,
                            centerY - labelMeasure.y * 0.5f
                        ),
                        color,
                        row.label,
                        sectionSize
                    );
                    drawList->AddLine(
                        ImVec2(
                            minimum.x + 10.0f * zoom_,
                            rowY + rowHeight - 1.0f
                        ),
                        ImVec2(
                            maximum.x - 10.0f * zoom_,
                            rowY + rowHeight - 1.0f
                        ),
                        IM_COL32(60, 67, 78, 255)
                    );
                }else if(row.kind == RowKind::Property){
                    const ImVec2 labelMeasure = ImGui::GetFont()->CalcTextSizeA(
                        rowLabelSize,
                        std::numeric_limits<float>::max(),
                        0.0f,
                        row.label.c_str()
                    );
                    drawText(
                        drawList,
                        ImVec2(
                            minimum.x + 10.0f * zoom_,
                            centerY - labelMeasure.y * 0.5f
                        ),
                        kTextDim,
                        row.label,
                        rowLabelSize
                    );
                    const ImVec2 valueMeasure = ImGui::GetFont()->CalcTextSizeA(
                        rowValueSize,
                        std::numeric_limits<float>::max(),
                        0.0f,
                        row.value.c_str()
                    );
                    drawText(
                        drawList,
                        ImVec2(
                            maximum.x - valueMeasure.x - 10.0f * zoom_,
                            centerY - valueMeasure.y * 0.5f
                        ),
                        kTextValue,
                        row.value,
                        rowValueSize
                    );
                }else{
                    const std::string label =
                        row.label + " (" + row.typeName + ")";
                    const ImVec2 labelMeasure = ImGui::GetFont()->CalcTextSizeA(
                        rowLabelSize,
                        std::numeric_limits<float>::max(),
                        0.0f,
                        label.c_str()
                    );
                    const ImVec2 valueMeasure = ImGui::GetFont()->CalcTextSizeA(
                        rowValueSize,
                        std::numeric_limits<float>::max(),
                        0.0f,
                        row.value.c_str()
                    );
                    const ImU32 valueColor = row.required && !row.connected
                        ? kErrorColor
                        : kTextValue;
                    if(row.input){
                        drawText(
                            drawList,
                            ImVec2(
                                minimum.x + 20.0f * zoom_,
                                centerY - labelMeasure.y * 0.5f
                            ),
                            kText,
                            label,
                            rowLabelSize
                        );
                        drawText(
                            drawList,
                            ImVec2(
                                maximum.x - valueMeasure.x - 10.0f * zoom_,
                                centerY - valueMeasure.y * 0.5f
                            ),
                            valueColor,
                            row.value,
                            rowValueSize
                        );
                    }else{
                        drawText(
                            drawList,
                            ImVec2(
                                maximum.x - labelMeasure.x - 20.0f * zoom_,
                                centerY - labelMeasure.y * 0.5f
                            ),
                            kText,
                            label,
                            rowLabelSize
                        );
                        drawText(
                            drawList,
                            ImVec2(
                                minimum.x + 10.0f * zoom_,
                                centerY - valueMeasure.y * 0.5f
                            ),
                            valueColor,
                            row.value,
                            rowValueSize
                        );
                    }
                }
                rowY += rowHeight;
            }
        };

        drawRows(visual.propertyRows, minimum.y + kHeaderHeight * zoom_);
        drawList->PopClipRect();

        drawList->PushClipRect(dynamicMinimum, dynamicMaximum, true);
        drawRows(visual.dynamicRows, dynamicMinimum.y);
        drawList->PopClipRect();

        for(const PortAnchor& anchor : visual.anchors){
            const ImVec2 position = toScreen(add(nodePosition, anchor.position));
            const bool missing = anchor.required && !anchor.connected;
            const ImU32 color = missing ? kErrorColor : kPipeColor;
            const float radius = std::max(3.5f, 5.0f * zoom_);
            drawList->AddCircleFilled(position, radius, color);
            drawList->AddCircle(
                position,
                radius,
                IM_COL32(20, 23, 28, 255),
                16,
                1.2f
            );
        }
    }
    if(canvasHovered &&
       linkSourceNodeId_ == 0 &&
       draggingNodeId_ == 0){
        const PortAnchor* hoveredPort = findPortAt(io.MousePos);
        if(hoveredPort != nullptr){
            if(hoveredPort->dynamic){
                const std::string tooltip = Strings::format(
                    "engineg.pipeline.tooltip.dynamic",
                    hoveredPort->input
                        ? Strings::getString(
                              "engineg.pipeline.tooltip.image_input"
                          )
                        : Strings::getString(
                              "engineg.pipeline.tooltip.image_output"
                          ),
                    hoveredPort->input
                        ? Strings::getString(
                              "engineg.pipeline.tooltip.drag_to_output"
                          )
                        : Strings::getString(
                              "engineg.pipeline.tooltip.drag_to_input"
                          )
                );
                ImGui::SetTooltip(
                    "%s",
                    tooltip.c_str()
                );
            }else{
                std::string propertyName;
                if(hoveredPort->portId == "targetWidth"){
                    propertyName = Strings::getString(
                        "engineg.pipeline.property.target_width"
                    );
                }else if(hoveredPort->portId == "targetHeight"){
                    propertyName = Strings::getString(
                        "engineg.pipeline.property.target_height"
                    );
                }else if(hoveredPort->portId == "actualWidth"){
                    propertyName = Strings::getString(
                        "engineg.pipeline.property.actual_width"
                    );
                }else if(hoveredPort->portId == "actualHeight"){
                    propertyName = Strings::getString(
                        "engineg.pipeline.property.actual_height"
                    );
                }else{
                    propertyName = Strings::getString(
                        "engineg.pipeline.property.value"
                    );
                }
                const std::string tooltip = Strings::format(
                    "engineg.pipeline.tooltip.integer",
                    propertyName,
                    hoveredPort->input
                        ? Strings::getString(
                              "engineg.pipeline.tooltip.input"
                          )
                        : Strings::getString(
                              "engineg.pipeline.tooltip.property_output"
                          ),
                    hoveredPort->input
                        ? Strings::getString(
                              "engineg.pipeline.tooltip.connect_property"
                          )
                        : Strings::getString(
                              "engineg.pipeline.tooltip.connect_camera"
                          )
                );
                ImGui::SetTooltip(
                    "%s",
                    tooltip.c_str()
                );
            }
        }
    }

    ImGui::EndChild();
    ImGui::End();
}

} // namespace editor
