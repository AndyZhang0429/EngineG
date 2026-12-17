#ifndef EDITOR_PANELS_PIPELINEGRAPHPANEL_HPP
#define EDITOR_PANELS_PIPELINEGRAPHPANEL_HPP

#include "editor/project/ProjectData.hpp"
#include "editor/pipeline/PipelineModel.hpp"

#include <imgui.h>

#include <functional>
#include <string>
#include <unordered_map>

namespace editor {

// Blender-like node view for the project pipeline. Each node shows its static
// properties separately from its typed dynamic ports; image links are
// unidirectional (camera output -> canvas input) and carry no fixed size.
class PipelineGraphPanel {
    public:
        using ModifiedCallback = std::function<void()>;

        void draw(
            Project& project,
            int& selectedObjectId,
            const ModifiedCallback& onModified
        );

        void reset();

    private:
        std::unordered_map<int, ImVec2> positions_;
        float panX_ = 0.0f;
        float panY_ = 0.0f;
        float zoom_ = 1.0f;
        float lastCanvasWidth_ = 0.0f;
        float lastCanvasHeight_ = 0.0f;
        bool autoLayoutRequested_ = true;
        bool fitRequested_ = true;

        int selectedNodeId_ = 0;
        int selectedPipeId_ = 0;
        int draggingNodeId_ = 0;
        ImVec2 dragGraphOffset_{0.0f, 0.0f};
        ImVec2 contextGraphPosition_{0.0f, 0.0f};

        int linkSourceNodeId_ = 0;
        std::string linkSourcePort_;
        bool linkSourceIsInput_ = false;
        PipelinePortKind linkSourceKind_ = PipelinePortKind::Image;
        std::string lastActionError_;
    };

} // namespace editor

#endif
