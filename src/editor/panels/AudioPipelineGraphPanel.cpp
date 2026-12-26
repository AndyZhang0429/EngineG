#include "AudioPipelineGraphPanel.hpp"
#include "AudioPipelineUi.hpp"
#include "EditorShared.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace editor {

namespace {

constexpr ImU32 kCanvasBackground = IM_COL32(24, 27, 32, 255);
constexpr ImU32 kGridColor = IM_COL32(40, 45, 52, 255);
constexpr ImU32 kNodeBodyFill = IM_COL32(30, 37, 44, 246);
constexpr ImU32 kNodeBorder = IM_COL32(82, 92, 105, 255);
constexpr ImU32 kNodeBorderSelected = IM_COL32(125, 195, 255, 255);
constexpr ImU32 kText = IM_COL32(225, 230, 238, 255);
constexpr ImU32 kTextDim = IM_COL32(145, 153, 166, 255);
constexpr ImU32 kTextValue = IM_COL32(190, 200, 214, 255);
constexpr ImU32 kInputSocketColor = IM_COL32(205, 212, 222, 255);
constexpr ImU32 kOutputSocketColor = IM_COL32(115, 180, 255, 255);
constexpr ImU32 kLinkColor = IM_COL32(115, 180, 255, 255);
constexpr ImU32 kSelectedLinkColor = IM_COL32(185, 228, 255, 255);

constexpr float kNodeWidth = 250.0f;
constexpr float kSourceHeight = 96.0f;
constexpr float kRecorderHeight = 104.0f;
constexpr float kEffectHeight = 112.0f;
constexpr float kCopyEffectHeight = 136.0f;
constexpr float kEqEffectHeight = 182.0f;
constexpr float kOutputHeight = 100.0f;
constexpr float kHeaderHeight = 26.0f;
constexpr float kColumnWidth = 300.0f;
constexpr float kRowHeight = 200.0f;

enum class NodeType {
    Emitter,
    Source2D,
    Silence,
    Recorder,
    Effect,
    Output
};

struct NodeInfo {
    int id = 0;
    NodeType type = NodeType::Effect;
    bool hasInput = false;
    bool copyNode = false;
    bool mixNode = false;
    bool eqNode = false;
    std::vector<std::string> inputPorts;
    std::vector<std::string> outputPorts;
    float height = kSourceHeight;
    int objectId = -1;
    int toolIndex = -1;
    std::string title;
    std::string kindLabel;
    std::string detail;
};

struct LinkVisual {
    int from = 0;
    int to = 0;
    std::string fromPort;
    std::string toPort;
    bool invalidPort = false;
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
    const ImVec2 closest(start.x + dx * t, start.y + dy * t);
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

void makeLinkCurve(
    ImVec2 from,
    ImVec2 to,
    float zoom,
    LinkVisual& visual
){
    visual.p0 = from;
    visual.p3 = to;
    float bend = std::clamp(
        std::fabs(to.x - from.x) * 0.5f,
        46.0f * zoom,
        190.0f * zoom
    );
    if(to.x < from.x){
        bend = std::max(bend, 70.0f * zoom);
    }
    visual.p1 = ImVec2(from.x + bend, from.y);
    visual.p2 = ImVec2(to.x - bend, to.y);
}

bool pointInRect(ImVec2 point, ImVec2 minimum, ImVec2 maximum){
    return point.x >= minimum.x && point.y >= minimum.y &&
        point.x <= maximum.x && point.y <= maximum.y;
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

ImU32 headerColor(NodeType type){
    switch(type){
        case NodeType::Emitter: return IM_COL32(120, 88, 53, 255);
        case NodeType::Source2D: return IM_COL32(47, 104, 82, 255);
        case NodeType::Silence: return IM_COL32(74, 84, 98, 255);
        case NodeType::Recorder: return IM_COL32(85, 110, 70, 255);
        case NodeType::Effect: return IM_COL32(96, 72, 130, 255);
        case NodeType::Output: return IM_COL32(49, 86, 128, 255);
    }
    return IM_COL32(70, 80, 95, 255);
}

std::string clipDisplayName(const std::string& clip){
    if(clip.empty()){
        return Strings::getString("engineg.audio.graph.no_clip");
    }
    const std::size_t slash = clip.find_last_of("/\\");
    return slash == std::string::npos ? clip : clip.substr(slash + 1);
}

std::string toolParamSummary(const AudioEffectConfig& effect){
    std::string text;
    for(const auto& parameter : effect.params){
        if(!text.empty()){
            text += ", ";
        }
        char value[48];
        std::snprintf(value, sizeof(value), "%.2f", parameter.second);
        text += parameter.first;
        text += " ";
        text += value;
    }
    if(text.empty()){
        text = Strings::getString("engineg.audio.graph.no_params");
    }
    return text;
}

bool ensureEqualizerParams(AudioEffectConfig& effect){
    bool changed = false;
    const std::map<std::string, double> defaults =
        defaultEffectParams("equalizer");
    for(const auto& parameter : defaults){
        if(effect.params.count(parameter.first) == 0){
            effect.params.emplace(parameter.first, parameter.second);
            changed = true;
        }
    }
    return changed;
}

std::string sourceKindLabel(NodeType type){
    if(type == NodeType::Emitter){
        return Strings::getString("engineg.audio.graph.kind.emitter");
    }
    if(type == NodeType::Source2D){
        return Strings::getString("engineg.audio.graph.kind.source2d");
    }
    if(type == NodeType::Silence){
        return Strings::getString("engineg.audio.graph.kind.silence");
    }
    if(type == NodeType::Recorder){
        return Strings::getString("engineg.audio.graph.kind.recorder");
    }
    return Strings::getString("engineg.audio.graph.kind.effect");
}

std::string toolTypeLabel(const std::string& type){
    if(type == "copy"){
        return Strings::getString("engineg.audio.graph.name.copy");
    }
    if(type == "mix"){
        return Strings::getString("engineg.audio.graph.name.mix");
    }
<<<<<<< HEAD
    if(type == "empty"){
        return Strings::getString("engineg.audio.graph.name.empty_audio");
    }
=======
>>>>>>> 9449ab5ff60fc86edcd44f1e7d1a5603fcede5f4
    if(type == "equalizer"){
        return Strings::getString("engineg.audio.graph.name.eq");
    }
    return type;
}

} // namespace

void AudioPipelineGraphPanel::reset(){
    positions_.clear();
    panX_ = 0.0f;
    panY_ = 0.0f;
    zoom_ = 1.0f;
    lastCanvasWidth_ = 0.0f;
    lastCanvasHeight_ = 0.0f;
    autoLayoutRequested_ = true;
    fitRequested_ = true;
    selectedNodeId_ = 0;
    selectedLink_ = LinkSelection{};
    draggingNodeId_ = 0;
    linkDragging_ = false;
    linkSourceNodeId_ = 0;
    linkSourceIsInput_ = false;
    linkSourcePort_.clear();
    eqCurveToolId_ = 0;
    eqCurveDragPoint_ = -1;
    eqSelectedPoint_ = -1;
    eqDrawMode_ = false;
    openEqCurvePopup_ = false;
    lastActionError_.clear();
}

void AudioPipelineGraphPanel::draw(
    Project& project,
    const ModifiedCallback& onModified
){
    // Build the node list from object components, processing tools and the two
    // fixed final outputs.
    std::vector<NodeInfo> nodes;
    for(const auto& entry : project.objects){
        const ObjectData& object = entry.second;
        if(object.props.audioSource2D.has_value()){
            NodeInfo node;
            node.id = audioComponentNodeId(
                object.id, AudioComponentKind::Source2D
            );
            node.type = NodeType::Source2D;
<<<<<<< HEAD
            node.outputPorts.push_back("outR");
            node.outputPorts.push_back("outL");
=======
            node.outputPorts.push_back("outL");
            node.outputPorts.push_back("outR");
>>>>>>> 9449ab5ff60fc86edcd44f1e7d1a5603fcede5f4
            node.height = kSourceHeight;
            node.objectId = object.id;
            node.title = object.name;
            node.kindLabel = sourceKindLabel(NodeType::Source2D);
            node.detail = clipDisplayName(object.props.audioSource2D->clip);
            nodes.push_back(std::move(node));
        }
        if(object.props.recorder.has_value()){
            NodeInfo node;
            node.id = audioComponentNodeId(
                object.id, AudioComponentKind::Recorder
            );
            node.type = NodeType::Recorder;
            node.hasInput = true;
            node.inputPorts.push_back("in");
            node.outputPorts.push_back("out");
            node.height = kRecorderHeight;
            node.objectId = object.id;
            node.title = object.name;
            node.kindLabel = sourceKindLabel(NodeType::Recorder);
            node.detail = Strings::getString(
                "engineg.audio.graph.pass_through"
            );
            nodes.push_back(std::move(node));
        }
    }
    for(std::size_t index = 0; index < project.engine.audioTools.size(); ++index){
        const AudioToolData& tool = project.engine.audioTools[index];
        NodeInfo node;
        node.id = tool.id;
        node.toolIndex = static_cast<int>(index);
        if(tool.effect.type == "empty"){
            node.type = NodeType::Silence;
            node.height = kSourceHeight;
            node.outputPorts.push_back("out");
            node.title = toolTypeLabel(tool.effect.type);
            node.kindLabel = sourceKindLabel(NodeType::Silence);
            node.detail = Strings::getString("engineg.audio.graph.empty_desc");
            nodes.push_back(std::move(node));
            continue;
        }
        node.type = NodeType::Effect;
        node.hasInput = true;
        node.copyNode = tool.effect.type == "copy";
        node.mixNode = tool.effect.type == "mix";
        node.eqNode = tool.effect.type == "equalizer";
        node.height = node.copyNode || node.mixNode
            ? kCopyEffectHeight
            : (node.eqNode ? kEqEffectHeight : kEffectHeight);
        if(node.mixNode){
            node.inputPorts.push_back("in1");
            node.inputPorts.push_back("in2");
        }else{
            node.inputPorts.push_back("in");
        }
<<<<<<< HEAD
=======
        node.toolIndex = static_cast<int>(index);
>>>>>>> 9449ab5ff60fc86edcd44f1e7d1a5603fcede5f4
        if(node.copyNode){
            node.outputPorts.push_back("out1");
            node.outputPorts.push_back("out2");
        }else{
            node.outputPorts.push_back("out");
        }
        node.title = toolTypeLabel(tool.effect.type);
        node.kindLabel = sourceKindLabel(NodeType::Effect);
        node.detail = node.copyNode
            ? Strings::getString("engineg.audio.graph.copy_desc")
            : (node.mixNode
                ? Strings::getString("engineg.audio.graph.mix_desc")
                : (node.eqNode
                    ? Strings::getString("engineg.audio.graph.eq.node_desc")
                    : toolParamSummary(tool.effect)));
<<<<<<< HEAD
=======
        nodes.push_back(std::move(node));
    }
    {
        NodeInfo node;
        node.id = kAudioEmptySourceNodeId;
        node.type = NodeType::Silence;
        node.outputPorts.push_back("out");
        node.height = kSourceHeight;
        node.title = Strings::getString("engineg.audio.graph.name.empty_audio");
        node.kindLabel = sourceKindLabel(NodeType::Silence);
        node.detail = Strings::getString("engineg.audio.graph.empty_desc");
>>>>>>> 9449ab5ff60fc86edcd44f1e7d1a5603fcede5f4
        nodes.push_back(std::move(node));
    }
    {
        NodeInfo node;
        node.id = kAudioLeftOutputNodeId;
        node.type = NodeType::Output;
        node.hasInput = true;
        node.inputPorts.push_back("in");
        node.height = kOutputHeight;
        node.title = Strings::getString("engineg.audio.graph.channel.left");
        node.kindLabel = Strings::getString(
            "engineg.audio.graph.kind.output"
        );
        node.detail = Strings::getString(
            "engineg.audio.graph.channel.left_desc"
        );
        nodes.push_back(std::move(node));
    }
    {
        NodeInfo node;
        node.id = kAudioRightOutputNodeId;
        node.type = NodeType::Output;
        node.hasInput = true;
        node.inputPorts.push_back("in");
        node.height = kOutputHeight;
        node.title = Strings::getString("engineg.audio.graph.channel.right");
        node.kindLabel = Strings::getString(
            "engineg.audio.graph.kind.output"
        );
        node.detail = Strings::getString(
            "engineg.audio.graph.channel.right_desc"
        );
        nodes.push_back(std::move(node));
    }

    // Repair stale selections.
    if(selectedNodeId_ != 0){
        bool found = false;
        for(const NodeInfo& node : nodes){
            if(node.id == selectedNodeId_){
                found = true;
                break;
            }
        }
        if(!found){
            selectedNodeId_ = 0;
        }
    }
    if(selectedLink_.valid){
        bool found = false;
        for(const AudioLinkData& link : project.engine.audioLinks){
            if(link.sourceNode == selectedLink_.from &&
               link.sourcePort == selectedLink_.fromPort &&
               link.targetNode == selectedLink_.to &&
               link.targetPort == selectedLink_.toPort){
                found = true;
                break;
            }
        }
        if(!found){
            selectedLink_ = LinkSelection{};
        }
    }

    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled(
        "%s",
        Strings::getString("engineg.audio.graph.hint").c_str()
    );
    ImGui::PopTextWrapPos();
    if(!lastActionError_.empty()){
        ImGui::TextColored(
            ImVec4(1.0f, 0.5f, 0.5f, 1.0f),
            "%s",
            lastActionError_.c_str()
        );
    }

    // Selected node or link property strip.
    bool edited = false;
    if(selectedLink_.valid){
        ImGui::PushID("audio-selected-link");
        ImGui::TextUnformatted(
            Strings::format(
                "engineg.audio.graph.selected_link",
                selectedLink_.from,
                selectedLink_.to
            ).c_str()
        );
        ImGui::SameLine();
        if(ImGui::Button(
               Strings::getString("engineg.audio.graph.disconnect").c_str()
           )){
            auto& links = project.engine.audioLinks;
            links.erase(
                std::remove_if(
                    links.begin(),
                    links.end(),
                    [&](const AudioLinkData& link){
                        return link.sourceNode == selectedLink_.from &&
                            link.sourcePort == selectedLink_.fromPort &&
                            link.targetNode == selectedLink_.to &&
                            link.targetPort == selectedLink_.toPort;
                    }
                ),
                links.end()
            );
            selectedLink_ = LinkSelection{};
            onModified();
        }
        ImGui::PopID();
    }else if(selectedNodeId_ != 0){
        for(const NodeInfo& node : nodes){
            if(node.id != selectedNodeId_){
                continue;
            }
            if(node.toolIndex >= 0 &&
                node.toolIndex < static_cast<int>(project.engine.audioTools.size())){
                AudioToolData& tool = project.engine.audioTools[
                    static_cast<std::size_t>(node.toolIndex)
                ];
                ImGui::PushID("audio-selected-effect");
                std::vector<std::string> typeOptions =
                    tool.effect.type == "empty"
                        ? std::vector<std::string>{"empty"}
                        : audioGraphToolTypeNames();
                int typeIndex = -1;
                for(std::size_t type = 0; type < typeOptions.size(); ++type){
                    if(typeOptions[type] == tool.effect.type){
                        typeIndex = static_cast<int>(type);
                        break;
                    }
                }
                if(typeIndex < 0){
                    typeOptions.push_back(tool.effect.type);
                    typeIndex = static_cast<int>(typeOptions.size() - 1);
                }
                ImGui::SetNextItemWidth(160.0f);
                if(ImGui::BeginCombo(
                       Strings::getString("engineg.audio.effect_type").c_str(),
                       toolTypeLabel(
                           typeOptions[static_cast<std::size_t>(typeIndex)]
                       ).c_str()
                   )){
                    for(std::size_t type = 0; type < typeOptions.size(); ++type){
                        if(ImGui::Selectable(
                               toolTypeLabel(typeOptions[type]).c_str(),
                               type == static_cast<std::size_t>(typeIndex)
                           )){
                            if(type != static_cast<std::size_t>(typeIndex)){
                                tool.effect.type = typeOptions[type];
                                tool.effect.params = defaultEffectParams(
                                    tool.effect.type
                                );
                                if(tool.effect.type != "equalizer"){
                                    tool.eqCurve.clear();
                                }
                                edited = true;
                            }
                        }
                    }
                    ImGui::EndCombo();
                }
                if(tool.effect.type == "equalizer"){
                    ImGui::SameLine();
                    if(ImGui::Button(
                           Strings::getString(
                               "engineg.audio.graph.eq.edit"
                           ).c_str()
                       )){
                        if(ensureEqualizerParams(tool.effect)){
                            edited = true;
                        }
                        eqCurveToolId_ = tool.id;
                        eqCurveDragPoint_ = -1;
                        eqSelectedPoint_ = -1;
                        openEqCurvePopup_ = true;
                    }
                }else{
                    for(auto& parameter : tool.effect.params){
                        float value = static_cast<float>(parameter.second);
                        ImGui::SameLine();
                        ImGui::PushID(parameter.first.c_str());
                        ImGui::SetNextItemWidth(96.0f);
                        if(ImGui::DragFloat(
                               parameter.first.c_str(),
                               &value,
                               0.01f,
                               -100000.0f,
                               100000.0f
                           )){
                            parameter.second = value;
                            edited = true;
                        }
                        ImGui::PopID();
                    }
                }
                ImGui::SameLine();
                if(ImGui::Button(
                       Strings::getString(
                           "engineg.audio.graph.delete_effect"
                       ).c_str()
                   )){
                    const int removedId = tool.id;
                    project.engine.audioTools.erase(
                        project.engine.audioTools.begin() +
                        static_cast<std::ptrdiff_t>(node.toolIndex)
                    );
                    auto& links = project.engine.audioLinks;
                    links.erase(
                        std::remove_if(
                            links.begin(),
                            links.end(),
                            [&](const AudioLinkData& link){
                                return link.sourceNode == removedId ||
                                    link.targetNode == removedId;
                            }
                        ),
                        links.end()
                    );
                    positions_.erase(removedId);
                    selectedNodeId_ = 0;
                    selectedLink_ = LinkSelection{};
                    lastActionError_.clear();
                    onModified();
                    edited = false;
                }
                ImGui::PopID();
            }else{
                ImGui::TextDisabled(
                    "%s",
                    Strings::getString(
                        "engineg.audio.graph.node_read_only"
                    ).c_str()
                );
            }
            break;
        }
    }

    // Open the modal outside the selected-effect ID scope. OpenPopup embeds
    // the current ID stack, so calling it inside that PushID would not match
    // BeginPopupModal's top-level id.
    if(openEqCurvePopup_){
        ImGui::OpenPopup("##AudioEqCurve");
        openEqCurvePopup_ = false;
    }
    // EQ curve editor (modal). Opened from the equalizer processing node.
    if(eqCurveToolId_ != 0 &&
       ImGui::BeginPopupModal(
           "##AudioEqCurve", nullptr, ImGuiWindowFlags_AlwaysAutoResize
       )){
        AudioToolData* eqTool = nullptr;
        for(AudioToolData& tool : project.engine.audioTools){
            if(tool.id == eqCurveToolId_){
                eqTool = &tool;
                break;
            }
        }
        if(eqTool == nullptr || eqTool->effect.type != "equalizer"){
            ImGui::TextDisabled(
                "%s",
                Strings::getString("engineg.audio.graph.eq.missing").c_str()
            );
            if(ImGui::Button(
                   Strings::getString("engineg.common.close").c_str()
               )){
                ImGui::CloseCurrentPopup();
                eqCurveToolId_ = 0;
                eqCurveDragPoint_ = -1;
            }
        }else{
            if(ensureEqualizerParams(eqTool->effect)){
                edited = true;
            }
            ImGui::TextUnformatted(
                Strings::getString("engineg.audio.graph.eq.title").c_str()
            );
            ImGui::PushTextWrapPos(700.0f);
            ImGui::TextDisabled(
                "%s",
                Strings::getString("engineg.audio.graph.eq.hint").c_str()
            );
            ImGui::PopTextWrapPos();

            if(ImGui::RadioButton(
                   Strings::getString(
                       "engineg.audio.graph.eq.mode_points"
                   ).c_str(),
                   !eqDrawMode_
               )){
                eqDrawMode_ = false;
                eqCurveDragPoint_ = -1;
            }
            ImGui::SameLine();
            if(ImGui::RadioButton(
                   Strings::getString(
                       "engineg.audio.graph.eq.mode_draw"
                   ).c_str(),
                   eqDrawMode_
               )){
                eqDrawMode_ = true;
                eqCurveDragPoint_ = -1;
            }
            ImGui::SameLine();
            if(ImGui::Button(
                   Strings::getString("engineg.audio.graph.eq.reset").c_str()
               )){
                eqTool->eqCurve.clear();
                eqTool->effect.params = defaultEffectParams("equalizer");
                eqSelectedPoint_ = -1;
                eqCurveDragPoint_ = -1;
                edited = true;
            }
            ImGui::TextDisabled(
                "%s",
                Strings::getString("engineg.audio.graph.eq.approx").c_str()
            );

            const ImVec2 canvasSize(680.0f, 320.0f);
            ImGui::InvisibleButton(
                "##AudioEqCurveInput",
                canvasSize,
                ImGuiButtonFlags_MouseButtonLeft |
                    ImGuiButtonFlags_MouseButtonRight
            );
            const bool hovered = ImGui::IsItemHovered();
            const ImVec2 minimum = ImGui::GetItemRectMin();
            const ImVec2 maximum = ImGui::GetItemRectMax();
            const ImVec2 plotMin(minimum.x + 52.0f, minimum.y + 14.0f);
            const ImVec2 plotMax(maximum.x - 18.0f, maximum.y - 24.0f);
            const float plotWidth = std::max(plotMax.x - plotMin.x, 1.0f);
            const float plotHeight = std::max(plotMax.y - plotMin.y, 1.0f);
            const auto freqToX = [&](double frequency){
                const double t = std::clamp(
                    (std::log10(std::clamp(frequency, 20.0, 20000.0)) -
                     std::log10(20.0)) / 3.0,
                    0.0,
                    1.0
                );
                return plotMin.x + static_cast<float>(t) * plotWidth;
            };
            const auto xToFreq = [&](float x){
                const double t = std::clamp(
                    static_cast<double>((x - plotMin.x) / plotWidth),
                    0.0,
                    1.0
                );
                return 20.0 * std::pow(1000.0, t);
            };
            const auto dbToY = [&](double db){
                const double t = std::clamp((db + 18.0) / 36.0, 0.0, 1.0);
                return plotMax.y - static_cast<float>(t) * plotHeight;
            };
            const auto yToDb = [&](float y){
                const double t = std::clamp(
                    static_cast<double>((plotMax.y - y) / plotHeight),
                    0.0,
                    1.0
                );
                return -18.0 + t * 36.0;
            };
            auto& points = eqTool->eqCurve;
            std::sort(
                points.begin(),
                points.end(),
                [](const AudioEqPointData& left, const AudioEqPointData& right){
                    return left.frequency < right.frequency;
                }
            );
            const ImGuiIO& io = ImGui::GetIO();
            const auto pointScreen = [&](const AudioEqPointData& point){
                return ImVec2(
                    freqToX(point.frequency),
                    dbToY(point.gainDb)
                );
            };
            const auto findPointAt = [&](ImVec2 mouse){
                int best = -1;
                float bestDistance = 15.0f;
                for(std::size_t index = 0; index < points.size(); ++index){
                    const ImVec2 point = pointScreen(points[index]);
                    const float dx = mouse.x - point.x;
                    const float dy = mouse.y - point.y;
                    const float distance = std::sqrt(dx * dx + dy * dy);
                    if(distance <= bestDistance){
                        bestDistance = distance;
                        best = static_cast<int>(index);
                    }
                }
                return best;
            };
            const auto deletePoint = [&](int index){
                if(index < 0 || index >= static_cast<int>(points.size()) ||
                   points.size() <= 2){
                    return;
                }
                points.erase(points.begin() + index);
                eqSelectedPoint_ = -1;
                eqCurveDragPoint_ = -1;
                audioEqCurveApply(*eqTool);
                edited = true;
            };
            const bool mouseInPlot = pointInRect(
                io.MousePos, plotMin, plotMax
            );
            if(ImGui::IsWindowFocused() &&
               ImGui::IsKeyPressed(ImGuiKey_Delete, false)){
                deletePoint(eqSelectedPoint_);
            }
            if(ImGui::IsMouseClicked(ImGuiMouseButton_Left) && hovered){
                const int hit = findPointAt(io.MousePos);
                if(hit >= 0){
                    eqSelectedPoint_ = hit;
                    eqCurveDragPoint_ = hit;
                }else if(!eqDrawMode_ && mouseInPlot){
                    const double frequency = xToFreq(io.MousePos.x);
                    const double gainDb = std::clamp(
                        yToDb(io.MousePos.y), -18.0, 18.0
                    );
                    std::size_t insertAt = 0;
                    while(insertAt < points.size() &&
                          points[insertAt].frequency < frequency){
                        ++insertAt;
                    }
                    points.insert(
                        points.begin() +
                            static_cast<std::ptrdiff_t>(insertAt),
                        AudioEqPointData{frequency, gainDb}
                    );
                    eqSelectedPoint_ = static_cast<int>(insertAt);
                    eqCurveDragPoint_ = static_cast<int>(insertAt);
                    audioEqCurveApply(*eqTool);
                    edited = true;
                }else if(!mouseInPlot){
                    eqSelectedPoint_ = -1;
                }
            }
            if(ImGui::IsMouseClicked(ImGuiMouseButton_Right) && hovered){
                const int hit = findPointAt(io.MousePos);
                if(hit >= 0){
                    deletePoint(hit);
                }
            }
            if(!eqDrawMode_){
                if(eqCurveDragPoint_ >= 0 && !points.empty() &&
                   ImGui::IsMouseDown(ImGuiMouseButton_Left)){
                    const int index = std::clamp(
                        eqCurveDragPoint_,
                        0,
                        static_cast<int>(points.size()) - 1
                    );
                    AudioEqPointData& point = points[
                        static_cast<std::size_t>(index)
                    ];
                    double frequency = xToFreq(std::clamp(
                        io.MousePos.x, plotMin.x, plotMax.x
                    ));
                    if(index > 0){
                        frequency = std::max(
                            frequency,
                            points[static_cast<std::size_t>(index - 1)]
                                .frequency * 1.0001
                        );
                    }
                    if(index + 1 < static_cast<int>(points.size())){
                        frequency = std::min(
                            frequency,
                            points[static_cast<std::size_t>(index + 1)]
                                .frequency / 1.0001
                        );
                    }
                    frequency = std::clamp(frequency, 20.0, 20000.0);
                    const double gainDb = std::clamp(
                        yToDb(io.MousePos.y), -18.0, 18.0
                    );
                    if(point.frequency != frequency || point.gainDb != gainDb){
                        point.frequency = frequency;
                        point.gainDb = gainDb;
                        audioEqCurveApply(*eqTool);
                        edited = true;
                    }
                }else if(ImGui::IsMouseReleased(ImGuiMouseButton_Left)){
                    eqCurveDragPoint_ = -1;
                }
            }else{
                eqCurveDragPoint_ = -1;
                if(ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
                   (hovered || ImGui::IsItemActive()) && mouseInPlot){
                    const double frequency = std::clamp(
                        xToFreq(io.MousePos.x), 20.0, 20000.0
                    );
                    const double gainDb = std::clamp(
                        yToDb(io.MousePos.y), -18.0, 18.0
                    );
                    int nearest = -1;
                    double bestDistance = 0.025;
                    for(std::size_t index = 0; index < points.size(); ++index){
                        const double distance = std::fabs(std::log10(
                            points[index].frequency / frequency
                        ));
                        if(distance < bestDistance){
                            bestDistance = distance;
                            nearest = static_cast<int>(index);
                        }
                    }
                    if(nearest >= 0){
                        AudioEqPointData& point = points[
                            static_cast<std::size_t>(nearest)
                        ];
                        if(point.gainDb != gainDb){
                            point.gainDb = gainDb;
                            eqSelectedPoint_ = nearest;
                            audioEqCurveApply(*eqTool);
                            edited = true;
                        }
                    }else if(points.size() < 128){
                        std::size_t insertAt = 0;
                        while(insertAt < points.size() &&
                              points[insertAt].frequency < frequency){
                            ++insertAt;
                        }
                        points.insert(
                            points.begin() +
                                static_cast<std::ptrdiff_t>(insertAt),
                            AudioEqPointData{frequency, gainDb}
                        );
                        eqSelectedPoint_ = static_cast<int>(insertAt);
                        audioEqCurveApply(*eqTool);
                        edited = true;
                    }
                }
            }

            ImDrawList* drawList = ImGui::GetWindowDrawList();
            drawList->AddRectFilled(
                minimum, maximum, IM_COL32(24, 27, 32, 255), 5.0f
            );
            drawList->AddRect(
                minimum, maximum, IM_COL32(82, 92, 105, 255), 5.0f
            );
            for(int db = -18; db <= 18; db += 9){
                const float y = dbToY(static_cast<double>(db));
                drawList->AddLine(
                    ImVec2(plotMin.x, y),
                    ImVec2(plotMax.x, y),
                    db == 0 ? IM_COL32(105, 118, 136, 255)
                            : IM_COL32(48, 55, 65, 255),
                    db == 0 ? 1.5f : 1.0f
                );
                drawList->AddLine(
                    ImVec2(plotMin.x - 4.0f, y),
                    ImVec2(plotMin.x, y),
                    IM_COL32(145, 153, 166, 255)
                );
                char label[16];
                if(db == 0){
                    std::snprintf(label, sizeof(label), "0");
                }else{
                    std::snprintf(label, sizeof(label), "%+d", db);
                }
                drawList->AddText(
                    ImGui::GetFont(),
                    10.0f,
                    ImVec2(minimum.x + 10.0f, y - 6.0f),
                    IM_COL32(145, 153, 166, 255),
                    label
                );
            }
            const double gridFrequencies[] = {
                20.0, 50.0, 100.0, 200.0, 500.0, 1000.0,
                2000.0, 5000.0, 10000.0, 20000.0
            };
            for(const double frequency : gridFrequencies){
                const float x = freqToX(frequency);
                drawList->AddLine(
                    ImVec2(x, plotMin.y),
                    ImVec2(x, plotMax.y),
                    IM_COL32(40, 45, 52, 255)
                );
                drawList->AddLine(
                    ImVec2(x, plotMax.y),
                    ImVec2(x, plotMax.y + 4.0f),
                    IM_COL32(145, 153, 166, 255)
                );
                char label[24];
                if(frequency >= 1000.0){
                    std::snprintf(
                        label, sizeof(label), "%.0fk", frequency / 1000.0
                    );
                }else{
                    std::snprintf(label, sizeof(label), "%.0f", frequency);
                }
                drawList->AddText(
                    ImGui::GetFont(),
                    9.0f,
                    ImVec2(x - 8.0f, maximum.y - 19.0f),
                    IM_COL32(120, 128, 140, 255),
                    label
                );
            }
            drawList->AddText(
                ImGui::GetFont(),
                10.0f,
                ImVec2(minimum.x + 10.0f, minimum.y + 2.0f),
                IM_COL32(145, 153, 166, 255),
                "dB"
            );
            const char* logAxisLabel = "Hz (log)";
            const float logAxisWidth = ImGui::GetFont()->CalcTextSizeA(
                10.0f,
                std::numeric_limits<float>::max(),
                0.0f,
                logAxisLabel
            ).x;
            drawList->AddText(
                ImGui::GetFont(),
                10.0f,
                ImVec2(
                    maximum.x - logAxisWidth - 10.0f,
                    minimum.y + 2.0f
                ),
                IM_COL32(145, 153, 166, 255),
                logAxisLabel
            );
            constexpr int kSamples = 200;
            ImVec2 previous{};
            for(int sample = 0; sample <= kSamples; ++sample){
                const double t =
                    static_cast<double>(sample) / static_cast<double>(kSamples);
                const double frequency = 20.0 * std::pow(1000.0, t);
                const double db = std::clamp(
                    !points.empty()
                        ? audioEqCurveGainDb(points, frequency)
                        : audioEqGainDb(eqTool->effect, frequency),
                    -18.0,
                    18.0
                );
                const ImVec2 current(
                    plotMin.x + static_cast<float>(t) * plotWidth,
                    dbToY(db)
                );
                if(sample > 0){
                    drawList->AddLine(
                        previous,
                        current,
                        IM_COL32(200, 235, 255, 255),
                        2.2f
                    );
                }
                previous = current;
            }
            for(std::size_t index = 0; index < points.size(); ++index){
                const ImVec2 point = pointScreen(points[index]);
                const bool selected =
                    eqSelectedPoint_ == static_cast<int>(index);
                drawList->AddCircleFilled(
                    point,
                    selected ? 5.5f : 4.0f,
                    selected ? IM_COL32(255, 245, 190, 255)
                             : IM_COL32(245, 210, 95, 255)
                );
                drawList->AddCircle(
                    point,
                    selected ? 5.5f : 4.0f,
                    IM_COL32(15, 18, 22, 255),
                    0,
                    selected ? 1.6f : 1.1f
                );
            }
            if(eqSelectedPoint_ >= 0 &&
               eqSelectedPoint_ < static_cast<int>(points.size())){
                const AudioEqPointData& selected = points[
                    static_cast<std::size_t>(eqSelectedPoint_)
                ];
                char readout[160];
                std::snprintf(
                    readout,
                    sizeof(readout),
                    "%s: %.0f Hz  %+.1f dB",
                    Strings::getString(
                        "engineg.audio.graph.eq.selected"
                    ).c_str(),
                    selected.frequency,
                    selected.gainDb
                );
                ImGui::TextUnformatted(readout);
            }
            if(ImGui::Button(
                   Strings::getString("engineg.common.close").c_str()
               )){
                ImGui::CloseCurrentPopup();
                eqCurveToolId_ = 0;
                eqCurveDragPoint_ = -1;
                eqSelectedPoint_ = -1;
            }
        }
        ImGui::EndPopup();
    }

    if(edited){
        onModified();
        lastActionError_.clear();
    }

    // Keep positions in sync with the node set.
    std::unordered_set<int> liveIds;
    liveIds.reserve(nodes.size());
    for(const NodeInfo& node : nodes){
        liveIds.insert(node.id);
    }
    for(auto it = positions_.begin(); it != positions_.end();){
        if(liveIds.count(it->first) == 0){
            it = positions_.erase(it);
        }else{
            ++it;
        }
    }
    bool missingPosition = false;
    for(const NodeInfo& node : nodes){
        if(positions_.count(node.id) == 0){
            missingPosition = true;
            break;
        }
    }
    if(autoLayoutRequested_ || missingPosition){
        std::unordered_map<int, std::size_t> nodeIndexById;
        for(std::size_t index = 0; index < nodes.size(); ++index){
            nodeIndexById[nodes[index].id] = index;
        }
        std::vector<int> levels(nodes.size(), 0);
        for(std::size_t pass = 0; pass < nodes.size(); ++pass){
            bool changed = false;
            for(const AudioLinkData& link : project.engine.audioLinks){
                const auto from = nodeIndexById.find(link.sourceNode);
                const auto to = nodeIndexById.find(link.targetNode);
                if(from == nodeIndexById.end() || to == nodeIndexById.end()){
                    continue;
                }
                if(nodes[from->second].outputPorts.empty() ||
                   !nodes[to->second].hasInput){
                    continue;
                }
                const int candidate = levels[from->second] + 1;
                if(candidate > levels[to->second]){
                    levels[to->second] = candidate;
                    changed = true;
                }
            }
            if(!changed){
                break;
            }
        }
        int maxLevel = 0;
        for(std::size_t index = 0; index < nodes.size(); ++index){
            if(nodes[index].type != NodeType::Output){
                maxLevel = std::max(maxLevel, levels[index]);
            }
        }
        for(std::size_t index = 0; index < nodes.size(); ++index){
            if(nodes[index].type == NodeType::Output){
                levels[index] = maxLevel + 1;
            }
        }
        std::unordered_map<int, std::vector<std::size_t>> byLevel;
        for(std::size_t index = 0; index < nodes.size(); ++index){
            byLevel[levels[index]].push_back(index);
        }
        for(auto& entry : byLevel){
            auto& indices = entry.second;
            std::sort(indices.begin(), indices.end());
            for(std::size_t order = 0; order < indices.size(); ++order){
                const float y = (
                    static_cast<float>(order) -
                    (static_cast<float>(indices.size()) - 1.0f) * 0.5f
                ) * kRowHeight;
                positions_[nodes[indices[order]].id] = ImVec2(
                    static_cast<float>(entry.first) * kColumnWidth,
                    y
                );
            }
        }
        autoLayoutRequested_ = false;
        fitRequested_ = true;
    }

    ImGui::BeginChild(
        "##AudioPipelineCanvas",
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

    if(fitRequested_ && !nodes.empty() &&
       canvasSize.x > 20.0f && canvasSize.y > 20.0f){
        ImVec2 minimum(
            std::numeric_limits<float>::max(),
            std::numeric_limits<float>::max()
        );
        ImVec2 maximum(
            -std::numeric_limits<float>::max(),
            -std::numeric_limits<float>::max()
        );
        for(const NodeInfo& node : nodes){
            const ImVec2 position = positions_[node.id];
            minimum.x = std::min(minimum.x, position.x);
            minimum.y = std::min(minimum.y, position.y);
            maximum.x = std::max(maximum.x, position.x + kNodeWidth);
            maximum.y = std::max(maximum.y, position.y + node.height);
        }
        const ImVec2 span = sub(maximum, minimum);
        const float margin = 26.0f;
        const float availableWidth = std::max(canvasSize.x - margin * 2.0f, 10.0f);
        const float availableHeight = std::max(canvasSize.y - margin * 2.0f, 10.0f);
        const float scale = std::min(
            availableWidth / std::max(span.x, 1.0f),
            availableHeight / std::max(span.y, 1.0f)
        );
        zoom_ = std::clamp(scale, 0.30f, 1.15f);
        panX_ = (canvasSize.x - span.x * zoom_) * 0.5f - minimum.x * zoom_;
        panY_ = (canvasSize.y - span.y * zoom_) * 0.5f - minimum.y * zoom_;
        fitRequested_ = false;
    }

    ImGui::InvisibleButton(
        "##AudioPipelineCanvasInput",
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
    const auto nodeScreenRect = [&](const NodeInfo& node,
                                    ImVec2& minimum,
                                    ImVec2& maximum){
        minimum = toScreen(positions_[node.id]);
        maximum = ImVec2(
            minimum.x + kNodeWidth * zoom_,
            minimum.y + node.height * zoom_
        );
    };
    const auto inputLocal = [](const NodeInfo& node,
                               const std::string& port){
        if(node.inputPorts.size() <= 1){
            return ImVec2(0.0f, node.height - 22.0f);
        }
        for(std::size_t index = 0; index < node.inputPorts.size(); ++index){
            if(node.inputPorts[index] == port){
                return ImVec2(
                    0.0f,
                    node.height - 22.0f - 32.0f * static_cast<float>(index)
                );
            }
        }
        return ImVec2(0.0f, node.height - 22.0f);
    };
    const auto outputLocal = [](const NodeInfo& node,
                                const std::string& port){
        if(node.outputPorts.size() <= 1){
            return ImVec2(kNodeWidth, node.height - 22.0f);
        }
        for(std::size_t index = 0; index < node.outputPorts.size(); ++index){
            if(node.outputPorts[index] == port){
                return ImVec2(
                    kNodeWidth,
                    node.height - 22.0f - 32.0f * static_cast<float>(index)
                );
            }
        }
        return ImVec2(kNodeWidth, node.height - 22.0f);
    };
    struct SocketHit {
        const NodeInfo* node = nullptr;
        bool input = false;
        std::string port;
    };
    const auto socketHitAt = [&](ImVec2 mouse,
                                 bool wantInput) -> SocketHit {
        SocketHit best;
        float bestDistance = 12.0f * std::max(zoom_, 0.65f);
        for(const NodeInfo& node : nodes){
            const auto consider = [&](ImVec2 local, const std::string& port){
                const ImVec2 screen = toScreen(
                    add(positions_[node.id], local)
                );
                const float dx = mouse.x - screen.x;
                const float dy = mouse.y - screen.y;
                const float distance = std::sqrt(dx * dx + dy * dy);
                if(distance <= bestDistance){
                    bestDistance = distance;
                    best.node = &node;
                    best.input = wantInput;
                    best.port = port;
                }
            };
            if(wantInput){
                for(const std::string& port : node.inputPorts){
                    consider(inputLocal(node, port), port);
                }
            }else{
                for(const std::string& port : node.outputPorts){
                    consider(outputLocal(node, port), port);
                }
            }
        }
        return best;
    };
    // Build the link visuals before drawing/interaction. This helper is called
    // again after node dragging so links follow nodes in the same frame.
    std::vector<LinkVisual> links;
    const auto rebuildLinks = [&](){
        links.clear();
        for(const AudioLinkData& link : project.engine.audioLinks){
            const NodeInfo* from = nullptr;
            const NodeInfo* to = nullptr;
            for(const NodeInfo& node : nodes){
                if(node.id == link.sourceNode){
                    from = &node;
                }
                if(node.id == link.targetNode){
                    to = &node;
                }
            }
            if(from == nullptr || to == nullptr){
                continue;
            }
            const bool targetPortExists = std::find(
                to->inputPorts.begin(),
                to->inputPorts.end(),
                link.targetPort
            ) != to->inputPorts.end();
            const bool sourcePortExists = std::find(
                from->outputPorts.begin(),
                from->outputPorts.end(),
                link.sourcePort
            ) != from->outputPorts.end();
            LinkVisual visual;
            visual.from = link.sourceNode;
            visual.to = link.targetNode;
            visual.fromPort = link.sourcePort;
            visual.toPort = link.targetPort;
            visual.invalidPort = !sourcePortExists || !targetPortExists;
            visual.p0 = toScreen(
                add(
                    positions_[from->id],
                    outputLocal(*from, link.sourcePort)
                )
            );
            visual.p3 = toScreen(
                add(positions_[to->id], inputLocal(*to, link.targetPort))
            );
            makeLinkCurve(visual.p0, visual.p3, zoom_, visual);
            links.push_back(std::move(visual));
        }
    };
    rebuildLinks();

    const auto findLinkAt = [&](ImVec2 mouse) -> const LinkVisual* {
        const LinkVisual* best = nullptr;
        float bestDistance = std::max(7.0f, 8.0f * zoom_);
        for(const LinkVisual& visual : links){
            const float distance = cubicDistance(visual, mouse);
            if(distance <= bestDistance){
                bestDistance = distance;
                best = &visual;
            }
        }
        return best;
    };
    const auto findNodeAt = [&](ImVec2 mouse) -> const NodeInfo* {
        for(auto it = nodes.rbegin(); it != nodes.rend(); ++it){
            ImVec2 minimum;
            ImVec2 maximum;
            nodeScreenRect(*it, minimum, maximum);
            if(pointInRect(mouse, minimum, maximum)){
                return &*it;
            }
        }
        return nullptr;
    };
    const auto connectionBlocked = [&](int fromId,
                                       const std::string& fromPort,
                                       int toId,
                                       const std::string& toPort) -> std::string {
        if(fromId == toId){
            return Strings::getString("engineg.audio.graph.error.self");
        }
        for(const AudioLinkData& link : project.engine.audioLinks){
            if(link.targetNode == toId && link.targetPort == toPort){
                // The dragged output's old link is replaced below, so it
                // does not block reconnecting that same output port.
                if(link.sourceNode == fromId &&
                   link.sourcePort == fromPort){
                    continue;
                }
                return Strings::getString(
                    "engineg.audio.graph.error.input_used"
                );
            }
        }
        // Reject cycles: to -> ... -> from would close a loop.
        std::unordered_set<int> visited;
        std::vector<int> pending;
        pending.push_back(toId);
        while(!pending.empty()){
            const int current = pending.back();
            pending.pop_back();
            if(current == fromId){
                return Strings::getString("engineg.audio.graph.error.cycle");
            }
            if(!visited.insert(current).second){
                continue;
            }
            for(const AudioLinkData& link : project.engine.audioLinks){
                if(link.sourceNode == current){
                    pending.push_back(link.targetNode);
                }
            }
        }
        return {};
    };
    const auto removeLink = [&](int fromId,
                                const std::string& fromPort,
                                int toId,
                                const std::string& toPort) -> bool {
        auto& linksRef = project.engine.audioLinks;
        const std::size_t before = linksRef.size();
        linksRef.erase(
            std::remove_if(
                linksRef.begin(),
                linksRef.end(),
                [&](const AudioLinkData& link){
                    return link.sourceNode == fromId &&
                        link.sourcePort == fromPort &&
                        link.targetNode == toId &&
                        link.targetPort == toPort;
                }
            ),
            linksRef.end()
        );
        return linksRef.size() != before;
    };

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
        const SocketHit inputHit = socketHitAt(io.MousePos, true);
        const SocketHit outputHit = socketHitAt(io.MousePos, false);
        const SocketHit* chosen = outputHit.node != nullptr
            ? &outputHit
            : (inputHit.node != nullptr ? &inputHit : nullptr);
        if(chosen != nullptr){
            selectedNodeId_ = chosen->node->id;
            selectedLink_ = LinkSelection{};
            linkDragging_ = true;
            linkSourceNodeId_ = chosen->node->id;
            linkSourceIsInput_ = chosen->input;
            linkSourcePort_ = chosen->port;
            lastActionError_.clear();
        }else{
            const NodeInfo* hitNode = findNodeAt(io.MousePos);
            if(hitNode != nullptr){
                selectedNodeId_ = hitNode->id;
                selectedLink_ = LinkSelection{};
                draggingNodeId_ = hitNode->id;
                dragGraphOffset_ = sub(
                    toGraph(io.MousePos),
                    positions_[hitNode->id]
                );
                lastActionError_.clear();
            }else{
                const LinkVisual* hitLink = findLinkAt(io.MousePos);
                if(hitLink != nullptr){
                    selectedLink_.valid = true;
                    selectedLink_.from = hitLink->from;
                    selectedLink_.fromPort = hitLink->fromPort;
                    selectedLink_.to = hitLink->to;
                    selectedLink_.toPort = hitLink->toPort;
                    selectedNodeId_ = 0;
                }else{
                    selectedNodeId_ = 0;
                    selectedLink_ = LinkSelection{};
                }
            }
        }
    }

    bool openContextMenu = false;
    if(ImGui::IsMouseClicked(ImGuiMouseButton_Right) && canvasHovered){
        const NodeInfo* hitNode = findNodeAt(io.MousePos);
        const LinkVisual* hitLink = hitNode == nullptr
            ? findLinkAt(io.MousePos) : nullptr;
        if(hitLink != nullptr){
            if(removeLink(hitLink->from, hitLink->fromPort, hitLink->to, hitLink->toPort)){
                if(selectedLink_.valid &&
                   selectedLink_.from == hitLink->from &&
                   selectedLink_.fromPort == hitLink->fromPort &&
                   selectedLink_.to == hitLink->to &&
                   selectedLink_.toPort == hitLink->toPort){
                    selectedLink_ = LinkSelection{};
                }
                onModified();
            }
        }else{
            if(hitNode != nullptr){
                selectedNodeId_ = hitNode->id;
                selectedLink_ = LinkSelection{};
            }
            contextGraphPosition_ = toGraph(io.MousePos);
            openContextMenu = true;
        }
    }
    if(openContextMenu){
        ImGui::OpenPopup("##AudioPipelineContext");
    }
    if(ImGui::BeginPopup("##AudioPipelineContext")){
        const auto addTool = [&](const std::string& type){
            int newId = kFirstAudioEffectNodeId;
            bool used = true;
            while(used){
                used = false;
                for(const AudioToolData& tool : project.engine.audioTools){
                    if(tool.id == newId){
                        used = true;
                        break;
                    }
                }
                if(used){
                    --newId;
                }
            }
            AudioToolData tool;
            tool.id = newId;
            tool.effect.type = type;
            tool.effect.params = defaultEffectParams(type);
            project.engine.audioTools.push_back(std::move(tool));
            positions_[newId] = ImVec2(
                contextGraphPosition_.x - kNodeWidth * 0.5f,
                contextGraphPosition_.y - 40.0f
            );
            selectedNodeId_ = newId;
            selectedLink_ = LinkSelection{};
            lastActionError_.clear();
            onModified();
        };
        if(ImGui::BeginMenu(
               Strings::getString(
                   "engineg.audio.graph.context.add_fixed_input"
               ).c_str()
           )){
            for(const std::string& type : audioGraphFixedInputTypeNames()){
                if(ImGui::MenuItem(toolTypeLabel(type).c_str())){
                    addTool(type);
                }
            }
            ImGui::EndMenu();
        }
        if(ImGui::BeginMenu(
               Strings::getString(
                   "engineg.audio.graph.context.add_effect"
               ).c_str()
           )){
            for(const std::string& type : audioGraphToolTypeNames()){
                if(ImGui::MenuItem(toolTypeLabel(type).c_str())){
                    addTool(type);
                }
            }
            ImGui::EndMenu();
        }
        if(selectedLink_.valid &&
           ImGui::MenuItem(
               Strings::getString("engineg.audio.graph.disconnect").c_str()
           )){
            if(removeLink(selectedLink_.from, selectedLink_.fromPort, selectedLink_.to, selectedLink_.toPort)){
                selectedLink_ = LinkSelection{};
                onModified();
            }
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
        ImGui::EndPopup();
    }

    if(ImGui::IsMouseReleased(ImGuiMouseButton_Left) && linkDragging_){
        // Dragging may start from either side, like the image pipeline.
        const SocketHit oppositeHit = socketHitAt(
            io.MousePos, !linkSourceIsInput_
        );
        const NodeInfo* anchor = nullptr;
        for(const NodeInfo& node : nodes){
            if(node.id == linkSourceNodeId_){
                anchor = &node;
                break;
            }
        }
        if(oppositeHit.node != nullptr && anchor != nullptr){
            const NodeInfo* source = linkSourceIsInput_
                ? oppositeHit.node : anchor;
            const NodeInfo* target = linkSourceIsInput_
                ? anchor : oppositeHit.node;
            const std::string sourcePort = linkSourceIsInput_
                ? oppositeHit.port : linkSourcePort_;
            const std::string targetPort = linkSourceIsInput_
                ? linkSourcePort_ : oppositeHit.port;
            const AudioLinkData newLink{
                source->id, target->id, sourcePort, targetPort
            };
            bool identical = false;
            for(const AudioLinkData& link : project.engine.audioLinks){
                if(link.sourceNode == newLink.sourceNode &&
                   link.sourcePort == newLink.sourcePort &&
                   link.targetNode == newLink.targetNode &&
                   link.targetPort == newLink.targetPort){
                    identical = true;
                    break;
                }
            }
            if(identical){
                lastActionError_.clear();
            }else{
                const std::string blocked = connectionBlocked(
                    source->id, sourcePort, target->id, targetPort
                );
                if(!blocked.empty()){
                    lastActionError_ = blocked;
                }else{
                    // Reconnecting an output port replaces its previous link;
                    // branching still requires an explicit Copy node.
                    auto& linkRefs = project.engine.audioLinks;
                    linkRefs.erase(
                        std::remove_if(
                            linkRefs.begin(),
                            linkRefs.end(),
                            [&](const AudioLinkData& link){
                                return link.sourceNode == source->id &&
                                    link.sourcePort == sourcePort;
                            }
                        ),
                        linkRefs.end()
                    );
                    project.engine.audioLinks.push_back(newLink);
                    lastActionError_.clear();
                    onModified();
                }
            }
        }
        linkDragging_ = false;
        linkSourceNodeId_ = 0;
        linkSourceIsInput_ = false;
        linkSourcePort_.clear();
    }

    if(draggingNodeId_ != 0){
        if(ImGui::IsMouseDown(ImGuiMouseButton_Left)){
            positions_[draggingNodeId_] = sub(
                toGraph(io.MousePos),
                dragGraphOffset_
            );
        }
        if(ImGui::IsMouseReleased(ImGuiMouseButton_Left)){
            draggingNodeId_ = 0;
        }
    }
    rebuildLinks();

    if(ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
       !io.WantTextInput &&
       (ImGui::IsKeyPressed(ImGuiKey_Delete, false) ||
        ImGui::IsKeyPressed(ImGuiKey_Backspace, false))){
        if(selectedLink_.valid){
            if(removeLink(selectedLink_.from, selectedLink_.fromPort, selectedLink_.to, selectedLink_.toPort)){
                selectedLink_ = LinkSelection{};
                onModified();
            }
        }else if(selectedNodeId_ != 0){
            for(std::size_t index = 0;
                index < project.engine.audioTools.size();
                ++index){
                if(project.engine.audioTools[index].id != selectedNodeId_){
                    continue;
                }
                const int removedId = selectedNodeId_;
                project.engine.audioTools.erase(
                    project.engine.audioTools.begin() +
                    static_cast<std::ptrdiff_t>(index)
                );
                auto& linkRefs = project.engine.audioLinks;
                linkRefs.erase(
                    std::remove_if(
                        linkRefs.begin(),
                        linkRefs.end(),
                        [&](const AudioLinkData& link){
                            return link.sourceNode == removedId ||
                                link.targetNode == removedId;
                        }
                    ),
                    linkRefs.end()
                );
                positions_.erase(removedId);
                selectedNodeId_ = 0;
                lastActionError_.clear();
                onModified();
                break;
            }
        }
    }

    // Draw links.
    drawList->PushClipRect(canvasMin, canvasMax, true);
    for(const LinkVisual& visual : links){
        const bool selected = selectedLink_.valid &&
            selectedLink_.from == visual.from &&
            selectedLink_.fromPort == visual.fromPort &&
            selectedLink_.to == visual.to &&
            selectedLink_.toPort == visual.toPort;
        const ImU32 color = selected
            ? kSelectedLinkColor
            : (visual.invalidPort
                ? IM_COL32(196, 84, 84, 255)
                : kLinkColor);
        drawList->AddBezierCubic(
            visual.p0,
            visual.p1,
            visual.p2,
            visual.p3,
            color,
            selected ? 2.6f : 1.8f
        );
        const ImVec2 tip = cubicPoint(visual, 0.985f);
        const ImVec2 beforeTip = cubicPoint(visual, 0.93f);
        ImVec2 direction = sub(tip, beforeTip);
        const float length = std::sqrt(
            direction.x * direction.x + direction.y * direction.y
        );
        if(length > 1.0e-4f){
            direction.x /= length;
            direction.y /= length;
            const ImVec2 normal(-direction.y, direction.x);
            const float size = (selected ? 8.5f : 6.5f) *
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
    }
    if(linkDragging_){
        const NodeInfo* source = nullptr;
        for(const NodeInfo& node : nodes){
            if(node.id == linkSourceNodeId_){
                source = &node;
                break;
            }
        }
        if(source != nullptr){
            LinkVisual preview;
            preview.p0 = toScreen(
                add(
                    positions_[source->id],
                    linkSourceIsInput_
                        ? inputLocal(*source, linkSourcePort_)
                        : outputLocal(*source, linkSourcePort_)
                )
            );
            preview.p3 = io.MousePos;
            makeLinkCurve(preview.p0, preview.p3, zoom_, preview);
            drawList->AddBezierCubic(
                preview.p0,
                preview.p1,
                preview.p2,
                preview.p3,
                kLinkColor,
                2.0f
            );
        }
    }
    drawList->PopClipRect();

    // Draw nodes.
    for(const NodeInfo& node : nodes){
        const ImVec2 minimum = toScreen(positions_[node.id]);
        const ImVec2 maximum(
            minimum.x + kNodeWidth * zoom_,
            minimum.y + node.height * zoom_
        );
        const bool selected = selectedNodeId_ == node.id;
        const float corner = 8.0f * std::max(zoom_, 0.65f);
        drawList->AddRectFilled(
            ImVec2(minimum.x + 3.0f, minimum.y + 4.0f),
            ImVec2(maximum.x + 3.0f, maximum.y + 4.0f),
            IM_COL32(0, 0, 0, 90),
            corner
        );
        drawList->AddRectFilled(
            minimum,
            maximum,
            kNodeBodyFill,
            corner
        );
        drawList->AddRectFilled(
            minimum,
            ImVec2(maximum.x, minimum.y + kHeaderHeight * zoom_),
            headerColor(node.type),
            corner,
            ImDrawFlags_RoundCornersTop
        );
        drawList->AddRect(
            minimum,
            maximum,
            selected ? kNodeBorderSelected : kNodeBorder,
            corner,
            0,
            selected ? 2.2f : 1.0f
        );
        drawList->PushClipRect(minimum, maximum, true);
        drawText(
            drawList,
            ImVec2(minimum.x + 10.0f * zoom_, minimum.y + 5.0f * zoom_),
            kText,
            node.title,
            14.0f * zoom_
        );
        const float kindSize = 10.5f * zoom_;
        const float detailSize = 10.5f * zoom_;
        drawText(
            drawList,
            ImVec2(minimum.x + 12.0f * zoom_, minimum.y + 32.0f * zoom_),
            kTextValue,
            node.kindLabel,
            kindSize
        );
        drawText(
            drawList,
            ImVec2(minimum.x + 12.0f * zoom_, minimum.y + 50.0f * zoom_),
            kTextDim,
            node.detail,
            detailSize
        );
        if(node.eqNode && node.toolIndex >= 0 &&
           node.toolIndex <
               static_cast<int>(project.engine.audioTools.size())){
            const AudioToolData& eqToolData =
                project.engine.audioTools[
                    static_cast<std::size_t>(node.toolIndex)
                ];
            const AudioEffectConfig& effect = eqToolData.effect;
            const ImVec2 plotMin(
                minimum.x + 38.0f * zoom_,
                minimum.y + 70.0f * zoom_
            );
            const ImVec2 plotMax(
                maximum.x - 10.0f * zoom_,
                minimum.y + (node.height - 58.0f) * zoom_
            );
            if(plotMax.x > plotMin.x && plotMax.y > plotMin.y){
                const float plotWidth = plotMax.x - plotMin.x;
                const float plotHeight = plotMax.y - plotMin.y;
                const float axisFont = 8.0f * std::max(zoom_, 0.7f);
                const float centerY = (plotMin.y + plotMax.y) * 0.5f;
                const auto eqFreqToX = [&](double frequency){
                    const double t = std::clamp(
                        (std::log10(std::clamp(frequency, 20.0, 20000.0)) -
                         std::log10(20.0)) / 3.0,
                        0.0,
                        1.0
                    );
                    return plotMin.x + static_cast<float>(t) * plotWidth;
                };
                const auto eqDbToY = [&](double db){
                    return centerY -
                        static_cast<float>(db / 18.0) * plotHeight * 0.5f;
                };
                const float corner =
                    3.0f * std::max(zoom_, 0.65f);
                drawList->AddRectFilled(
                    plotMin, plotMax, IM_COL32(20, 24, 30, 255), corner
                );
                drawList->AddRect(
                    plotMin, plotMax, IM_COL32(70, 80, 95, 255), corner
                );
                for(int db = -18; db <= 18; db += 9){
                    const float y = eqDbToY(static_cast<double>(db));
                    drawList->AddLine(
                        ImVec2(plotMin.x, y),
                        ImVec2(plotMax.x, y),
                        db == 0 ? IM_COL32(80, 90, 105, 255)
                                : IM_COL32(42, 48, 58, 255),
                        db == 0 ? std::max(1.0f, 1.2f * zoom_) : 1.0f
                    );
                    drawList->AddLine(
                        ImVec2(plotMin.x - 3.0f * zoom_, y),
                        ImVec2(plotMin.x, y),
                        IM_COL32(145, 153, 166, 255)
                    );
                    char label[16];
                    if(db > 0){
                        std::snprintf(label, sizeof(label), "+%d", db);
                    }else{
                        std::snprintf(label, sizeof(label), "%d", db);
                    }
                    const float labelWidth = ImGui::GetFont()->CalcTextSizeA(
                        axisFont,
                        std::numeric_limits<float>::max(),
                        0.0f,
                        label
                    ).x;
                    drawList->AddText(
                        ImGui::GetFont(),
                        axisFont,
                        ImVec2(
                            plotMin.x - 5.0f * zoom_ - labelWidth,
                            y - axisFont * 0.5f
                        ),
                        IM_COL32(145, 153, 166, 255),
                        label
                    );
                }
                const double miniGridFrequencies[] = {
                    20.0, 50.0, 100.0, 200.0, 500.0, 1000.0,
                    2000.0, 5000.0, 10000.0, 20000.0
                };
                for(const double frequency : miniGridFrequencies){
                    const float x = eqFreqToX(frequency);
                    drawList->AddLine(
                        ImVec2(x, plotMin.y),
                        ImVec2(x, plotMax.y),
                        IM_COL32(42, 48, 58, 255)
                    );
                    drawList->AddLine(
                        ImVec2(x, plotMax.y),
                        ImVec2(x, plotMax.y + 3.0f * zoom_),
                        IM_COL32(145, 153, 166, 255)
                    );
                    const bool majorLabel =
                        frequency == 20.0 || frequency == 100.0 ||
                        frequency == 1000.0 || frequency == 10000.0 ||
                        frequency == 20000.0;
                    if(!majorLabel){
                        continue;
                    }
                    char label[24];
                    if(frequency >= 1000.0){
                        std::snprintf(
                            label, sizeof(label), "%.0fk", frequency / 1000.0
                        );
                    }else{
                        std::snprintf(label, sizeof(label), "%.0f", frequency);
                    }
                    const float labelWidth = ImGui::GetFont()->CalcTextSizeA(
                        axisFont,
                        std::numeric_limits<float>::max(),
                        0.0f,
                        label
                    ).x;
                    float labelX = x - labelWidth * 0.5f;
                    labelX = std::clamp(
                        labelX,
                        minimum.x + 5.0f * zoom_,
                        maximum.x - labelWidth - 5.0f * zoom_
                    );
                    drawList->AddText(
                        ImGui::GetFont(),
                        axisFont,
                        ImVec2(labelX, plotMax.y + 4.0f * zoom_),
                        IM_COL32(145, 153, 166, 255),
                        label
                    );
                }
                constexpr int kMiniSamples = 64;
                ImVec2 previous{};
                for(int sample = 0; sample <= kMiniSamples; ++sample){
                    const double t =
                        static_cast<double>(sample) /
                        static_cast<double>(kMiniSamples);
                    const double frequency =
                        20.0 * std::pow(1000.0, t);
                    const double db = std::clamp(
                        !eqToolData.eqCurve.empty()
                            ? audioEqCurveGainDb(
                                  eqToolData.eqCurve, frequency
                              )
                            : audioEqGainDb(effect, frequency),
                        -18.0,
                        18.0
                    );
                    const ImVec2 current(
                        plotMin.x + static_cast<float>(t) * plotWidth,
                        eqDbToY(db)
                    );
                    if(sample > 0){
                        drawList->AddLine(
                            previous,
                            current,
                            IM_COL32(200, 235, 255, 255),
                            std::max(1.0f, 1.8f * zoom_)
                        );
                    }
                    previous = current;
                }
                const float dotRadius = 2.2f * std::max(zoom_, 0.65f);
                if(!eqToolData.eqCurve.empty()){
                    for(const AudioEqPointData& curvePoint :
                        eqToolData.eqCurve){
                        const ImVec2 point(
                            eqFreqToX(curvePoint.frequency),
                            eqDbToY(std::clamp(
                                curvePoint.gainDb, -18.0, 18.0
                            ))
                        );
                        drawList->AddCircleFilled(
                            point, dotRadius, IM_COL32(245, 210, 95, 255)
                        );
                    }
                }
            }
        }
        const float portFontSize = 9.5f * zoom_;
        for(std::size_t portIndex = 0;
            portIndex < node.inputPorts.size();
            ++portIndex){
            const std::string label = node.inputPorts.size() <= 1
                ? Strings::getString("engineg.audio.graph.port_in")
                : Strings::getString(
                      portIndex == 0
                          ? "engineg.audio.graph.port_in_1"
                          : "engineg.audio.graph.port_in_2"
                  );
            const float labelY = minimum.y + (
                node.height - 30.0f -
                32.0f * static_cast<float>(portIndex)
            ) * zoom_;
            drawText(
                drawList,
                ImVec2(minimum.x + 10.0f * zoom_, labelY),
                kTextDim,
                label,
                portFontSize
            );
        }
        if(!node.outputPorts.empty()){
            const std::string outLabel = Strings::getString(
                "engineg.audio.graph.port_out"
            );
            for(std::size_t portIndex = 0;
                portIndex < node.outputPorts.size();
                ++portIndex){
                const std::string label =
                    node.type == NodeType::Source2D &&
                    node.outputPorts.size() > 1
                        ? Strings::getString(
<<<<<<< HEAD
                              node.outputPorts[portIndex] == "outL"
=======
                              portIndex == 0
>>>>>>> 9449ab5ff60fc86edcd44f1e7d1a5603fcede5f4
                                  ? "engineg.audio.graph.port_out_l"
                                  : "engineg.audio.graph.port_out_r"
                          )
                        : (node.outputPorts.size() <= 1
                            ? outLabel
                            : Strings::getString(
                                  portIndex == 0
                                      ? "engineg.audio.graph.port_out_1"
                                      : "engineg.audio.graph.port_out_2"
                              ));
                const float labelY = minimum.y + (
                    node.height - 30.0f -
                    32.0f * static_cast<float>(portIndex)
                ) * zoom_;
                const float outWidth = ImGui::GetFont()->CalcTextSizeA(
                    portFontSize,
                    std::numeric_limits<float>::max(),
                    0.0f,
                    label.c_str()
                ).x;
                drawText(
                    drawList,
                    ImVec2(maximum.x - outWidth - 10.0f * zoom_, labelY),
                    kTextDim,
                    label,
                    portFontSize
                );
            }
        }
        drawList->PopClipRect();

        const auto drawSocket = [&](ImVec2 local, ImU32 color){
            const ImVec2 center = toScreen(add(positions_[node.id], local));
            const float radius = 5.2f * std::max(zoom_, 0.65f);
            drawList->AddCircleFilled(
                center,
                radius + 2.0f,
                IM_COL32(20, 24, 30, 255)
            );
            drawList->AddCircleFilled(center, radius, color);
            drawList->AddCircle(
                center,
                radius,
                IM_COL32(15, 18, 22, 255),
                0,
                1.2f
            );
        };
        for(const std::string& port : node.inputPorts){
            drawSocket(inputLocal(node, port), kInputSocketColor);
        }
        for(const std::string& port : node.outputPorts){
            drawSocket(outputLocal(node, port), kOutputSocketColor);
        }
    }

    ImGui::EndChild();
}

} // namespace editor
