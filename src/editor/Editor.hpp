#ifndef EDITOR_EDITOR_HPP
#define EDITOR_EDITOR_HPP

#include "project/ProjectSession.hpp"
#include "preview/GamePreviewWorld.hpp"
#include "preview/PreviewWorld.hpp"

#include <engine/Engine.hpp>

#include <vulkan/vulkan.h>

#include <glm/glm.hpp>
#include <platform/EngineGPlatform.hpp>

#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

namespace editor {

struct BuildJob;

class EditorApp {
    public:
        explicit EditorApp(const std::filesystem::path& initialProject = {});
        ~EditorApp();

        EditorApp(const EditorApp&) = delete;
        EditorApp& operator=(const EditorApp&) = delete;

        int run();

    private:
        enum class PendingAction {
            None,
            NewProject,
            OpenProject,
            CloseProject,
            Quit
        };

        enum class PreviewMode {
            Scene,
            Game
        };

        enum class TransformTool {
            View,
            Move,
            Rotate,
            Scale
        };

        void initImGui();
        void shutdownImGui();

        void drawUi();
        void drawMenuBar();
        void drawWelcome();
        void drawDockSpaceAndPanels();
        void drawObjectsPanel();
        void drawInspectorPanel();
        void drawProjectPanel();
        void drawScenePanel();
        void drawGamePanel();
        void drawModals();
        void drawNewProjectModal();
        void drawOpenProjectModal();
        void drawRenameModal();
        void drawDeleteModal();
        void drawDiscardModal();
        void drawMessageModal();
        void drawFolderPickerModal();
        void drawBuildModal();

        void requestAction(PendingAction action);
        void executeAction(PendingAction action);
        void prepareNewProjectForm();
        void createProjectFromForm();
        void openProjectFromForm();
        void onProjectLoaded();
        bool saveProject();
        void closeProject();
        void scheduleMessage(const std::string& title, const std::string& body);
        void updateWindowTitle();
        void generateProjectCode();
        void buildProject();
        void beginBuild(bool startRuntime);
        void pollBuildJob();
        bool activateGameRuntime(std::string& error);
        void stopGameRuntime();
        void serviceIncrementalCodegen();
        bool generatedCodeMissing() const;
        void openFolderPicker(
            bool forOpenProject,
            const std::string& startPath
        );
        void refreshFolderPicker();
        void updateEditorCamera(double deltaSeconds);
        bool updateTransformGizmo(
            float contentX,
            float contentY,
            float contentWidth,
            float contentHeight
        );
        void applyGizmoDrag(
            float contentX,
            float contentY,
            float contentWidth,
            float contentHeight
        );
        void endGizmoDrag();
        bool selectedObjectWorld(
            glm::mat4& world,
            glm::mat4& parentWorld
        ) const;
        void syncPreview();
        void resetEditorCamera();
        std::string previewSignature() const;
        std::string gamePreviewSignature() const;

        void addObjectFromPreset();
        void duplicateSelectedObject();
        void requestRenameSelected();
        void requestDeleteSelected();
        void performRename();
        void performDelete();
        void drawObjectNode(int id, std::unordered_set<int>& visited);
        void deleteSubtree(int id);
        void collectSubtreeIds(int id, std::unordered_set<int>& ids) const;
        int duplicateSubtree(int sourceId, int parentId);

        bool isRootObject(int id) const;
        ObjectData* selectedObject();
        const ObjectData* selectedObject() const;
        std::string uniqueClassName(const std::string& base) const;
        void ensureSelection();
        void markModified();
        void markObjectModified(int objectId);
        void markStructureModified();
        void refreshValidation();
        void setStatus(const std::string& text);

        void loadEditorState();
        void saveEditorState();
        void rememberProject(const std::filesystem::path& path);

        // Engine keeps borrowed pointers to the preview roots, so both preview
        // worlds must be declared before engine_ and outlive it.
        PreviewWorld scenePreview_;
        GamePreviewWorld gamePreview_;
        Engine engine_;
        ProjectSession session_;

        VkDescriptorPool imguiDescriptorPool_ = VK_NULL_HANDLE;
        VkRenderPass imguiRenderPass_ = VK_NULL_HANDLE;
        bool imguiContextCreated_ = false;
        bool imguiPlatformInitialized_ = false;
        bool imguiVulkanInitialized_ = false;
        bool imguiReady_ = false;
        bool skipOverlay_ = false;

        bool quitRequested_ = false;
        bool windowCloseRequested_ = false;

