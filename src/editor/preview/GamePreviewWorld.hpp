#ifndef EDITOR_PREVIEW_GAMEPREVIEWWORLD_HPP
#define EDITOR_PREVIEW_GAMEPREVIEWWORLD_HPP

#include "editor/project/ProjectData.hpp"

#include <engine/objects/BasicObject.hpp>
#include <engine/objects/BasicObject2D.hpp>
#include <engine/objects/GraphicPipe.hpp>

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace editor {

// Generic running-preview world: project cameras, 3D meshes/lights, 2D rects/
// canvases and their pipes. 2D and camera viewport coordinates are remapped
// into the Game window content rect every frame.
class GamePreviewWorld {
    public:
        GamePreviewWorld();

        BasicObject* root3D(){
            return &root3D_;
        }

        BasicObject2D* root2D(){
            return &root2D_;
        }

        void rebuild(const Project& project, const std::filesystem::path& projectRoot);
        void clear();
        void sync(const Project& project, float x, float y, float width, float height);

        BasicObject* object3D(int projectId) const;
        BasicObject2D* object2D(int projectId) const;
        // Project object id for a 3D preview object, or 0 when it is not part
        // of this preview world.
        int objectIdFor(const BasicObject* object) const;

        const std::string& errors() const{
            return errors_;
        }

    private:
        BasicObject root3D_;
        BasicObject2D root2D_;
        std::vector<std::unique_ptr<BasicObject>> objects3D_;
        std::vector<std::unique_ptr<BasicObject2D>> objects2D_;
        std::vector<std::unique_ptr<GraphicPipe>> pipes_;
        std::vector<BasicObject2D*> viewportCanvases_;
        std::unordered_map<int, BasicObject*> byId3D_;
        std::unordered_map<int, BasicObject2D*> byId2D_;
        std::unordered_map<int, GraphicPipe*> projectPipes_;
        std::string errors_;
};

} // namespace editor

#endif
