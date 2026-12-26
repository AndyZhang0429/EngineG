#ifndef EDITOR_PANELS_AUDIOPIPELINEGRAPHPANEL_HPP
#define EDITOR_PANELS_AUDIOPIPELINEGRAPHPANEL_HPP

#include "editor/project/ProjectData.hpp"

#include <imgui.h>

#include <functional>
#include <string>
#include <unordered_map>

namespace editor {

// Node view for the project's audio pipeline, mirroring the image pipeline
// editor. Scene objects expose one mono source node per audio component,
// project audio tools are processing nodes, and the two channel nodes are the
// final outputs. Links are stored in engine.json (audioTools/audioLinks).
class AudioPipelineGraphPanel {
    public:
        using ModifiedCallback = std::function<void()>;

        void draw(Project& project, const ModifiedCallback& onModified);
        void reset();
        void requestAutoLayout(){ autoLayoutRequested_ = true; }
        void requestFit(){ fitRequested_ = true; }

    private:
        struct LinkSelection {
            bool valid = false;
            int from = 0;
            int to = 0;
            std::string fromPort;
            std::string toPort;
        };

        std::unordered_map<int, ImVec2> positions_;
        float panX_ = 0.0f;
        float panY_ = 0.0f;
        float zoom_ = 1.0f;
        float lastCanvasWidth_ = 0.0f;
        float lastCanvasHeight_ = 0.0f;
        bool autoLayoutRequested_ = true;
        bool fitRequested_ = true;

        int selectedNodeId_ = 0;
        LinkSelection selectedLink_;
        int draggingNodeId_ = 0;
        ImVec2 dragGraphOffset_{0.0f, 0.0f};
        ImVec2 contextGraphPosition_{0.0f, 0.0f};
        bool linkDragging_ = false;
        int linkSourceNodeId_ = 0;
        bool linkSourceIsInput_ = false;
        std::string linkSourcePort_;
        int eqCurveToolId_ = 0;
        int eqCurveDragPoint_ = -1;
        int eqSelectedPoint_ = -1;
        bool eqDrawMode_ = false;
        bool openEqCurvePopup_ = false;
        std::string lastActionError_;
};

} // namespace editor

#endif
