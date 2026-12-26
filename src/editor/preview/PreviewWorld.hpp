#ifndef EDITOR_PREVIEW_PREVIEWWORLD_HPP
#define EDITOR_PREVIEW_PREVIEWWORLD_HPP

#include "editor/project/ProjectData.hpp"

#include <engine/objects/BasicObject.hpp>
#include <engine/objects/BasicObject2D.hpp>
#include <engine/objects/Canvas.hpp>
#include <engine/objects/GraphicPipe.hpp>
#include <engine/objects/properties/Camera.hpp>
#include <engine/objects/properties/GraphicPipeInput.hpp>

#include <filesystem>
#include <glm/glm.hpp>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace editor {

// The editor-owned free camera. It is the only camera in the scene preview;
// project CameraProp objects are deliberately rendered as plain groups.
class EditorCamera3D final :
    public BasicObject,
    registerProperty(CameraProp),
    registerProperty(GraphicPipeInputProp) {
    public:
        EditorCamera3D();
};

class PreviewViewportCanvas2D final : public BasicObject2D, registerProperty(CanvasProp) {
};

// Stable preview roots plus the generic prototype objects derived from the
// project's 3D object tree. Scene preview ignores project cameras and all 2D
// content, and always uses the default mesh shader.
class PreviewWorld {
    public:
        PreviewWorld();

        BasicObject* root3D(){
            return &root3D_;
        }

        BasicObject2D* root2D(){
            return &root2D_;
        }

        EditorCamera3D& editorCamera(){
            return editorCamera_;
        }

        // Internal 2D canvas that presents the editor camera. The editor may
        // mount it in another world's 2D root so the Scene camera can render
        // alongside a live Game view without replacing the Game world.
        BasicObject2D* viewportCanvas(){
            return &viewportCanvas_;
        }

        // Rebuilds preview nodes from scratch (mesh loading included). The
        // caller is responsible for calling Engine::reloadSceneAssets() before
        // the next render so GPU caches are rebuilt for the new node set.
        void rebuild(const Project& project, const std::filesystem::path& projectRoot);

        // Removes all project preview nodes while keeping the stable roots and
        // the editor camera.
        void clear();

        // Copies non-structural values (transforms, colors, lights, animator
        // controls) into the current preview nodes.
        void sync(const Project& project);

        // Positions the internal viewport canvas so the editor camera renders
        // only inside the Scene dock window content region (normalized to the
        // main window: x, y, width, height).
        void setViewportRect(float x, float y, float width, float height);

        // Ray-picks the nearest rendered mesh in the scene preview and returns
        // its project object id (0 when nothing was hit).
        int pickObject(
            const Project& project,
            const glm::vec3& rayOrigin,
            const glm::vec3& rayDirection,
            float& hitDistance
        ) const;

        // World-space bounds of all meshes in the object's subtree (the
        // object itself when it has a mesh). Returns false when the object
        // has no renderable mesh.
        bool computeObjectBounds(
            const Project& project,
            int objectId,
            glm::vec3& minimum,
            glm::vec3& maximum
        ) const;

        // Project object id for a 3D preview object, or 0 when it is not part
        // of this preview world.
        int objectIdFor(const BasicObject* object) const;

        // Component pointers of the audio-only preview shadows, keyed by
        // project object id. Used when the editor builds the audio node graph.
        const void* audioEmitterOwner(int objectId) const;
        const void* audioSource2DOwner(int objectId) const;
        const void* recorderOwner(int objectId) const;

        const std::string& errors() const{
            return errors_;
        }

    private:
        BasicObject root3D_;
        BasicObject2D root2D_;
        EditorCamera3D editorCamera_;
        PreviewViewportCanvas2D viewportCanvas_;
        GraphicPipe viewportPipe_;
        std::vector<std::unique_ptr<BasicObject>> objects_;
        std::unordered_map<int, BasicObject*> byId_;
        // Invisible audio-only preview children. Visual preview objects never
        // carry audio properties, so one shadow per audio component inherits
        // the owning object's world transform.
        std::unordered_map<int, BasicObject*> audioEmitterById_;
        std::unordered_map<int, BasicObject*> acousticById_;
        std::unordered_map<int, BasicObject*> recorderById_;
        std::unordered_map<int, BasicObject2D*> audioSource2DById_;
        std::vector<std::unique_ptr<BasicObject2D>> audio2DObjects_;
        struct LocalBounds {
            glm::vec3 minimum{0.0f};
            glm::vec3 maximum{0.0f};
        };
        std::unordered_map<int, LocalBounds> localBounds_;
        std::string errors_;
};

} // namespace editor

#endif
