// Editor core: main loop, ImGui frame/docking, project lifecycle and shared
// editor actions. Feature-specific code lives under panels/, build/, preview/
// and runtime/.
#include "Editor.hpp"
#include "EditorShared.hpp"

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_vulkan.h>
#include <imgui_internal.h>

#include <nlohmann/json.hpp>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace editor {

namespace {

constexpr const char* kDockSpaceId = "EngineGEditorDockSpace";

std::filesystem::path editorStatePath(){
    return engineg::platform::userConfigPath("EngineG", "editor.json");
}

std::filesystem::path editorShaderTemplateDir(){
#ifdef ENGINEG_SOURCE_DIR
    return std::filesystem::path(ENGINEG_SOURCE_DIR) / "assets" / "shaders";
#else
    return std::filesystem::current_path() / "assets" / "shaders";
#endif
}

std::string windowTitleFor(const Project& project){
    if(trimCopy(project.data.name).empty()){
        return "EngineG Editor - Untitled";
    }
    return "EngineG Editor - " + project.data.name;
}

const char* panelShortcutId(PanelShortcut action){
    switch(action){
        case PanelShortcut::None: return "none";
        case PanelShortcut::Scene: return "scene";
        case PanelShortcut::Game: return "game";
        case PanelShortcut::Layout2D: return "layout2d";
        case PanelShortcut::Pipeline: return "pipeline";
        case PanelShortcut::Scripts: return "scripts";
        case PanelShortcut::Files: return "files";
        case PanelShortcut::Objects: return "objects";
        case PanelShortcut::Inspector: return "inspector";
        case PanelShortcut::Project: return "project";
        case PanelShortcut::ResetLayout: return "reset_layout";
        case PanelShortcut::Count: break;
    }
    return "none";
}

bool parsePanelShortcutId(
    const std::string& id,
    PanelShortcut& action
){
    if(id == "none"){ action = PanelShortcut::None; return true; }
    if(id == "scene"){ action = PanelShortcut::Scene; return true; }
    if(id == "game"){ action = PanelShortcut::Game; return true; }
    if(id == "layout2d"){ action = PanelShortcut::Layout2D; return true; }
    if(id == "pipeline"){ action = PanelShortcut::Pipeline; return true; }
    if(id == "scripts"){ action = PanelShortcut::Scripts; return true; }
    if(id == "files"){ action = PanelShortcut::Files; return true; }
    if(id == "objects"){ action = PanelShortcut::Objects; return true; }
    if(id == "inspector"){ action = PanelShortcut::Inspector; return true; }
    if(id == "project"){ action = PanelShortcut::Project; return true; }
    if(id == "reset_layout"){
        action = PanelShortcut::ResetLayout;
        return true;
    }
    return false;
}

} // namespace

EditorApp::EditorApp(const std::filesystem::path& initialProject)
    : engine_(
          scenePreview_.root3D(),
          scenePreview_.root2D(),
          1600,
          900,
          "EngineG Editor"
      ){
    loadEditorState();
    prepareNewProjectForm();
    openProjectPath_[0] = '\0';
    std::error_code error;
    const std::filesystem::path current = std::filesystem::current_path(error);
    if(!error){
        std::snprintf(
            openProjectPath_,
            sizeof(openProjectPath_),
            "%s",
            pathText(current).c_str()
        );
    }

    try{
        initImGui();
    }catch(...){
        shutdownImGui();
        throw;
    }

    engine_.setUiOverlay([this](VkCommandBuffer commandBuffer){
        if(skipOverlay_){
            return;
        }
        ImDrawData* drawData = ImGui::GetDrawData();
        if(drawData != nullptr){
            ImGui_ImplVulkan_RenderDrawData(drawData, commandBuffer);
        }
    });

    if(!initialProject.empty()){
        std::string error;
        if(session_.open(initialProject, error)){
            onProjectLoaded();
        }else{
            scheduleMessage("Open Project Failed", error);
        }
    }
}

EditorApp::~EditorApp(){
    if(buildThread_.joinable()){
        buildThread_.join();
    }
    buildJob_.reset();
    stopGameRuntime();
    shutdownImGui();
}

