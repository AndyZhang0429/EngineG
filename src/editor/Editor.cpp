// Editor core: main loop, ImGui frame/docking, project lifecycle and shared
// editor actions. Feature-specific code lives under panels/, build/, preview/
// and runtime/.
#include "Editor.hpp"
#include <engine/audio/AudioControl.hpp>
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
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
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
        return Strings::getString("engineg.editor.window_title_untitled");
    }
    return Strings::format(
        "engineg.editor.window_title_project",
        project.data.name
    );
}

std::string editorWindowTitle(){
    Strings::initialize();
    return Strings::getString("engineg.editor.window_title");
}

// The default Dear ImGui font only covers Latin glyphs. Merge a system CJK font
// into the default font when one is available so localized Chinese strings
// render correctly, including after switching language at runtime.
void configureEditorFonts(ImGuiIO& io){
    io.Fonts->AddFontDefault();

    std::vector<std::filesystem::path> candidates;
    if(const char* configured = std::getenv("ENGINEG_CJK_FONT");
       configured != nullptr && *configured != '\0'){
        candidates.emplace_back(configured);
    }
#if defined(_WIN32)
    if(const char* windowsDirectory = std::getenv("WINDIR");
       windowsDirectory != nullptr && *windowsDirectory != '\0'){
        const std::filesystem::path fonts =
            std::filesystem::path(windowsDirectory) / "Fonts";
        candidates.push_back(fonts / "msyh.ttc");
        candidates.push_back(fonts / "msyh.ttf");
        candidates.push_back(fonts / "simhei.ttf");
        candidates.push_back(fonts / "simsun.ttc");
    }
    candidates.emplace_back("C:/Windows/Fonts/msyh.ttc");
#elif defined(__APPLE__)
    candidates.emplace_back("/System/Library/Fonts/PingFang.ttc");
    candidates.emplace_back("/System/Library/Fonts/STHeiti Medium.ttc");
#else
    candidates.emplace_back("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc");
    candidates.emplace_back("/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc");
    candidates.emplace_back("/usr/share/fonts/truetype/wqy/wqy-microhei.ttc");
    candidates.emplace_back("/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf");
#endif

    static const ImWchar cjkRanges[] = {
        0x0020, 0x00FF,
        0x2000, 0x206F,
        0x3000, 0x30FF,
        0x4E00, 0x9FFF,
        0xFF00, 0xFFEF,
        0
    };
    for(const std::filesystem::path& candidate : candidates){
        std::error_code error;
        if(!std::filesystem::is_regular_file(candidate, error) || error){
            continue;
        }
        ImFontConfig mergeConfig;
        mergeConfig.MergeMode = true;
        const std::string path = candidate.u8string();
        if(io.Fonts->AddFontFromFileTTF(
               path.c_str(),
               13.0f,
               &mergeConfig,
               cjkRanges
           ) != nullptr){
            break;
        }
    }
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
          editorWindowTitle().c_str()
    ){
    Strings::initialize();
    // The editor window renders previews only; audio is unmuted while a game
    // test is running and muted again when it stops.
    engine_.audio().setMuted(true);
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
            scheduleMessage(
                Strings::getString("engineg.message.open_failed"),
                error
            );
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
    state["uiLanguage"] = Strings::languageCode(Strings::getLanguage());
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
        case PanelShortcut::None:
            return Strings::getString(
                "engineg.preferences.key_bindings.action.none"
            );
        case PanelShortcut::Scene:
            return Strings::getString(
                "engineg.preferences.key_bindings.action.scene"
            );
        case PanelShortcut::Game:
            return Strings::getString(
                "engineg.preferences.key_bindings.action.game"
            );
        case PanelShortcut::Layout2D:
            return Strings::getString(
                "engineg.preferences.key_bindings.action.layout2d"
            );
        case PanelShortcut::Pipeline:
            return Strings::getString(
                "engineg.preferences.key_bindings.action.pipeline"
            );
        case PanelShortcut::Scripts:
            return Strings::getString(
                "engineg.preferences.key_bindings.action.scripts"
            );
        case PanelShortcut::Files:
            return Strings::getString(
                "engineg.preferences.key_bindings.action.files"
            );
        case PanelShortcut::Objects:
            return Strings::getString(
                "engineg.preferences.key_bindings.action.objects"
            );
        case PanelShortcut::Inspector:
            return Strings::getString(
                "engineg.preferences.key_bindings.action.inspector"
            );
        case PanelShortcut::Project:
            return Strings::getString(
                "engineg.preferences.key_bindings.action.project"
            );
        case PanelShortcut::ResetLayout:
            return Strings::getString(
                "engineg.preferences.key_bindings.action.reset_layout"
            );
        case PanelShortcut::Count: break;
    }
    return Strings::getString(
        "engineg.preferences.key_bindings.action.none"
    );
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
    configureEditorFonts(io);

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
    bool fixedLogicActive = false;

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
        const bool gameLogicActive =
            session_.isOpen() && runtimeActive_ && gameRunning_;
        if(gameLogicActive != fixedLogicActive){
            fixedLogicActive = gameLogicActive;
            logicAccumulator_ = 0.0;
        }
        if(gameLogicActive){
            engine_.pollEvents();
            const double frameRate = sanitizeEngineLogicFrameRate(
                session_.project().data.engine.logic.frameRate
            );
            const double fixedDelta = 1.0 / frameRate;
            logicAccumulator_ += std::clamp(deltaSeconds, 0.0, 0.25);
            constexpr int maxCatchUpSteps = 8;
            int steps = 0;
            while(logicAccumulator_ >= fixedDelta && steps < maxCatchUpSteps){
                engine_.advance(fixedDelta);
                logicAccumulator_ -= fixedDelta;
                ++steps;
            }
            if(steps == maxCatchUpSteps && logicAccumulator_ >= fixedDelta){
                logicAccumulator_ = 0.0;
            }
        }else{
            engine_.update(deltaSeconds);
        }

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

    if(ImGui::BeginMenu(Strings::getString("engineg.menu.file").c_str())){
        if(ImGui::MenuItem(
               Strings::getString("engineg.menu.new_project").c_str(),
               "Ctrl+N"
           )){
            requestAction(PendingAction::NewProject);
        }
        if(ImGui::MenuItem(
               Strings::getString("engineg.menu.open_project").c_str(),
               "Ctrl+O"
           )){
            requestAction(PendingAction::OpenProject);
        }
        ImGui::Separator();
        if(ImGui::MenuItem(
               Strings::getString("engineg.menu.save").c_str(),
               "Ctrl+S",
               false,
               projectOpen
           )){
            saveProject();
        }
        if(ImGui::MenuItem(
               Strings::getString("engineg.menu.close_project").c_str(),
               nullptr,
               false,
               projectOpen
           )){
            requestAction(PendingAction::CloseProject);
        }
        ImGui::Separator();
        if(ImGui::MenuItem(
               Strings::getString("engineg.menu.preferences").c_str(),
               "Ctrl+,"
           )){
            preferencesOpen_ = true;
        }
        ImGui::Separator();
        if(ImGui::MenuItem(
               Strings::getString("engineg.menu.exit").c_str(),
               "Alt+F4"
           )){
            requestAction(PendingAction::Quit);
        }
        ImGui::EndMenu();
    }

    if(ImGui::BeginMenu(Strings::getString("engineg.menu.view").c_str())){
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
        focusItem(
            Strings::getString("engineg.menu.reset_layout").c_str(),
            PanelShortcut::ResetLayout
        );
        ImGui::Separator();
        const auto focusTitle = [&](const char* key, PanelShortcut action){
            const std::string label = Strings::getString(key);
            focusItem(label.c_str(), action);
        };
        focusTitle("engineg.panel.scene.title", PanelShortcut::Scene);
        focusTitle("engineg.panel.game.title", PanelShortcut::Game);
        focusTitle("engineg.panel.layout2d.title", PanelShortcut::Layout2D);
        focusTitle("engineg.panel.pipeline.title", PanelShortcut::Pipeline);
        focusTitle("engineg.panel.scripts.title", PanelShortcut::Scripts);
        focusTitle("engineg.panel.files.title", PanelShortcut::Files);
        ImGui::Separator();
        focusTitle("engineg.panel.objects.title", PanelShortcut::Objects);
        focusTitle("engineg.panel.inspector.title", PanelShortcut::Inspector);
        focusTitle("engineg.panel.project.title", PanelShortcut::Project);
        if(ImGui::MenuItem(
               Strings::getString("engineg.panel.audio.title").c_str(),
               nullptr,
               false,
               projectOpen
           )){
            focusAudioPending_ = true;
        }
        ImGui::EndMenu();
    }

    if(ImGui::BeginMenu(
           Strings::getString("engineg.menu.project").c_str(),
           projectOpen
       )){
        const bool buildBlocked =
            session_.isOpen() && hasValidationErrors();
        const bool buildBusy = buildJob_ != nullptr;
        if(ImGui::MenuItem(
               Strings::getString("engineg.menu.build_project").c_str(),
               "Ctrl+B",
               false,
               !buildBlocked && !buildBusy
           )){
            buildProject();
        }
        if(ImGui::MenuItem(
               Strings::getString("engineg.menu.rebuild_project").c_str(),
               "Ctrl+Shift+B",
               false,
               !buildBlocked && !buildBusy
           )){
            rebuildProject();
        }
        ImGui::Separator();
        if(ImGui::MenuItem(
               Strings::getString("engineg.menu.package_game").c_str(),
               nullptr,
               false,
               !buildBlocked && !buildBusy
           )){
            packageGameTo();
        }
        ImGui::EndMenu();
    }

    if(ImGui::BeginMenu(Strings::getString("engineg.menu.help").c_str())){
        if(ImGui::MenuItem(
               Strings::getString("engineg.menu.about").c_str()
           )){
            scheduleMessage(
                Strings::getString("engineg.about.title"),
                Strings::getString("engineg.about.body")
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

    ImGui::Begin(
        uiTitle("engineg.welcome.title").c_str(),
        nullptr,
        flags
    );
    ImGui::SetWindowFontScale(1.6f);
    ImGui::TextUnformatted(
        Strings::getString("engineg.welcome.heading").c_str()
    );
    ImGui::SetWindowFontScale(1.0f);
    ImGui::TextDisabled(
        "%s",
        Strings::getString("engineg.welcome.subtitle").c_str()
    );
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if(ImGui::Button(
           Strings::getString("engineg.menu.new_project").c_str(),
           ImVec2(220.0f, 36.0f)
       )){
        requestAction(PendingAction::NewProject);
    }
    if(ImGui::Button(
           Strings::getString("engineg.menu.open_project").c_str(),
           ImVec2(220.0f, 36.0f)
       )){
        requestAction(PendingAction::OpenProject);
    }
    if(ImGui::Button(
           Strings::getString("engineg.menu.exit").c_str(),
           ImVec2(220.0f, 36.0f)
       )){
        requestAction(PendingAction::Quit);
    }

    ImGui::Spacing();
    ImGui::SeparatorText(
        Strings::getString("engineg.welcome.recent_projects").c_str()
    );
    if(recentProjects_.empty()){
        ImGui::TextDisabled(
            "%s",
            Strings::getString("engineg.welcome.no_recent").c_str()
        );
    }else{
        for(const std::string& path : recentProjects_){
            if(ImGui::Selectable(path.c_str())){
                std::string error;
                if(session_.open(path, error)){
                    onProjectLoaded();
                    break;
                }
                scheduleMessage(
                    Strings::getString("engineg.message.open_failed"),
                    error
                );
            }
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextDisabled(
        "%s",
        Strings::getString("engineg.welcome.footer").c_str()
    );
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

        ImGui::DockBuilderDockWindow(
            uiTitle("engineg.panel.objects.title").c_str(),
            left
        );
        ImGui::DockBuilderDockWindow(
            uiTitle("engineg.panel.scripts.title").c_str(),
            left
        );
        ImGui::DockBuilderDockWindow(
            uiTitle("engineg.panel.files.title").c_str(),
            left
        );
        ImGui::DockBuilderDockWindow(
            uiTitle("engineg.panel.inspector.title").c_str(),
            inspector
        );
        ImGui::DockBuilderDockWindow(
            uiTitle("engineg.panel.project.title").c_str(),
            project
        );
        ImGui::DockBuilderDockWindow(
            uiTitle("engineg.panel.game.title").c_str(),
            remaining
        );
        ImGui::DockBuilderDockWindow(
            uiTitle("engineg.panel.scene.title").c_str(),
            remaining
        );
        ImGui::DockBuilderDockWindow(
            uiTitle("engineg.panel.layout2d.title").c_str(),
            remaining
        );
        ImGui::DockBuilderDockWindow(
            uiTitle("engineg.panel.pipeline.title").c_str(),
            remaining
        );
        ImGui::DockBuilderDockWindow(
            uiTitle("engineg.panel.audio.title").c_str(),
            remaining
        );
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
    drawAudioPanel();
    if(focusScenePending_){
        ImGui::SetWindowFocus(uiTitle("engineg.panel.scene.title").c_str());
        focusScenePending_ = false;
    }
    if(focusGamePending_){
        ImGui::SetWindowFocus(uiTitle("engineg.panel.game.title").c_str());
        focusGamePending_ = false;
    }
    if(focusLayout2DPending_){
        ImGui::SetWindowFocus(
            uiTitle("engineg.panel.layout2d.title").c_str()
        );
        focusLayout2DPending_ = false;
    }
    if(focusPipelinePending_){
        ImGui::SetWindowFocus(uiTitle("engineg.panel.pipeline.title").c_str());
        focusPipelinePending_ = false;
    }
    if(focusScriptsPending_){
        ImGui::SetWindowFocus(uiTitle("engineg.panel.scripts.title").c_str());
        focusScriptsPending_ = false;
    }
    if(focusFileBrowserPending_){
        ImGui::SetWindowFocus(uiTitle("engineg.panel.files.title").c_str());
        focusFileBrowserPending_ = false;
    }
    if(focusObjectsPending_){
        ImGui::SetWindowFocus(uiTitle("engineg.panel.objects.title").c_str());
        focusObjectsPending_ = false;
    }
    if(focusInspectorPending_){
        ImGui::SetWindowFocus(
            uiTitle("engineg.panel.inspector.title").c_str()
        );
        focusInspectorPending_ = false;
    }
    if(focusProjectPending_){
        ImGui::SetWindowFocus(uiTitle("engineg.panel.project.title").c_str());
        focusProjectPending_ = false;
    }
    if(focusAudioPending_){
        ImGui::SetWindowFocus(uiTitle("engineg.panel.audio.title").c_str());
        focusAudioPending_ = false;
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
        modalError_ = Strings::getString(
            "engineg.editor.error.project_name_parent_required"
        );
        return;
    }

    const std::filesystem::path targetRoot =
        std::filesystem::path(parentText) / name;

    ProjectCreateOptions options;
    options.data.name = name;
    options.data.target = trimCopy(projectTarget_);
    options.data.engine.graphics.window.width = projectWindowWidth_;
    options.data.engine.graphics.window.height = projectWindowHeight_;
    options.data.engine.graphics.window.title = trimCopy(projectWindowTitle_);
    options.data.engine.graphics.window.resizable = projectWindowResizable_;
    const auto parseWindowCoordinate = [](const char* text) -> std::pair<bool, std::optional<int>>{
        const std::string trimmed = trimCopy(text);
        if(trimmed.empty()){
            return {true, std::nullopt};
        }
        try{
            std::size_t consumed = 0;
            const long long value = std::stoll(trimmed, &consumed, 10);
            if(consumed != trimmed.size() ||
               value < static_cast<long long>(std::numeric_limits<int>::min()) ||
               value > static_cast<long long>(std::numeric_limits<int>::max())){
                return {false, std::nullopt};
            }
            return {true, static_cast<int>(value)};
        }catch(const std::exception&){
            return {false, std::nullopt};
        }
    };
    const auto [xValid, xValue] = parseWindowCoordinate(projectWindowX_);
    const auto [yValid, yValue] = parseWindowCoordinate(projectWindowY_);
    if(!xValid || !yValid){
        modalError_ = Strings::getString(
            "engineg.editor.error.window_position_invalid"
        );
        return;
    }
    options.data.engine.graphics.window.x = xValue;
    options.data.engine.graphics.window.y = yValue;
    options.data.engine.audio.masterVolume =
        static_cast<double>(projectAudioMasterVolume_);
    options.data.engine.audio.muted = projectAudioMuted_;
    options.data.engine.logic.frameRate = projectLogicFrameRate_;
    normalizeProjectData(options.data);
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
        modalError_ = Strings::getString(
            "engineg.editor.error.project_folder_required"
        );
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
    audioGraphPanel_.reset();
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
    setStatus(Strings::format(
        "engineg.editor.status.opened",
        session_.project().data.name
    ));
    updateWindowTitle();
}

bool EditorApp::saveProject(){
    if(!session_.isOpen()){
        return false;
    }

    std::string error;
    if(!session_.save(error)){
        scheduleMessage(
            Strings::getString("engineg.message.save_failed"),
            error
        );
        return false;
    }

    modified_ = false;
    validation_ = session_.validation();
    validationDirty_ = false;
    setStatus(Strings::format(
        "engineg.editor.status.saved",
        pathText(session_.root())
    ));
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
            glfwSetWindowTitle(
                window,
                Strings::getString("engineg.editor.window_title").c_str()
            );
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
