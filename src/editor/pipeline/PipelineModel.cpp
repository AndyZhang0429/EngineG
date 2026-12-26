#include "editor/pipeline/PipelineModel.hpp"
#include "editor/Strings.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace editor {

namespace {

std::string objectLocation(int objectId){
    return "Objects/" + std::to_string(objectId) + ".json";
}

std::string nodeLocation(int nodeId){
    return nodeId < 0 ? "Objects/engine.json" : objectLocation(nodeId);
}

std::string toolLabel(PipelineToolKind kind){
    switch(kind){
        case PipelineToolKind::Invert:
            return Strings::getString("engineg.pipeline.name.invert");
        case PipelineToolKind::Blend:
            return Strings::getString("engineg.pipeline.name.blend");
        case PipelineToolKind::Split:
            return Strings::getString("engineg.pipeline.name.split");
        case PipelineToolKind::Copy:
            return Strings::getString("engineg.pipeline.name.copy");
        case PipelineToolKind::Color:
            return Strings::getString("engineg.pipeline.name.color");
        case PipelineToolKind::Value:
            return Strings::getString("engineg.pipeline.name.value");
        case PipelineToolKind::Image:
            return Strings::getString("engineg.pipeline.name.image");
    }
    return Strings::getString("engineg.pipeline.name.tool");
}

std::string formatNumber(double value){
    char buffer[64]{};
    std::snprintf(buffer, sizeof(buffer), "%.3f", value);
    return buffer;
}

PipelinePort* findPort(
    std::vector<PipelinePort>& ports,
    const std::string& id
){
    for(PipelinePort& port : ports){
        if(port.id == id){
            return &port;
        }
    }
    return nullptr;
}

std::string joinObjectIds(
    const std::vector<int>& ids,
    const Project& project
){
    std::string joined;
    for(std::size_t index = 0; index < ids.size(); ++index){
        if(index != 0){
            joined += ", ";
        }
        const ObjectData* object = project.findObject(ids[index]);
        if(object != nullptr && !object->name.empty()){
            joined += object->name;
            joined += " (" + std::to_string(ids[index]) + ")";
        }else if(ids[index] < 0){
            bool found = false;
            for(const PipelineToolData& tool : project.engine.pipelineTools){
                if(tool.id == ids[index]){
                    joined += toolLabel(tool.kind);
                    joined += " (" + std::to_string(ids[index]) + ")";
                    found = true;
                    break;
                }
            }
            if(!found){
                joined += std::to_string(ids[index]);
            }
        }else{
            joined += std::to_string(ids[index]);
        }
    }
    return joined;
}

PipelinePort makePort(
    const std::string& id,
    const std::string& label,
    PipelinePortKind kind,
    bool dynamic,
    bool required = false
){
    PipelinePort port;
    port.id = id;
    port.label = label;
    port.kind = kind;
    port.dynamic = dynamic;
    port.required = required;
    return port;
}

void addLink(
    PipelineGraph& graph,
    PipelineLink link
){
    PipelineNode* source = nullptr;
    PipelineNode* target = nullptr;
    for(PipelineNode& node : graph.nodes){
        if(node.objectId == link.fromObjectId){
            source = &node;
        }
        if(node.objectId == link.toObjectId){
            target = &node;
        }
    }

    if(source == nullptr || target == nullptr){
        graph.issues.addError(
            "Objects/engine.json",
            Strings::getString("engineg.pipeline.issue.non_pipeline_node")
        );
        return;
    }

    PipelinePort* output = findPort(source->outputs, link.fromPort);
    PipelinePort* input = findPort(target->inputs, link.toPort);
    if(output == nullptr || input == nullptr){
        graph.issues.addError(
            nodeLocation(target->objectId),
            Strings::getString("engineg.pipeline.issue.unknown_port")
        );
        return;
    }

    if(output->kind != link.kind || input->kind != link.kind ||
       output->dynamic != link.dynamic || input->dynamic != link.dynamic){
        graph.issues.addError(
            nodeLocation(target->objectId),
            Strings::format(
                "engineg.pipeline.issue.port_type_mismatch",
                input->label
            )
        );
        return;
    }

    if(output->connected){
        graph.issues.addError(
            nodeLocation(source->objectId),
            Strings::format(
                "engineg.pipeline.issue.output_connected_twice",
                output->label
            )
        );
        return;
    }
    if(input->connected){
        graph.issues.addError(
            nodeLocation(target->objectId),
            Strings::format(
                "engineg.pipeline.issue.input_connected_twice",
                input->label
            )
        );
        return;
    }

    output->connected = true;
    input->connected = true;
    if(link.dynamic){
        graph.dynamicLinks.push_back(std::move(link));
    }else{
        graph.propertyLinks.push_back(std::move(link));
    }
}

} // namespace