void EditorApp::loadEditorState(){
    std::ifstream stream(editorStatePath(), std::ios::binary);
    if(!stream){
        return;
    }

    try{
        nlohmann::json state;
        stream >> state;
        if(!state.is_object()){
            return;
        }

        const auto recentProjects = state.find("recentProjects");
        if(recentProjects != state.end() && recentProjects->is_array()){
            for(const nlohmann::json& entry : *recentProjects){
                if(!entry.is_string()){
                    continue;
                }
                const std::string path = entry.get<std::string>();
                if(path.empty() ||
                   std::find(recentProjects_.begin(), recentProjects_.end(), path) !=
                       recentProjects_.end()){
                    continue;
                }
                recentProjects_.push_back(path);
                if(recentProjects_.size() >= 10){
                    break;
                }
            }
        }

        const auto shortcuts = state.find("panelShortcuts");
        if(shortcuts != state.end() && shortcuts->is_array()){
            std::size_t index = 0;
            for(const nlohmann::json& entry : *shortcuts){
                if(index >= panelShortcuts_.size()){
                    break;
                }
                if(entry.is_string()){
                    PanelShortcut action = PanelShortcut::None;
                    if(parsePanelShortcutId(entry.get<std::string>(), action)){
                        panelShortcuts_[index] = action;
                    }
                }
                ++index;
            }
        }
    }catch(const nlohmann::json::exception&){
        recentProjects_.clear();
        resetPanelShortcuts();
    }
}

void EditorApp::saveEditorState(){
    const std::filesystem::path path = editorStatePath();
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if(error){
        return;
    }

    nlohmann::ordered_json state;
    state["format"] = "engineg.editor";
    state["version"] = 1;
    state["recentProjects"] = recentProjects_;
    state["panelShortcuts"] = nlohmann::ordered_json::array();
    for(const PanelShortcut action : panelShortcuts_){
        state["panelShortcuts"].push_back(panelShortcutId(action));
    }

    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if(!stream){
        return;
    }
    stream << state.dump(4, ' ', false) << '\n';
}

void EditorApp::triggerPanelShortcut(PanelShortcut action){
    switch(action){
        case PanelShortcut::Scene:
            focusScenePending_ = true;
            break;
        case PanelShortcut::Game:
            focusGamePending_ = true;
            break;
        case PanelShortcut::Layout2D:
            focusLayout2DPending_ = true;
            break;
        case PanelShortcut::Pipeline:
            focusPipelinePending_ = true;
            break;
        case PanelShortcut::Scripts:
            focusScriptsPending_ = true;
            break;
        case PanelShortcut::Files:
            focusFileBrowserPending_ = true;
            break;
        case PanelShortcut::Objects:
            focusObjectsPending_ = true;
            break;
        case PanelShortcut::Inspector:
            focusInspectorPending_ = true;
            break;
        case PanelShortcut::Project:
            focusProjectPending_ = true;
            break;
        case PanelShortcut::ResetLayout:
            layoutPending_ = true;
            break;
        case PanelShortcut::None:
        case PanelShortcut::Count:
            break;
    }
}

void EditorApp::resetPanelShortcuts(){
    panelShortcuts_ = kDefaultPanelShortcuts;
}

std::string EditorApp::panelShortcutLabel(PanelShortcut action) const{
    switch(action){
        case PanelShortcut::None: return "None";
        case PanelShortcut::Scene: return "Scene";
        case PanelShortcut::Game: return "Game";
        case PanelShortcut::Layout2D: return "2D Layout";
        case PanelShortcut::Pipeline: return "Pipeline";
        case PanelShortcut::Scripts: return "Scripts";
        case PanelShortcut::Files: return "Files";
        case PanelShortcut::Objects: return "Objects";
        case PanelShortcut::Inspector: return "Inspector";
        case PanelShortcut::Project: return "Project";
        case PanelShortcut::ResetLayout: return "Reset Layout";
        case PanelShortcut::Count: break;
    }
    return "None";
}

std::string EditorApp::panelShortcutKey(PanelShortcut action) const{
    for(std::size_t slot = 0; slot < panelShortcuts_.size(); ++slot){
        if(panelShortcuts_[slot] != action){
            continue;
        }
        const int digit = slot == 9 ? 0 : static_cast<int>(slot + 1);
        return "Ctrl+" + std::to_string(digit);
    }
    return {};
}

void EditorApp::rememberProject(const std::filesystem::path& path){
    const std::string entry = pathText(path);
    const std::string lowerEntry = lowerAscii(entry);
    recentProjects_.erase(
        std::remove_if(
            recentProjects_.begin(),
            recentProjects_.end(),
            [&lowerEntry](const std::string& existing){
                return lowerAscii(existing) == lowerEntry;
            }
        ),
        recentProjects_.end()
    );
    recentProjects_.insert(recentProjects_.begin(), entry);
    if(recentProjects_.size() > 10){
        recentProjects_.resize(10);
    }
    saveEditorState();
}

