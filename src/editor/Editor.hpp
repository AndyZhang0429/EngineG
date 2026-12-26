#ifndef EDITOR_EDITOR_HPP
#define EDITOR_EDITOR_HPP

#include "project/ProjectSession.hpp"
#include "panels/Layout2DPanel.hpp"
#include "panels/PipelineGraphPanel.hpp"
#include "preview/GamePreviewWorld.hpp"
#include "preview/PreviewWorld.hpp"
#include "build/BuildJob.hpp"
#include "Strings.hpp"

#include <engine/Engine.hpp>
#include <engine/audio/AudioPipeline.hpp>

#include <vulkan/vulkan.h>

#include <glm/glm.hpp>
#include <platform/EngineGPlatform.hpp>

#include <filesystem>
#include <array>
#include <memory>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

namespace editor {

enum class PanelShortcut {
    None = 0,
    Scene,
    Game,
    Layout2D,
    Pipeline,
    Scripts,
    Files,
    Objects,
    Inspector,
    Project,
    ResetLayout,
    Count
};

inline constexpr std::array<PanelShortcut, 10> kDefaultPanelShortcuts{
    PanelShortcut::Scene,
    PanelShortcut::Game,
    PanelShortcut::Layout2D,
    PanelShortcut::Pipeline,
    PanelShortcut::Scripts,
    PanelShortcut::Files,
    PanelShortcut::Objects,
    PanelShortcut::Inspector,
    PanelShortcut::Project,
    PanelShortcut::ResetLayout
};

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
            Game,
            Dual
        };

        enum class TransformTool {
            View,
            Move,
            Rotate,
            Scale
        };

        // ImGui backend.
        void initImGui();
        void shutdownImGui();

        // Frame composition and docking.
        void drawUi();
        void drawMenuBar();
        void drawWelcome();
        void drawDockSpaceAndPanels();

        // Panels (implementations live under panels/).
        void drawObjectsPanel();
        void drawScriptsPanel();
        void drawFileBrowserPanel();
        void drawInspectorPanel();
        void drawProjectPanel();
        void drawAudioPanel();
        void drawScenePanel();
        void drawGamePanel();
        void drawPreferencesWindow();

        // Panel-focus shortcut configuration.
        void triggerPanelShortcut(PanelShortcut action);
        void resetPanelShortcuts();
        std::string panelShortcutLabel(PanelShortcut action) const;
        std::string panelShortcutKey(PanelShortcut action) const;

        // Modal dialogs (implementations live in panels/Modals.cpp).
        void drawModals();
        void drawNewProjectModal();
        void drawOpenProjectModal();
        void drawRenameModal();
        void drawRenameFileModal();
        void drawDeleteModal();
        void drawDeleteScriptModal();
        void drawDiscardModal();
        void drawMessageModal();
        void drawBuildModal();

        // Project lifecycle and editor actions.
        void requestAction(PendingAction action);
        void executeAction(PendingAction action);
        void requestRenameSelectedFile();
        bool renameFileEntry(
            const std::string& oldRelativePath,
            const std::string& newName,
            std::string& newRelativePath,
            std::string& error
        );
        void prepareNewProjectForm();
        void createProjectFromForm();
        void openProjectFromForm();
        void onProjectLoaded();
        bool saveProject();
        void closeProject();
        void scheduleMessage(const std::string& title, const std::string& body);
        void updateWindowTitle();

        // Background build, incremental codegen and in-process runtime.
        void buildProject();
        void rebuildProject();
        void packageGameTo();
        void beginBuild(
            bool startRuntime,
            bool rebuild = false,
            bool package = false,
            const std::filesystem::path& packageRoot = {}
        );
        void pollBuildJob();
        bool activateGameRuntime(std::string& error);
        void stopGameRuntime();
        void ensureGamePreviewSceneViewport();
        void attachSceneViewportToRuntime();
        void detachSceneViewportFromRuntime();
        void positionRuntimeSceneViewport();
        void serviceIncrementalCodegen();
        bool generatedCodeMissing() const;

        // Native project-folder chooser.
        void openFolderPicker(
            bool forOpenProject,
            const std::string& startPath
        );

        // Preview worlds, editor camera and Scene/Game dual view.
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
        void syncPipelineMappingGraph();
        bool selectedObjectWorld(
            glm::mat4& world,
            glm::mat4& parentWorld
        ) const;
        void syncPreview();
        void resetEditorCamera();
        std::string previewSignature() const;
        std::string gamePreviewSignature() const;

        // Object operations (implementations live in panels/ObjectsPanel.cpp).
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
        bool reparentObject(int sourceId, int newParentId);

        // Script management (implementations live in panels/ScriptsPanel.cpp).
        void requestDeleteScript(const std::string& relativePath);
        void performDeleteScript();

        // Selection, validation and status.
        bool isRootObject(int id) const;
        ObjectData* selectedObject();
        const ObjectData* selectedObject() const;
        std::string uniqueClassName(const std::string& base) const;
        void ensureSelection();
        void markModified();
        void markObjectModified(int objectId);
        void markStructureModified();
        void refreshValidation();
        bool hasValidationErrors();
        void setStatus(const std::string& text);

        void loadEditorState();
        void saveEditorState();
        void rememberProject(const std::filesystem::path& path);

        // Preview roots, editor-only 2D view, engine and project session.
        // Engine keeps borrowed pointers to the preview roots, so both preview
        // worlds must be declared before engine_ and outlive it.
        PreviewWorld scenePreview_;
        GamePreviewWorld gamePreview_;
        Layout2DPanel layout2DPanel_;
        PipelineGraphPanel pipelinePanel_;
        Engine engine_;
        ProjectSession session_;

        // ImGui / Vulkan overlay state.
        VkDescriptorPool imguiDescriptorPool_ = VK_NULL_HANDLE;
        VkRenderPass imguiRenderPass_ = VK_NULL_HANDLE;
        bool imguiContextCreated_ = false;
        bool imguiPlatformInitialized_ = false;
        bool imguiVulkanInitialized_ = false;
        bool imguiReady_ = false;
        bool skipOverlay_ = false;

        bool quitRequested_ = false;
        bool windowCloseRequested_ = false;

        // Selection, validation and editor UI state.
        int selectedObjectId_ = 0;
        int objectContextId_ = 0;
        bool objectContextPending_ = false;
        bool layoutPending_ = false;
        bool modified_ = false;
        bool validationDirty_ = false;
        std::string sceneSignature_ = "<uninitialized>";
        std::string gameSignature_ = "<uninitialized>";
        PreviewMode displayedPreviewMode_ = PreviewMode::Scene;
        bool gameRunning_ = false;
        bool runtimeActive_ = false;
        bool gameStopRequested_ = false;

        // In-process runtime module.
        engineg::platform::RuntimeLibrary runtimeLibrary_;
        void* runtimeState_ = nullptr;
        BasicObject* runtimeRoot3D_ = nullptr;
        BasicObject2D* runtimeRoot2D_ = nullptr;
        std::filesystem::path runtimePreviousCwd_;

        // Background build and incremental codegen.
        std::shared_ptr<BuildJob> buildJob_;
        std::thread buildThread_;
        bool buildPopupRequested_ = false;
        std::unordered_set<int> codegenDirtyObjects_;
        bool codegenFullDirty_ = false;
        bool codegenFailed_ = false;
        std::string codegenError_;
        int lastCodegenSelectionId_ = 0;

        // Viewports and Scene camera / gizmo state.
        float sceneViewport_[4] = {0.0f, 0.0f, 1.0f, 1.0f};
        float gameViewport_[4] = {0.0f, 0.0f, 1.0f, 1.0f};
        bool sceneViewportHovered_ = false;
        bool sceneViewportFocused_ = false;
        bool sceneViewportActive_ = false;
        bool scenePanelVisible_ = false;
        bool gamePanelVisible_ = false;
        // Editor preview audio is muted by default; the View menu toggles it.
        bool audioPreview_ = false;
        bool focusScenePending_ = false;
        bool focusGamePending_ = false;
        bool focusLayout2DPending_ = false;
        bool focusPipelinePending_ = false;
        bool focusScriptsPending_ = false;
        bool focusFileBrowserPending_ = false;
        bool focusObjectsPending_ = false;
        bool focusInspectorPending_ = false;
        bool focusProjectPending_ = false;
        bool focusAudioPending_ = false;
        // Dockable audio pipeline editor state.
        AudioPipeline audioPanelPipeline_;
        std::vector<AudioPipelineDiagnostic> audioPanelDiagnostics_;
        std::string audioPanelLoadedAsset_;
        std::filesystem::path audioPanelLoadedRoot_;
        bool audioPanelInitialized_ = false;
        bool audioPanelDirty_ = false;
        std::string audioPanelStatus_;
        bool preferencesOpen_ = false;
        std::array<PanelShortcut, 10> panelShortcuts_ = kDefaultPanelShortcuts;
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

        // Project, modal and message state.
        ValidationResult validation_;
        std::string statusText_;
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
        bool deleteScriptPopupRequested_ = false;
        std::string deleteScriptPath_;
        std::string scriptDeleteError_;
        char newScriptName_[128] = {};
        int newScriptWorld_ = 0;
        std::string scriptsPanelMessage_;
        char renameBuffer_[256] = {};
        std::string selectedFileRelativePath_;
        std::string fileRenameSourcePath_;
        char fileRenameBuffer_[512] = {};
        bool fileRenamePopupRequested_ = false;
        bool renameFocusInput_ = false;

        char projectName_[128] = {};
        char projectTarget_[128] = {};
        char projectParent_[1024] = {};
        char projectWindowTitle_[256] = {};
        int projectWindowWidth_ = 1600;
        int projectWindowHeight_ = 900;
        char projectWindowX_[32] = {};
        char projectWindowY_[32] = {};
        bool projectWindowResizable_ = true;
        char projectAudioPipeline_[256] = {};
        float projectAudioMasterVolume_ = 0.85f;
        bool projectAudioMuted_ = false;
        char openProjectPath_[1024] = {};
        int newObjectPreset_ = 0;
        std::vector<std::string> recentProjects_;
};

} // namespace editor

#endif