PipelineGraph buildPipelineGraph(
    const Project& project,
    PipelineViewportReference reference
){
    PipelineGraph graph;

    EngineWindowData window;
    WindowData windowMirror;
    resolveProjectWindow(project.data, window, windowMirror);
    const int referenceWidth = reference.width > 0
        ? reference.width
        : window.width;
    const int referenceHeight = reference.height > 0
        ? reference.height
        : window.height;

    std::unordered_map<int, std::vector<int>> cameraRefs;
    std::unordered_map<int, std::vector<int>> canvasRefs;

    for(const auto& entry : project.objects){
        const int id = entry.first;
        const ObjectData& object = entry.second;

        if(object.world == World::ThreeD &&
           object.props.graphicPipeInput.has_value()){
            PipelineNode node;
            node.objectId = id;
            node.name = object.name;
            node.className = object.className;
            node.world = object.world;
            node.inputs.push_back(makePort(
                "targetWidth",
                Strings::getString("engineg.pipeline.property.target_width"),
                PipelinePortKind::Integer,
                false,
                true
            ));
            node.inputs.push_back(makePort(
                "targetHeight",
                Strings::getString("engineg.pipeline.property.target_height"),
                PipelinePortKind::Integer,
                false,
                true
            ));
            node.outputs.push_back(makePort(
                "image",
                Strings::getString("engineg.pipeline.name.image"),
                PipelinePortKind::Image,
                true
            ));

            if(object.props.camera.has_value()){
                const CameraPropData& camera = *object.props.camera;
                node.properties.push_back({
                    Strings::getString("engineg.pipeline.property.fov"),
                    formatNumber(camera.fov) + " rad"
                });
                node.properties.push_back({
                    Strings::getString("engineg.pipeline.property.near"),
                    formatNumber(camera.nearPlane)
                });
                node.properties.push_back({
                    Strings::getString("engineg.pipeline.property.far"),
                    formatNumber(camera.farPlane)
                });
                node.properties.push_back({
                    Strings::getString("engineg.pipeline.property.ray_tracing"),
                    camera.rayTracing
                        ? Strings::getString("engineg.pipeline.value.on")
                        : Strings::getString("engineg.pipeline.value.off")
                });
                node.properties.push_back({
                    Strings::getString(
                        "engineg.pipeline.property.supersampling"
                    ),
                    std::to_string(camera.rayTracingSupersampling) + "x"
                });
                node.properties.push_back({
                    Strings::getString("engineg.pipeline.property.rt_shader"),
                    camera.raytracingShader.empty()
                        ? Strings::getString(
                              "engineg.pipeline.value.builtin_rt"
                          )
                        : camera.raytracingShader
                });
            }else{
                node.properties.push_back({
                    Strings::getString("engineg.pipeline.property.camera"),
                    Strings::getString(
                        "engineg.pipeline.value.missing_camera_prop"
                    )
                });
            }
            const int pipeId = object.props.graphicPipeInput->pipe;
            node.properties.push_back({
                Strings::getString("engineg.pipeline.property.pipe"),
                pipeId > 0
                    ? std::to_string(pipeId)
                    : Strings::getString("engineg.pipeline.value.unbound")
            });
            graph.nodes.push_back(std::move(node));
            if(pipeId > 0){
                cameraRefs[pipeId].push_back(id);
            }
        }

        if(object.world == World::TwoD && object.props.canvas.has_value()){
            PipelineNode node;
            node.objectId = id;
            node.name = object.name;
            node.className = object.className;
            node.world = object.world;
            node.inputs.push_back(makePort(
                "image",
                Strings::getString("engineg.pipeline.name.image"),
                PipelinePortKind::Image,
                true,
                true
            ));
            PipelinePort actualWidth = makePort(
                "actualWidth",
                Strings::getString("engineg.pipeline.property.actual_width"),
                PipelinePortKind::Integer,
                false
            );
            PipelinePort actualHeight = makePort(
                "actualHeight",
                Strings::getString("engineg.pipeline.property.actual_height"),
                PipelinePortKind::Integer,
                false
            );
            if(object.transform2D.has_value()){
                const Transform2DData& transform = *object.transform2D;
                node.canvasPixelWidth = static_cast<int>(std::lround(
                    transform.width * referenceWidth
                ));
                node.canvasPixelHeight = static_cast<int>(std::lround(
                    transform.height * referenceHeight
                ));
                actualWidth.value = std::to_string(node.canvasPixelWidth) + " px";
                actualHeight.value = std::to_string(node.canvasPixelHeight) + " px";
                node.properties.push_back({
                    Strings::getString("engineg.pipeline.property.rect"),
                    formatNumber(transform.width) + " x " +
                        formatNumber(transform.height) + " " +
                        Strings::getString(
                            "engineg.pipeline.value.normalized"
                        )
                });
                node.properties.push_back({
                    Strings::getString("engineg.pipeline.property.z"),
                    formatNumber(transform.position[2])
                });
            }else{
                const std::string unknown = Strings::getString(
                    "engineg.pipeline.value.unknown"
                );
                actualWidth.value = unknown;
                actualHeight.value = unknown;
            }
            node.outputs.push_back(std::move(actualWidth));
            node.outputs.push_back(std::move(actualHeight));
            const int pipeId = object.props.canvas->pipe;
            node.properties.push_back({
                Strings::getString("engineg.pipeline.property.pipe"),
                pipeId > 0
                    ? std::to_string(pipeId)
                    : Strings::getString("engineg.pipeline.value.unbound")
            });
            graph.nodes.push_back(std::move(node));
            if(pipeId > 0){
                canvasRefs[pipeId].push_back(id);
            }
        }
    }

    for(const PipelineToolData& tool : project.engine.pipelineTools){
        PipelineNode node;
        node.objectId = tool.id;
        node.name = toolLabel(tool.kind);
        node.className = toolLabel(tool.kind) +
            (tool.kind == PipelineToolKind::Color ||
             tool.kind == PipelineToolKind::Value ||
             tool.kind == PipelineToolKind::Image
                ? " " + Strings::getString(
                      "engineg.pipeline.value.class_source"
                  )
                : " " + Strings::getString(
                      "engineg.pipeline.value.class_tool"
                  ));
        node.toolKind = tool.kind;
        node.toolFactor = tool.factor;
        node.toolColor = tool.color;
        node.toolValue = tool.value;
        node.toolImage = tool.image;
        node.category =
            tool.kind == PipelineToolKind::Color ||
            tool.kind == PipelineToolKind::Value ||
            tool.kind == PipelineToolKind::Image
                ? PipelineNodeCategory::Source
                : PipelineNodeCategory::Tool;
        node.world = World::ThreeD;

        const auto addImageInput = [&](const std::string& id,
                                       const std::string& label){
            node.inputs.push_back(makePort(
                id,
                label,
                PipelinePortKind::Image,
                true,
                true
            ));
        };
        const auto addImageOutput = [&](const std::string& id,
                                        const std::string& label){
            node.outputs.push_back(makePort(
                id,
                label,
                PipelinePortKind::Image,
                true
            ));
        };

        switch(tool.kind){
            case PipelineToolKind::Invert:
                addImageInput(
                    "image",
                    Strings::getString("engineg.pipeline.name.image")
                );
                addImageOutput(
                    "image",
                    Strings::getString("engineg.pipeline.name.image")
                );
                break;
            case PipelineToolKind::Blend:
                addImageInput(
                    "imageA",
                    Strings::getString("engineg.pipeline.port.image_a")
                );
                addImageInput(
                    "imageB",
                    Strings::getString("engineg.pipeline.port.image_b")
                );
                addImageOutput(
                    "image",
                    Strings::getString("engineg.pipeline.name.image")
                );
                node.properties.push_back({
                    Strings::getString("engineg.pipeline.property.factor"),
                    formatNumber(static_cast<double>(tool.factor))
                });
                break;
            case PipelineToolKind::Split:
                addImageInput(
                    "image",
                    Strings::getString("engineg.pipeline.name.image")
                );
                addImageOutput("r", "R");
                addImageOutput("g", "G");
                addImageOutput("b", "B");
                break;
            case PipelineToolKind::Copy:
                addImageInput(
                    "image",
                    Strings::getString("engineg.pipeline.name.image")
                );
                addImageOutput(
                    "image1",
                    Strings::getString("engineg.pipeline.link.image_1")
                );
                addImageOutput(
                    "image2",
                    Strings::getString("engineg.pipeline.link.image_2")
                );
                break;
            case PipelineToolKind::Color:
                addImageOutput(
                    "image",
                    Strings::getString("engineg.pipeline.name.image")
                );
                node.properties.push_back({
                    Strings::getString("engineg.pipeline.property.color"),
                    formatNumber(tool.color[0]) + ", " +
                        formatNumber(tool.color[1]) + ", " +
                        formatNumber(tool.color[2]) + ", " +
                        formatNumber(tool.color[3])
                });
                break;
            case PipelineToolKind::Value:
                node.outputs.push_back(makePort(
                    "value",
                    Strings::getString("engineg.pipeline.property.value"),
                    PipelinePortKind::Integer,
                    false
                ));
                node.properties.push_back({
                    Strings::getString("engineg.pipeline.property.value"),
                    std::to_string(tool.value)
                });
                break;
            case PipelineToolKind::Image:
                addImageOutput(
                    "image",
                    Strings::getString("engineg.pipeline.name.image")
                );
                node.properties.push_back({
                    Strings::getString("engineg.pipeline.property.image"),
                    tool.image.empty()
                        ? Strings::getString(
                              "engineg.pipeline.value.unassigned"
                          )
                        : "Assets/Images/" + tool.image
                });
                break;
        }
        for(PipelinePort& output : node.outputs){
            if(output.id == "value"){
                output.value = std::to_string(tool.value);
            }
        }
        graph.nodes.push_back(std::move(node));
    }

    // Match camera image outputs and canvas image inputs through each
    // GraphicPipe.
    for(const PipeData& pipe : project.engine.pipes){
        const auto cameraIt = cameraRefs.find(pipe.id);
        const auto canvasIt = canvasRefs.find(pipe.id);
        const bool hasCamera = cameraIt != cameraRefs.end() &&
            !cameraIt->second.empty();
        const bool hasCanvas = canvasIt != canvasRefs.end() &&
            !canvasIt->second.empty();

        if(hasCamera && cameraIt->second.size() > 1){
            graph.issues.addError(
                "Objects/engine.json",
                Strings::format(
                    "engineg.pipeline.issue.multiple_camera_outputs",
                    pipe.id,
                    joinObjectIds(cameraIt->second, project)
                )
            );
        }
        if(hasCanvas && canvasIt->second.size() > 1){
            graph.issues.addError(
                "Objects/engine.json",
                Strings::format(
                    "engineg.pipeline.issue.multiple_canvas_inputs",
                    pipe.id,
                    joinObjectIds(canvasIt->second, project)
                )
            );
        }
        if(hasCamera && hasCanvas &&
           cameraIt->second.size() == 1 && canvasIt->second.size() == 1){
            PipelineLink imageLink;
            imageLink.dynamic = true;
            imageLink.kind = PipelinePortKind::Image;
            imageLink.pipeId = pipe.id;
            imageLink.fromObjectId = cameraIt->second.front();
            imageLink.fromPort = "image";
            imageLink.toObjectId = canvasIt->second.front();
            imageLink.toPort = "image";
            addLink(graph, std::move(imageLink));
        }
    }

    // Explicit integer property pipes. These carry canvas values (for example
    // actual width/height) into camera IO inputs. They are typed links and are
    // intentionally not part of the dynamic (image) topological order.
    for(const PropertyPipeData& pipe : project.engine.propertyPipes){
        PipelineLink link;
        link.dynamic = false;
        link.kind = PipelinePortKind::Integer;
        link.pipeId = pipe.id;
        link.fromObjectId = pipe.sourceObject;
        link.fromPort = pipe.sourcePort;
        link.toObjectId = pipe.targetObject;
        link.toPort = pipe.targetPort;
        addLink(graph, std::move(link));
    }

    // Typed links used by tools and fixed inputs. Object-to-object image and
    // integer links keep using the legacy camera/canvas props above.
    for(const PipelineLinkData& stored : project.engine.pipelineLinks){
        PipelineLink link;
        link.dynamic = stored.image;
        link.kind = stored.image
            ? PipelinePortKind::Image
            : PipelinePortKind::Integer;
        link.pipeId = stored.id;
        link.fromObjectId = stored.sourceNode;
        link.fromPort = stored.sourcePort;
        link.toObjectId = stored.targetNode;
        link.toPort = stored.targetPort;
        addLink(graph, std::move(link));
    }

    // Required inputs must be connected. Ports are typed; the size property
    // connection is tracked separately from the dynamic image connections.
    for(PipelineNode& node : graph.nodes){
        for(const PipelinePort& input : node.inputs){
            if(input.required && !input.connected){
                graph.issues.addError(
                    nodeLocation(node.objectId),
                    Strings::format(
                        "engineg.pipeline.issue.required_input_unconnected",
                        input.label,
                        pipelinePortKindName(input.kind)
                    )
                );
            }
        }
    }

    // Integer property values transfer from the source property output to the
    // camera IO input. Width and height are independent pipes.
    for(const PipelineLink& link : graph.propertyLinks){
        PipelineNode* canvas = nullptr;
        PipelineNode* camera = nullptr;
        for(PipelineNode& node : graph.nodes){
            if(node.objectId == link.fromObjectId){
                canvas = &node;
            }
            if(node.objectId == link.toObjectId){
                camera = &node;
            }
        }
        if(canvas == nullptr || camera == nullptr){
            continue;
        }
        PipelinePort* source = findPort(canvas->outputs, link.fromPort);
        PipelinePort* target = findPort(camera->inputs, link.toPort);
        if(source != nullptr && target != nullptr){
            target->value = Strings::format(
                "engineg.pipeline.value.from",
                source->value,
                canvas->name
            );
        }
    }

    // Topological sort over dynamic input/output content only.
    std::unordered_map<int, std::size_t> indexById;
    indexById.reserve(graph.nodes.size());
    for(std::size_t index = 0; index < graph.nodes.size(); ++index){
        indexById[graph.nodes[index].objectId] = index;
    }

    std::vector<int> inDegree(graph.nodes.size(), 0);
    std::vector<std::vector<std::size_t>> adjacency(graph.nodes.size());
    for(const PipelineLink& link : graph.dynamicLinks){
        const auto fromIt = indexById.find(link.fromObjectId);
        const auto toIt = indexById.find(link.toObjectId);
        if(fromIt == indexById.end() || toIt == indexById.end()){
            continue;
        }
        adjacency[fromIt->second].push_back(toIt->second);
        ++inDegree[toIt->second];
    }

    std::vector<std::size_t> queue;
    queue.reserve(graph.nodes.size());
    for(std::size_t index = 0; index < graph.nodes.size(); ++index){
        if(inDegree[index] == 0){
            queue.push_back(index);
        }
    }
    std::vector<int> order;
    order.reserve(graph.nodes.size());
    for(std::size_t head = 0; head < queue.size(); ++head){
        const std::size_t index = queue[head];
        order.push_back(graph.nodes[index].objectId);
        for(const std::size_t next : adjacency[index]){
            if(--inDegree[next] == 0){
                queue.push_back(next);
            }
        }
    }

    graph.topoOrder = std::move(order);
    if(graph.topoOrder.size() != graph.nodes.size()){
        std::vector<int> cycleNodes;
        for(std::size_t index = 0; index < graph.nodes.size(); ++index){
            if(inDegree[index] > 0){
                cycleNodes.push_back(graph.nodes[index].objectId);
            }
        }
        graph.issues.addError(
            "Objects/engine.json",
            Strings::format(
                "engineg.pipeline.issue.cycle",
                joinObjectIds(cycleNodes, project)
            )
        );
    }

    return graph;
}

} // namespace editor