void EditorApp::initImGui(){
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    imguiContextCreated_ = true;

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.ConfigFlags &= ~ImGuiConfigFlags_ViewportsEnable;
    io.IniFilename = nullptr;
    io.ConfigWindowsMoveFromTitleBarOnly = true;

    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 4.0f;
    style.FrameRounding = 3.0f;
    style.PopupRounding = 3.0f;
    style.TabRounding = 3.0f;
    style.ScrollbarRounding = 4.0f;
    style.GrabRounding = 3.0f;
    style.WindowPadding = ImVec2(8.0f, 8.0f);
    style.FramePadding = ImVec2(6.0f, 3.0f);
    style.ItemSpacing = ImVec2(8.0f, 5.0f);

    const EngineRenderContext context = engine_.renderContext();
    if(context.window == nullptr ||
       context.device == VK_NULL_HANDLE ||
       context.graphicsQueue == VK_NULL_HANDLE ||
       context.uiRenderPass == VK_NULL_HANDLE){
        throw std::runtime_error("Engine render context is not ready for ImGui");
    }

    VkDescriptorPoolSize poolSizes[] = {
        {VK_DESCRIPTOR_TYPE_SAMPLER, 1000},
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1000},
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1000},
        {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1000},
        {VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1000},
        {VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 1000},
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1000},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1000},
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1000},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 1000},
        {VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, 1000}
    };

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    poolInfo.maxSets = 1000 * static_cast<uint32_t>(IM_ARRAYSIZE(poolSizes));
    poolInfo.poolSizeCount = static_cast<uint32_t>(IM_ARRAYSIZE(poolSizes));
    poolInfo.pPoolSizes = poolSizes;
    if(vkCreateDescriptorPool(
           context.device,
           &poolInfo,
           nullptr,
           &imguiDescriptorPool_
       ) != VK_SUCCESS){
        throw std::runtime_error("Failed to create the ImGui descriptor pool");
    }

    if(!ImGui_ImplGlfw_InitForVulkan(context.window, true)){
        throw std::runtime_error("Failed to initialize the ImGui GLFW backend");
    }
    imguiPlatformInitialized_ = true;

    ImGui_ImplVulkan_InitInfo initInfo{};
    initInfo.ApiVersion = VK_API_VERSION_1_0;
    initInfo.Instance = context.instance;
    initInfo.PhysicalDevice = context.physicalDevice;
    initInfo.Device = context.device;
    initInfo.QueueFamily = context.graphicsFamily;
    initInfo.Queue = context.graphicsQueue;
    initInfo.DescriptorPool = imguiDescriptorPool_;
    initInfo.MinImageCount = std::max(2u, context.swapchainImageCount);
    initInfo.ImageCount = std::max(2u, context.swapchainImageCount);
    initInfo.PipelineInfoMain.RenderPass = context.uiRenderPass;
    initInfo.PipelineInfoMain.Subpass = 0;
    initInfo.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    ImGui_ImplVulkan_Init(&initInfo);
    imguiVulkanInitialized_ = true;
    imguiRenderPass_ = context.uiRenderPass;
    imguiReady_ = true;
}

void EditorApp::shutdownImGui(){
    if(!imguiContextCreated_ && imguiDescriptorPool_ == VK_NULL_HANDLE){
        return;
    }

    engine_.setUiOverlay({});

    // The last submitted frame may still be using ImGui's Vulkan buffers,
    // descriptor sets and pipeline. Wait for the device before the backend
    // destroys them (Engine only waits later, in its own destructor).
    const VkDevice device = engine_.renderContext().device;
    if(device != VK_NULL_HANDLE){
        vkDeviceWaitIdle(device);
    }

    if(imguiVulkanInitialized_){
        ImGui_ImplVulkan_Shutdown();
        imguiVulkanInitialized_ = false;
    }
    if(imguiPlatformInitialized_){
        ImGui_ImplGlfw_Shutdown();
        imguiPlatformInitialized_ = false;
    }
    if(imguiContextCreated_){
        ImGui::DestroyContext();
        imguiContextCreated_ = false;
    }
    if(imguiDescriptorPool_ != VK_NULL_HANDLE){
        if(device != VK_NULL_HANDLE){
            vkDestroyDescriptorPool(device, imguiDescriptorPool_, nullptr);
        }
        imguiDescriptorPool_ = VK_NULL_HANDLE;
    }
    imguiRenderPass_ = VK_NULL_HANDLE;
    skipOverlay_ = false;
    imguiReady_ = false;
}

