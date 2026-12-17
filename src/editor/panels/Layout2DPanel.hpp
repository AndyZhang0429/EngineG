#ifndef EDITOR_PANELS_LAYOUT2DPANEL_HPP
#define EDITOR_PANELS_LAYOUT2DPANEL_HPP

#include "project/ProjectData.hpp"

#include <functional>

namespace editor {

// The visual 2D layout editor. It renders a normalized 2D layout in a frame
// whose aspect ratio is independent from the runtime window size, and edits
// Transform2D position/size directly with drag and resize handles.
class Layout2DPanel {
    public:
        using ModifiedCallback = std::function<void(int objectId)>;

        void draw(
            Project& project,
            int& selectedObjectId,
            const ModifiedCallback& onObjectModified
        );

        // Cancels an in-progress drag; used when the project is closed.
        void reset();

    private:
        int aspectIndex_ = 0;
        int dragObjectId_ = 0;
        int dragMode_ = 0;
        int dragHandle_ = -1;
        float dragStartMouse_[2] = {0.0f, 0.0f};
        float dragScreenRect_[4] = {0.0f, 0.0f, 1.0f, 1.0f};
        Transform2DData dragStartTransform_{};
};

} // namespace editor

#endif