        int selectedObjectId_ = 0;
        bool layoutPending_ = false;
        bool modified_ = false;
        bool validationDirty_ = false;
        std::string sceneSignature_ = "<uninitialized>";
        std::string gameSignature_ = "<uninitialized>";
        PreviewMode activePreviewMode_ = PreviewMode::Scene;
        PreviewMode displayedPreviewMode_ = PreviewMode::Scene;
        bool gameRunning_ = false;
        bool runtimeActive_ = false;
        bool gameStopRequested_ = false;
        engineg::platform::RuntimeLibrary runtimeLibrary_;
        void* runtimeState_ = nullptr;
        BasicObject* runtimeRoot3D_ = nullptr;
        BasicObject2D* runtimeRoot2D_ = nullptr;
        std::filesystem::path runtimePreviousCwd_;
        std::shared_ptr<BuildJob> buildJob_;
        std::thread buildThread_;
        bool buildPopupRequested_ = false;
        std::unordered_set<int> codegenDirtyObjects_;
        bool codegenFullDirty_ = false;
        bool codegenFailed_ = false;
        std::string codegenError_;
        int lastCodegenSelectionId_ = 0;
        float sceneViewport_[4] = {0.0f, 0.0f, 1.0f, 1.0f};
        float gameViewport_[4] = {0.0f, 0.0f, 1.0f, 1.0f};
        bool sceneViewportHovered_ = false;
        bool sceneViewportFocused_ = false;
        bool sceneViewportActive_ = false;
        bool gameTabSelected_ = false;
        bool sceneTabSelected_ = false;
        bool focusScenePending_ = false;
        bool focusGamePending_ = false;
        bool sceneLeftDragActive_ = false;
        bool sceneLeftDragging_ = false;
        float sceneLeftTravel_ = 0.0f;
        bool sceneOrbitHasLast_ = false;
        double sceneOrbitLastX_ = 0.0;
        double sceneOrbitLastY_ = 0.0;
        float cameraYaw_ = 0.0f;
        float cameraPitch_ = -0.2617994f;
        TransformTool activeTool_ = TransformTool::Move;
        TransformTool gizmoDragTool_ = TransformTool::Move;
        bool gizmoDragging_ = false;
        int gizmoDragObjectId_ = 0;
        // Handle codes: 0/1/2 = X/Y/Z axis, 3/4/5 = plane with normal X/Y/Z,
        // 6 = uniform-scale center handle.
        int gizmoDragHandle_ = -1;
        int gizmoHoverHandle_ = -1;
        float gizmoDragStartMouse_[2] = {0.0f, 0.0f};
        float gizmoAxisScreen_[2] = {1.0f, 0.0f};
        float gizmoAxisPixels_ = 1.0f;
        glm::vec3 gizmoStartCenter_{0.0f};
        glm::vec3 gizmoAxisWorld_{1.0f, 0.0f, 0.0f};
        glm::vec3 gizmoStartPlaneHit_{0.0f};
        glm::mat4 gizmoStartParentWorld_{1.0f};
        TransformData gizmoStartTransform_{};
        ValidationResult validation_;
        std::string statusText_;
        std::string buildLog_;
        std::string modalError_;
        std::string messageTitle_;
        std::string messageBody_;
        bool messageRequested_ = false;
        bool newProjectPopupRequested_ = false;
        bool openProjectPopupRequested_ = false;
        bool renamePopupRequested_ = false;
        bool deletePopupRequested_ = false;
        bool discardPopupRequested_ = false;
        PendingAction discardAction_ = PendingAction::None;
        PendingAction deferredAction_ = PendingAction::None;
        int renameCandidateId_ = 0;
        int deleteCandidateId_ = 0;
        char renameBuffer_[256] = {};

        char projectName_[128] = {};
        char projectTarget_[128] = {};
        char projectParent_[1024] = {};
        char projectWindowTitle_[256] = {};
        int projectWindowWidth_ = 1600;
        int projectWindowHeight_ = 900;
        char openProjectPath_[1024] = {};
        int newObjectPreset_ = 0;
        bool folderPickerRequested_ = false;
        bool folderPickerForOpenProject_ = false;
        char folderPickerPath_[1024] = {};
        std::vector<std::string> folderPickerEntries_;
        bool folderPickerNeedsRefresh_ = true;
        std::string folderPickerError_;

        std::vector<std::string> recentProjects_;
};

} // namespace editor

#endif