int EditorApp::run(){
    auto previous = std::chrono::steady_clock::now();

    while(!quitRequested_){
        if(engine_.shouldClose()){
            if(session_.isOpen() && modified_){
                if(GLFWwindow* window = engine_.window()){
                    glfwSetWindowShouldClose(window, GLFW_FALSE);
                }
                windowCloseRequested_ = true;
            }else{
                break;
            }
        }

        const auto now = std::chrono::steady_clock::now();
        const double deltaSeconds =
            std::chrono::duration<double>(now - previous).count();
        previous = now;

        const bool pauseGamePreview =
            imguiReady_ &&
            session_.isOpen() &&
            displayedPreviewMode_ == PreviewMode::Game &&
            !gameRunning_;
        engine_.setPaused(pauseGamePreview);
        engine_.update(deltaSeconds);

        if(imguiReady_){
            ImGui_ImplVulkan_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();
            drawUi();
            updateEditorCamera(deltaSeconds);
            syncPreview();
            ImGui::Render();
        }

        if(imguiReady_){
            const EngineRenderContext context = engine_.renderContext();
            bool framebufferResized = false;
            if(context.window != nullptr){
                int framebufferWidth = 0;
                int framebufferHeight = 0;
                glfwGetFramebufferSize(
                    context.window,
                    &framebufferWidth,
                    &framebufferHeight
                );
                framebufferResized =
                    static_cast<uint32_t>(framebufferWidth) !=
                        context.swapchainExtent.width ||
                    static_cast<uint32_t>(framebufferHeight) !=
                        context.swapchainExtent.height;
            }

            // Engine swapchain recreation rebuilds its UI render pass. Skip
            // the overlay for the resize frame, then rebuild the ImGui
            // pipeline against the new pass before the next render.
            if(!framebufferResized && context.uiRenderPass != imguiRenderPass_){
#if IMGUI_VERSION_NUM >= 19300
                ImGui_ImplVulkan_PipelineInfo pipelineInfo{};
                pipelineInfo.RenderPass = context.uiRenderPass;
                pipelineInfo.Subpass = 0;
                pipelineInfo.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
                ImGui_ImplVulkan_CreateMainPipeline(&pipelineInfo);
                imguiRenderPass_ = context.uiRenderPass;
#endif
            }
            skipOverlay_ = framebufferResized;
        }

        engine_.render();
        skipOverlay_ = false;
    }

    shutdownImGui();
    return 0;
}

void EditorApp::drawUi(){
    if(windowCloseRequested_){
        windowCloseRequested_ = false;
        if(discardAction_ == PendingAction::None){
            requestAction(PendingAction::Quit);
        }
    }

    if(deferredAction_ != PendingAction::None){
        const PendingAction action = deferredAction_;
        deferredAction_ = PendingAction::None;
        executeAction(action);
    }

    pollBuildJob();

    const ImGuiIO& io = ImGui::GetIO();
    const bool popupOpen = ImGui::IsPopupOpen(
        "",
        ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel
    );
    if(!popupOpen && io.KeyCtrl){
        if(session_.isOpen() && ImGui::IsKeyPressed(ImGuiKey_S, false)){
            saveProject();
        }
        if(ImGui::IsKeyPressed(ImGuiKey_N, false)){
            requestAction(PendingAction::NewProject);
        }
        if(ImGui::IsKeyPressed(ImGuiKey_O, false)){
            requestAction(PendingAction::OpenProject);
        }
        if(ImGui::IsKeyPressed(ImGuiKey_Comma, false)){
            preferencesOpen_ = true;
        }
    }
    if(!popupOpen && session_.isOpen()){
        if(io.KeyCtrl && !io.KeyShift && !io.KeyAlt){
            static const ImGuiKey digitKeys[] = {
                ImGuiKey_1,
                ImGuiKey_2,
                ImGuiKey_3,
                ImGuiKey_4,
                ImGuiKey_5,
                ImGuiKey_6,
                ImGuiKey_7,
                ImGuiKey_8,
                ImGuiKey_9,
                ImGuiKey_0
            };
            for(std::size_t slot = 0;
                slot < panelShortcuts_.size() && slot < 10;
                ++slot){
                if(ImGui::IsKeyPressed(digitKeys[slot], false)){
                    triggerPanelShortcut(panelShortcuts_[slot]);
                    break;
                }
            }
        }
        if(io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_B, false)){
            if(io.KeyShift){
                rebuildProject();
            }else{
                buildProject();
            }
        }
    }

    drawMenuBar();

    if(session_.isOpen()){
        ensureSelection();
        drawDockSpaceAndPanels();
    }else{
        drawWelcome();
    }

    drawPreferencesWindow();
    drawModals();
}

void EditorApp::drawMenuBar(){
    if(!ImGui::BeginMainMenuBar()){
        return;
    }

    const bool projectOpen = session_.isOpen();

    if(ImGui::BeginMenu("File")){
        if(ImGui::MenuItem("New Project...", "Ctrl+N")){
            requestAction(PendingAction::NewProject);
        }
        if(ImGui::MenuItem("Open Project...", "Ctrl+O")){
            requestAction(PendingAction::OpenProject);
        }
        ImGui::Separator();
        if(ImGui::MenuItem("Save", "Ctrl+S", false, projectOpen)){
            saveProject();
        }
        if(ImGui::MenuItem("Close Project", nullptr, false, projectOpen)){
            requestAction(PendingAction::CloseProject);
        }
        ImGui::Separator();
        if(ImGui::MenuItem("Preferences...", "Ctrl+,")){
            preferencesOpen_ = true;
        }
        ImGui::Separator();
        if(ImGui::MenuItem("Exit", "Alt+F4")){
            requestAction(PendingAction::Quit);
        }
        ImGui::EndMenu();
    }

    if(ImGui::BeginMenu("View")){
        const auto focusItem = [&](
            const char* label,
            PanelShortcut action
        ){
            const std::string shortcut = panelShortcutKey(action);
            if(ImGui::MenuItem(
                   label,
                   shortcut.empty() ? nullptr : shortcut.c_str(),
                   false,
                   projectOpen
               )){
                triggerPanelShortcut(action);
            }
        };
        focusItem("Reset Layout", PanelShortcut::ResetLayout);
        ImGui::Separator();
        focusItem("Scene", PanelShortcut::Scene);
        focusItem("Game", PanelShortcut::Game);
        focusItem("2D Layout", PanelShortcut::Layout2D);
        focusItem("Pipeline", PanelShortcut::Pipeline);
        focusItem("Scripts", PanelShortcut::Scripts);
        focusItem("Files", PanelShortcut::Files);
        ImGui::Separator();
        focusItem("Objects", PanelShortcut::Objects);
        focusItem("Inspector", PanelShortcut::Inspector);
        focusItem("Project", PanelShortcut::Project);
        ImGui::EndMenu();
    }

    if(ImGui::BeginMenu("Project", projectOpen)){
        const bool buildBlocked =
            session_.isOpen() && hasValidationErrors();
        const bool buildBusy = buildJob_ != nullptr;
        if(ImGui::MenuItem(
               "Build Project",
               "Ctrl+B",
               false,
               !buildBlocked && !buildBusy
           )){
            buildProject();
        }
        if(ImGui::MenuItem(
               "Rebuild Project (full)",
               "Ctrl+Shift+B",
               false,
               !buildBlocked && !buildBusy
           )){
            rebuildProject();
        }
        ImGui::Separator();
        if(ImGui::MenuItem(
               "Package Game (To...)",
               nullptr,
               false,
               !buildBlocked && !buildBusy
           )){
            packageGameTo();
        }
        ImGui::EndMenu();
    }

    if(ImGui::BeginMenu("Help")){
        if(ImGui::MenuItem("About EngineG Editor")){
            scheduleMessage(
                "EngineG Editor",
                "Code-generation editor for EngineG.\n"
                "Scene preview uses the editor camera. Game Start builds and "
                "runs the project's generated classes and scripts in-process."
            );
        }
        ImGui::EndMenu();
    }

    ImGui::EndMainMenuBar();
}

void EditorApp::drawWelcome(){
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 center(
        viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
        viewport->WorkPos.y + viewport->WorkSize.y * 0.5f
    );

    ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(680.0f, 480.0f), ImGuiCond_Always);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoDocking;

    ImGui::Begin("Welcome to EngineG", nullptr, flags);
    ImGui::SetWindowFontScale(1.6f);
    ImGui::TextUnformatted("EngineG Editor");
    ImGui::SetWindowFontScale(1.0f);
    ImGui::TextDisabled("Code-generated 3D and 2D projects for the EngineG runtime.");
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if(ImGui::Button("New Project...", ImVec2(220.0f, 36.0f))){
        requestAction(PendingAction::NewProject);
    }
    if(ImGui::Button("Open Project...", ImVec2(220.0f, 36.0f))){
        requestAction(PendingAction::OpenProject);
    }
    if(ImGui::Button("Exit", ImVec2(220.0f, 36.0f))){
        requestAction(PendingAction::Quit);
    }

    ImGui::Spacing();
    ImGui::SeparatorText("Recent Projects");
    if(recentProjects_.empty()){
        ImGui::TextDisabled("No recent projects.");
    }else{
        for(const std::string& path : recentProjects_){
            if(ImGui::Selectable(path.c_str())){
                std::string error;
                if(session_.open(path, error)){
                    onProjectLoaded();
                    break;
                }
                scheduleMessage("Open Project Failed", error);
            }
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextDisabled("Project files live under Objects/, with runtime assets under Assets/.");
    ImGui::End();
}

void EditorApp::drawDockSpaceAndPanels(){
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImGuiID dockspaceId = ImGui::GetID(kDockSpaceId);

    // The host dockspace would normally paint an opaque backdrop behind the
    // central node. Keep it transparent so the Scene/Game windows can expose
    // the engine viewport through their NoBackground content regions.
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::DockSpaceOverViewport(
        dockspaceId,
        viewport,
        ImGuiDockNodeFlags_PassthruCentralNode
    );
    ImGui::PopStyleColor();

    if(layoutPending_){
        ImGui::DockBuilderRemoveNode(dockspaceId);
        ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockspaceId, viewport->WorkSize);

        ImGuiID remaining = dockspaceId;
        ImGuiID left = 0;
        ImGuiID right = 0;
        ImGuiID inspector = 0;
        ImGuiID project = 0;

        ImGui::DockBuilderSplitNode(remaining, ImGuiDir_Left, 0.20f, &left, &remaining);
        ImGui::DockBuilderSplitNode(remaining, ImGuiDir_Right, 0.36f, &right, &remaining);
        ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.48f, &inspector, &project);

        ImGui::DockBuilderDockWindow("Objects", left);
        ImGui::DockBuilderDockWindow("Scripts", left);
        ImGui::DockBuilderDockWindow("Files", left);
        ImGui::DockBuilderDockWindow("Inspector", inspector);
        ImGui::DockBuilderDockWindow("Project", project);
        ImGui::DockBuilderDockWindow("Game", remaining);
        ImGui::DockBuilderDockWindow("Scene", remaining);
        ImGui::DockBuilderDockWindow("2D Layout", remaining);
        ImGui::DockBuilderDockWindow("Pipeline", remaining);
        ImGui::DockBuilderFinish(dockspaceId);
        focusScenePending_ = true;
        layoutPending_ = false;
    }

    drawObjectsPanel();
    drawScriptsPanel();
    drawFileBrowserPanel();
    drawInspectorPanel();
    drawProjectPanel();
    drawScenePanel();
    drawGamePanel();
    layout2DPanel_.draw(
        session_.project(),
        selectedObjectId_,
        [this](int objectId){
            markObjectModified(objectId);
        }
    );
    pipelinePanel_.draw(
        session_.project(),
        selectedObjectId_,
        [this](){
            markStructureModified();
        }
    );
    if(focusScenePending_){
        ImGui::SetWindowFocus("Scene");
        focusScenePending_ = false;
    }
    if(focusGamePending_){
        ImGui::SetWindowFocus("Game");
        focusGamePending_ = false;
    }
    if(focusLayout2DPending_){
        ImGui::SetWindowFocus("2D Layout");
        focusLayout2DPending_ = false;
    }
    if(focusPipelinePending_){
        ImGui::SetWindowFocus("Pipeline");
        focusPipelinePending_ = false;
    }
    if(focusScriptsPending_){
        ImGui::SetWindowFocus("Scripts");
        focusScriptsPending_ = false;
    }
    if(focusFileBrowserPending_){
        ImGui::SetWindowFocus("Files");
        focusFileBrowserPending_ = false;
    }
    if(focusObjectsPending_){
        ImGui::SetWindowFocus("Objects");
        focusObjectsPending_ = false;
    }
    if(focusInspectorPending_){
        ImGui::SetWindowFocus("Inspector");
        focusInspectorPending_ = false;
    }
    if(focusProjectPending_){
        ImGui::SetWindowFocus("Project");
        focusProjectPending_ = false;
    }
}

ObjectData* EditorApp::selectedObject(){
    if(!session_.isOpen()){
        return nullptr;
    }
    return session_.project().findObject(selectedObjectId_);
}

const ObjectData* EditorApp::selectedObject() const{
    if(!session_.isOpen()){
        return nullptr;
    }
    return session_.project().findObject(selectedObjectId_);
}

bool EditorApp::isRootObject(int id) const{
    if(!session_.isOpen()){
        return false;
    }
    const EngineStateData& engine = session_.project().engine;
    return id == engine.world3D || id == engine.ui2D;
}

void EditorApp::ensureSelection(){
    if(!session_.isOpen()){
        selectedObjectId_ = 0;
        return;
    }

    const Project& project = session_.project();
    // No selection is a valid editor state: dragging an empty Scene view then
    // moves the editor camera instead of rotating an object.
    if(selectedObjectId_ != 0 &&
       project.findObject(selectedObjectId_) == nullptr){
        selectedObjectId_ = 0;
    }
}

void EditorApp::refreshValidation(){
    validationDirty_ = false;
    if(!session_.isOpen()){
        validation_ = ValidationResult{};
        return;
    }
    validation_ = session_.validate();
}

bool EditorApp::hasValidationErrors(){
    if(!session_.isOpen()){
        return true;
    }
    if(validationDirty_){
        refreshValidation();
    }
    return validation_.hasErrors();
}

void EditorApp::markModified(){
    modified_ = true;
    validationDirty_ = true;
}

void EditorApp::markObjectModified(int objectId){
    markModified();
    if(objectId > 0){
        codegenDirtyObjects_.insert(objectId);
    }
    codegenFailed_ = false;
}

void EditorApp::markStructureModified(){
    markModified();
    codegenFullDirty_ = true;
    codegenFailed_ = false;
}

void EditorApp::setStatus(const std::string& text){
    statusText_ = text;
}

void EditorApp::prepareNewProjectForm(){
    if(projectName_[0] == '\0'){
        std::snprintf(projectName_, sizeof(projectName_), "Demo");
    }
    if(projectTarget_[0] == '\0'){
        std::snprintf(projectTarget_, sizeof(projectTarget_), "Demo");
    }
    if(projectWindowTitle_[0] == '\0'){
        std::snprintf(projectWindowTitle_, sizeof(projectWindowTitle_), "Demo");
    }
    if(projectParent_[0] == '\0'){
        std::error_code error;
        const std::filesystem::path current = std::filesystem::current_path(error);
        if(!error){
            std::snprintf(
                projectParent_,
                sizeof(projectParent_),
                "%s",
                pathText(current).c_str()
            );
        }
    }
    modalError_.clear();
}

void EditorApp::createProjectFromForm(){
    modalError_.clear();

    if(runtimeActive_){
        stopGameRuntime();
    }

    const std::string parentText = trimCopy(projectParent_);
    const std::string name = trimCopy(projectName_);
    if(parentText.empty() || name.empty()){
        modalError_ = "Project name and parent folder are required.";
        return;
    }

    const std::filesystem::path targetRoot =
        std::filesystem::path(parentText) / name;

    ProjectCreateOptions options;
    options.data.name = name;
    options.data.target = trimCopy(projectTarget_);
    options.data.window.width = projectWindowWidth_;
    options.data.window.height = projectWindowHeight_;
    options.data.window.title = trimCopy(projectWindowTitle_);
    options.shaderTemplateDir = editorShaderTemplateDir();

    std::string error;
    if(!session_.create(targetRoot, options, error)){
        modalError_ = error;
        return;
    }

    onProjectLoaded();
    ImGui::CloseCurrentPopup();
}

void EditorApp::openProjectFromForm(){
    modalError_.clear();

    if(runtimeActive_){
        stopGameRuntime();
    }
    const std::string path = trimCopy(openProjectPath_);
    if(path.empty()){
        modalError_ = "Project folder is required.";
        return;
    }

    std::string error;
    if(!session_.open(path, error)){
        modalError_ = error;
        return;
    }

    onProjectLoaded();
    ImGui::CloseCurrentPopup();
}

void EditorApp::onProjectLoaded(){
    engine_.setImageAssetRoot(pathText(session_.root()));
    selectedFileRelativePath_.clear();
    fileRenameSourcePath_.clear();
    fileRenameBuffer_[0] = '\0';
    fileRenamePopupRequested_ = false;
    renameFocusInput_ = false;
    newScriptName_[0] = '\0';
    newScriptWorld_ = 0;
    scriptsPanelMessage_.clear();
    deleteScriptPath_.clear();
    scriptDeleteError_.clear();
    deleteScriptPopupRequested_ = false;
    focusScriptsPending_ = false;
    focusFileBrowserPending_ = false;
    selectedObjectId_ = 0;
    objectContextId_ = 0;
    objectContextPending_ = false;
    layout2DPanel_.reset();
    pipelinePanel_.reset();
    layoutPending_ = true;
    modified_ = false;
    validationDirty_ = false;
    validation_ = session_.validation();
    sceneSignature_ = "<stale>";
    gameSignature_ = "<stale>";
    gameRunning_ = false;
    gameStopRequested_ = false;
    runtimeActive_ = false;
    codegenDirtyObjects_.clear();
    codegenFullDirty_ = false;
    codegenFailed_ = false;
    codegenError_.clear();
    lastCodegenSelectionId_ = 0;
    focusScenePending_ = true;
    resetEditorCamera();

    std::snprintf(
        openProjectPath_,
        sizeof(openProjectPath_),
        "%s",
        pathText(session_.root()).c_str()
    );
    rememberProject(session_.root());
    setStatus("Opened " + session_.project().data.name);
    updateWindowTitle();
}

bool EditorApp::saveProject(){
    if(!session_.isOpen()){
        return false;
    }

    std::string error;
    if(!session_.save(error)){
        scheduleMessage("Save Failed", error);
        return false;
    }

    modified_ = false;
    validation_ = session_.validation();
    validationDirty_ = false;
    setStatus("Saved " + pathText(session_.root()));
    return true;
}

void EditorApp::closeProject(){
    if(buildThread_.joinable()){
        buildThread_.join();
    }
    buildJob_.reset();
    buildPopupRequested_ = false;
    stopGameRuntime();
    session_.close();
    selectedFileRelativePath_.clear();
    fileRenameSourcePath_.clear();
    fileRenameBuffer_[0] = '\0';
    fileRenamePopupRequested_ = false;
    renameFocusInput_ = false;
    selectedObjectId_ = 0;
    layout2DPanel_.reset();
    pipelinePanel_.reset();
    layoutPending_ = false;
    modified_ = false;
    validationDirty_ = false;
    validation_ = ValidationResult{};
    sceneSignature_ = "<stale>";
    gameSignature_ = "<stale>";
    gameRunning_ = false;
    gameStopRequested_ = false;
    runtimeActive_ = false;
    codegenDirtyObjects_.clear();
    codegenFullDirty_ = false;
    codegenFailed_ = false;
    codegenError_.clear();
    lastCodegenSelectionId_ = 0;
    resetEditorCamera();
    statusText_.clear();
    updateWindowTitle();
}

void EditorApp::updateWindowTitle(){
    if(GLFWwindow* window = engine_.window()){
        if(session_.isOpen()){
            glfwSetWindowTitle(window, windowTitleFor(session_.project()).c_str());
        }else{
            glfwSetWindowTitle(window, "EngineG Editor");
        }
    }
}

void EditorApp::scheduleMessage(const std::string& title, const std::string& body){
    messageTitle_ = title;
    messageBody_ = body;
    messageRequested_ = true;
}

void EditorApp::requestAction(PendingAction action){
    if(session_.isOpen() && modified_){
        discardAction_ = action;
        discardPopupRequested_ = true;
        return;
    }
    executeAction(action);
}

void EditorApp::executeAction(PendingAction action){
    switch(action){
        case PendingAction::NewProject:
            prepareNewProjectForm();
            newProjectPopupRequested_ = true;
            break;
        case PendingAction::OpenProject:
            modalError_.clear();
            openProjectPopupRequested_ = true;
            break;
        case PendingAction::CloseProject:
            closeProject();
            break;
        case PendingAction::Quit:
            quitRequested_ = true;
            break;
        case PendingAction::None:
        default:
            break;
    }
}

} // namespace editor
