#include "Editor.hpp"

#include "codegen/CodeGenerator.hpp"

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_vulkan.h>
#include <imgui_internal.h>

#include <nlohmann/json.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace editor {

struct BuildJob {
    enum Stage {
        Generating = 0,
        Compiling = 1
    };

    std::atomic<int> stage{Generating};
    std::atomic<bool> done{false};
    bool startRuntime = false;
    bool fullGeneration = false;
    bool codegenAttempted = false;
    bool codegenSuccess = true;
    bool buildAttempted = false;
    bool buildSuccess = false;
    bool success = false;
    int selectedObjectId = 0;
    std::vector<int> objectIds;
    std::string projectTarget;
    std::string error;
    std::string buildLog;
};

namespace {

#ifndef ENGINEG_CMAKE_EXECUTABLE
#define ENGINEG_CMAKE_EXECUTABLE "cmake"
#endif

#ifndef ENGINEG_TOOLCHAIN_DIR
#define ENGINEG_TOOLCHAIN_DIR ""
#endif

#ifndef ENGINEG_CMAKE_GENERATOR
#define ENGINEG_CMAKE_GENERATOR ""
#endif

constexpr const char* kDockSpaceId = "EngineGEditorDockSpace";
constexpr const char* kPopupNewProject = "New Project";
constexpr const char* kPopupOpenProject = "Open Project";
constexpr const char* kPopupRename = "Rename Object";
constexpr const char* kPopupDelete = "Delete Object";
constexpr const char* kPopupDiscard = "Unsaved Changes";
constexpr const char* kPopupMessage = "Message";
constexpr const char* kPopupFolderPicker = "Choose Folder";
constexpr const char* kPopupBuilding = "Building";

constexpr const char* kPresetNames[] = {
    "Empty",
    "Mesh",
    "Camera",
    "Light",
    "Rect",
    "Canvas"
};

enum Preset : int {
    PresetEmpty = 0,
    PresetMesh = 1,
    PresetCamera = 2,
    PresetLight = 3,
    PresetRect = 4,
    PresetCanvas = 5
};

std::string trimCopy(const std::string& value){
    std::size_t begin = 0;
    while(begin < value.size() &&
          (value[begin] == ' ' || value[begin] == '\t' ||
           value[begin] == '\n' || value[begin] == '\r')){
        ++begin;
    }
    std::size_t end = value.size();
    while(end > begin &&
          (value[end - 1] == ' ' || value[end - 1] == '\t' ||
           value[end - 1] == '\n' || value[end - 1] == '\r')){
        --end;
    }
    return value.substr(begin, end - begin);
}

std::string lowerAscii(std::string value){
    for(char& character : value){
        if(character >= 'A' && character <= 'Z'){
            character = static_cast<char>(character - 'A' + 'a');
        }
    }
    return value;
}

std::string pathText(const std::filesystem::path& path){
    return path.generic_string();
}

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

void normalizedViewportRect(ImVec2 position, ImVec2 size, float out[4]){
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float viewportWidth = std::max(viewport->Size.x, 1.0f);
    const float viewportHeight = std::max(viewport->Size.y, 1.0f);
    out[0] = (position.x - viewport->Pos.x) / viewportWidth;
    out[1] = (position.y - viewport->Pos.y) / viewportHeight;
    out[2] = std::max(0.0f, size.x) / viewportWidth;
    out[3] = std::max(0.0f, size.y) / viewportHeight;
}

glm::mat4 transformMatrix(const Transform& transform){
    const glm::quat rotation(
        static_cast<float>(transform.rotate.w),
        static_cast<float>(transform.rotate.x),
        static_cast<float>(transform.rotate.y),
        static_cast<float>(transform.rotate.z)
    );
    return glm::translate(
               glm::mat4(1.0f),
               glm::vec3(
                   static_cast<float>(transform.translate.x),
                   static_cast<float>(transform.translate.y),
                   static_cast<float>(transform.translate.z)
               )
           )
        * glm::mat4_cast(rotation)
        * glm::scale(
            glm::mat4(1.0f),
            glm::vec3(
                static_cast<float>(transform.scale.x),
                static_cast<float>(transform.scale.y),
                static_cast<float>(transform.scale.z)
            )
        );
}

glm::mat4 transformMatrix(const TransformData& data){
    return transformMatrix(Transform{
        {data.translate[0], data.translate[1], data.translate[2]},
        {data.rotate[0], data.rotate[1], data.rotate[2], data.rotate[3]},
        {data.scale[0], data.scale[1], data.scale[2]}
    });
}

bool projectToViewport(
    const glm::mat4& viewProjection,
    const glm::vec3& worldPosition,
    ImVec2 contentPosition,
    ImVec2 contentSize,
    ImVec2& screenPosition
){
    const glm::vec4 clip = viewProjection * glm::vec4(worldPosition, 1.0f);
    if(clip.w <= 1.0e-4f){
        return false;
    }
    const glm::vec3 ndc = glm::vec3(clip) / clip.w;
    if(ndc.z < -1.0f || ndc.z > 1.0f){
        return false;
    }
    if(ndc.x < -1.05f || ndc.x > 1.05f || ndc.y < -1.05f || ndc.y > 1.05f){
        return false;
    }
    screenPosition.x = contentPosition.x + (ndc.x * 0.5f + 0.5f) * contentSize.x;
    screenPosition.y = contentPosition.y + (1.0f - (ndc.y * 0.5f + 0.5f)) * contentSize.y;
    return true;
}

bool projectUnchecked(
    const glm::mat4& viewProjection,
    const glm::vec3& worldPosition,
    ImVec2 contentPosition,
    ImVec2 contentSize,
    ImVec2& screenPosition
){
    const glm::vec4 clip = viewProjection * glm::vec4(worldPosition, 1.0f);
    if(clip.w <= 1.0e-4f){
        return false;
    }
    const glm::vec3 ndc = glm::vec3(clip) / clip.w;
    screenPosition.x = contentPosition.x + (ndc.x * 0.5f + 0.5f) * contentSize.x;
    screenPosition.y = contentPosition.y + (1.0f - (ndc.y * 0.5f + 0.5f)) * contentSize.y;
    return true;
}

bool screenToWorldRay(
    const glm::mat4& viewProjection,
    ImVec2 mouse,
    ImVec2 contentPosition,
    ImVec2 contentSize,
    glm::vec3& origin,
    glm::vec3& direction
){
    if(contentSize.x <= 1.0f || contentSize.y <= 1.0f){
        return false;
    }
    const float ndcX =
        ((mouse.x - contentPosition.x) / contentSize.x) * 2.0f - 1.0f;
    const float ndcY =
        1.0f - ((mouse.y - contentPosition.y) / contentSize.y) * 2.0f;
    const glm::mat4 inverse = glm::inverse(viewProjection);
    glm::vec4 nearPoint = inverse * glm::vec4(ndcX, ndcY, -1.0f, 1.0f);
    glm::vec4 farPoint = inverse * glm::vec4(ndcX, ndcY, 1.0f, 1.0f);
    if(std::fabs(nearPoint.w) < 1.0e-6f ||
       std::fabs(farPoint.w) < 1.0e-6f){
        return false;
    }
    nearPoint /= nearPoint.w;
    farPoint /= farPoint.w;
    origin = glm::vec3(nearPoint);
    direction = glm::normalize(glm::vec3(farPoint) - origin);
    return true;
}

bool intersectRayWithPlane(
    const glm::vec3& origin,
    const glm::vec3& direction,
    const glm::vec3& planePoint,
    const glm::vec3& planeNormal,
    glm::vec3& intersection
){
    const float denominator = glm::dot(direction, planeNormal);
    if(std::fabs(denominator) < 1.0e-6f){
        return false;
    }
    const float distance = glm::dot(planePoint - origin, planeNormal)
        / denominator;
    if(distance <= 0.0f){
        return false;
    }
    intersection = origin + direction * distance;
    return true;
}

float pointSegmentDistance(
    ImVec2 point,
    ImVec2 segmentStart,
    ImVec2 segmentEnd,
    ImVec2* closestPoint = nullptr
){
    const float dx = segmentEnd.x - segmentStart.x;
    const float dy = segmentEnd.y - segmentStart.y;
    const float lengthSquared = dx * dx + dy * dy;
    float t = 0.0f;
    if(lengthSquared > 1.0e-6f){
        t = ((point.x - segmentStart.x) * dx + (point.y - segmentStart.y) * dy)
            / lengthSquared;
        t = std::clamp(t, 0.0f, 1.0f);
    }
    const ImVec2 closest(
        segmentStart.x + dx * t,
        segmentStart.y + dy * t
    );
    if(closestPoint != nullptr){
        *closestPoint = closest;
    }
    const float ex = point.x - closest.x;
    const float ey = point.y - closest.y;
    return std::sqrt(ex * ex + ey * ey);
}

bool pointInConvexQuad(ImVec2 point, const ImVec2* quad){
    bool hasNegative = false;
    bool hasPositive = false;
    for(int index = 0; index < 4; ++index){
        const ImVec2& first = quad[index];
        const ImVec2& second = quad[(index + 1) % 4];
        const float cross =
            (second.x - first.x) * (point.y - first.y) -
            (second.y - first.y) * (point.x - first.x);
        hasNegative = hasNegative || cross < -1.0e-4f;
        hasPositive = hasPositive || cross > 1.0e-4f;
        if(hasNegative && hasPositive){
            return false;
        }
    }
    return true;
}

void drawIconLabel(ImDrawList* drawList, ImVec2 position, ImU32 color, const char* label){
    drawList->AddText(
        ImVec2(position.x + 1.0f, position.y + 1.0f),
        IM_COL32(0, 0, 0, 170),
        label
    );
    drawList->AddText(position, color, label);
}

void drawCameraMarker(ImDrawList* drawList, ImVec2 position, const char* label){
    const ImU32 color = IM_COL32(125, 207, 255, 240);
    const ImU32 dark = IM_COL32(17, 24, 34, 230);
    drawList->AddRectFilled(
        ImVec2(position.x - 12.0f, position.y - 7.0f),
        ImVec2(position.x + 6.0f, position.y + 7.0f),
        color,
        2.0f
    );
    drawList->AddCircleFilled(ImVec2(position.x - 3.0f, position.y), 4.0f, dark);
    drawList->AddCircle(ImVec2(position.x - 3.0f, position.y), 4.0f, color, 14, 1.4f);
    drawList->AddTriangleFilled(
        ImVec2(position.x + 6.0f, position.y - 2.0f),
        ImVec2(position.x + 13.0f, position.y - 6.0f),
        ImVec2(position.x + 13.0f, position.y + 6.0f),
        color
    );
    drawIconLabel(
        drawList,
        ImVec2(position.x + 17.0f, position.y - 8.0f),
        color,
        label
    );
}

void drawLightMarker(ImDrawList* drawList, ImVec2 position, const char* label){
    const ImU32 color = IM_COL32(255, 214, 102, 240);
    drawList->AddCircleFilled(position, 4.5f, color);
    for(int ray = 0; ray < 8; ++ray){
        const float angle = static_cast<float>(ray) * 0.7853981634f;
        const glm::vec2 direction(std::cos(angle), std::sin(angle));
        drawList->AddLine(
            ImVec2(
                position.x + direction.x * 7.0f,
                position.y + direction.y * 7.0f
            ),
            ImVec2(
                position.x + direction.x * 11.0f,
                position.y + direction.y * 11.0f
            ),
            color,
            1.6f
        );
    }
    drawIconLabel(
        drawList,
        ImVec2(position.x + 15.0f, position.y - 8.0f),
        color,
        label
    );
}

constexpr int kGizmoHandleX = 0;
constexpr int kGizmoHandleY = 1;
constexpr int kGizmoHandleZ = 2;
constexpr int kGizmoHandlePlaneYZ = 3; // plane normal X
constexpr int kGizmoHandlePlaneXZ = 4; // plane normal Y
constexpr int kGizmoHandlePlaneXY = 5; // plane normal Z
constexpr int kGizmoHandleUniform = 6;

struct SceneMarkerHit {
    int objectId = 0;
    ImVec2 position;
};

bool isGizmoPlaneHandle(int handle){
    return handle >= kGizmoHandlePlaneYZ &&
        handle <= kGizmoHandlePlaneXY;
}

int gizmoPlaneNormalAxis(int handle){
    return handle - kGizmoHandlePlaneYZ;
}

int gizmoPlaneFirstAxis(int normalAxis){
    return (normalAxis + 1) % 3;
}

int gizmoPlaneSecondAxis(int normalAxis){
    return (normalAxis + 2) % 3;
}

void attachEngineRecursive(BasicObject* object, Engine& engine){
    if(object == nullptr){
        return;
    }
    object->attachEngine(engine);
    for(BasicObject* child : object->const_children){
        attachEngineRecursive(child, engine);
    }
    for(BasicObject* child : object->dynamic_children){
        attachEngineRecursive(child, engine);
    }
}

void initBehaviorsRecursive(BasicObject* object){
    if(object == nullptr){
        return;
    }
    object->initBehaviors();
    for(BasicObject* child : object->const_children){
        initBehaviorsRecursive(child);
    }
    for(BasicObject* child : object->dynamic_children){
        initBehaviorsRecursive(child);
    }
}

void startBehaviorsRecursive(BasicObject* object){
    if(object == nullptr){
        return;
    }
    object->startBehaviors();
    for(BasicObject* child : object->const_children){
        startBehaviorsRecursive(child);
    }
    for(BasicObject* child : object->dynamic_children){
        startBehaviorsRecursive(child);
    }
}

void destroyBehaviorsRecursive(BasicObject* object){
    if(object == nullptr){
        return;
    }
    object->destroyBehaviors();
    for(BasicObject* child : object->const_children){
        destroyBehaviorsRecursive(child);
    }
    for(BasicObject* child : object->dynamic_children){
        destroyBehaviorsRecursive(child);
    }
}

void detachEngineRecursive(BasicObject* object){
    if(object == nullptr){
        return;
    }
    object->detachEngine();
    for(BasicObject* child : object->const_children){
        detachEngineRecursive(child);
    }
    for(BasicObject* child : object->dynamic_children){
        detachEngineRecursive(child);
    }
}

void attachEngineRecursive(BasicObject2D* object, Engine& engine){
    if(object == nullptr){
        return;
    }
    object->attachEngine(engine);
    for(BasicObject2D* child : object->const_children){
        attachEngineRecursive(child, engine);
    }
    for(BasicObject2D* child : object->dynamic_children){
        attachEngineRecursive(child, engine);
    }
}

void initBehaviorsRecursive(BasicObject2D* object){
    if(object == nullptr){
        return;
    }
    object->initBehaviors();
    for(BasicObject2D* child : object->const_children){
        initBehaviorsRecursive(child);
    }
    for(BasicObject2D* child : object->dynamic_children){
        initBehaviorsRecursive(child);
    }
}

void startBehaviorsRecursive(BasicObject2D* object){
    if(object == nullptr){
        return;
    }
    object->startBehaviors();
    for(BasicObject2D* child : object->const_children){
        startBehaviorsRecursive(child);
    }
    for(BasicObject2D* child : object->dynamic_children){
        startBehaviorsRecursive(child);
    }
}

void destroyBehaviorsRecursive(BasicObject2D* object){
    if(object == nullptr){
        return;
    }
    object->destroyBehaviors();
    for(BasicObject2D* child : object->const_children){
        destroyBehaviorsRecursive(child);
    }
    for(BasicObject2D* child : object->dynamic_children){
        destroyBehaviorsRecursive(child);
    }
}

void detachEngineRecursive(BasicObject2D* object){
    if(object == nullptr){
        return;
    }
    object->detachEngine();
    for(BasicObject2D* child : object->const_children){
        detachEngineRecursive(child);
    }
    for(BasicObject2D* child : object->dynamic_children){
        detachEngineRecursive(child);
    }
}

struct BuildProcessOutcome {
    bool success = false;
    std::string error;
    std::string log;
};

std::string readBuildLog(const std::filesystem::path& path){
    std::ifstream stream(path, std::ios::binary);
    if(!stream){
        return {};
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    std::string text = buffer.str();
    if(text.size() > 120000){
        text = text.substr(text.size() - 120000);
    }
    return text;
}

std::string buildLogTail(const std::string& log, std::size_t maxCharacters){
    if(log.size() <= maxCharacters){
        return log;
    }
    return log.substr(log.size() - maxCharacters);
}

BuildProcessOutcome runProjectBuildProcess(
    const std::filesystem::path& projectRoot,
    const std::string& projectTarget,
    const std::string& cmakeTarget
){
    BuildProcessOutcome outcome;
    namespace fs = std::filesystem;
    const fs::path binDir = projectRoot / "Bin";
    const fs::path logPath = binDir / "build.log";

    std::error_code filesystemError;
    fs::create_directories(binDir, filesystemError);
    if(filesystemError){
        outcome.error = "Cannot create project Bin folder: " +
            filesystemError.message();
        return outcome;
    }

    const std::string cmake = ENGINEG_CMAKE_EXECUTABLE;
    const fs::path toolchainDir(ENGINEG_TOOLCHAIN_DIR);
    const std::string generator = ENGINEG_CMAKE_GENERATOR;
    const std::string configDir = pathText(
        fs::path(ENGINEG_SOURCE_DIR) / "cmake"
    );

    std::vector<std::string> configureArguments{
        cmake,
        "-S",
        ".",
        "-B",
        "Bin/build"
    };
    if(!generator.empty()){
        configureArguments.push_back("-G");
        configureArguments.push_back(generator);
    }
    configureArguments.push_back("-DEngineG_DIR=" + configDir);

    int exitCode = 0;
    if(!engineg::platform::runProcess(
           configureArguments,
           projectRoot,
           logPath,
           false,
           toolchainDir,
           exitCode,
           outcome.error
       )){
        outcome.log = readBuildLog(logPath);
        return outcome;
    }
    if(exitCode != 0){
        outcome.error = "CMake configure failed (exit code " +
            std::to_string(exitCode) + ").";
        outcome.log = readBuildLog(logPath);
        return outcome;
    }

    std::vector<std::string> buildArguments{
        cmake,
        "--build",
        "Bin/build"
    };
    if(!cmakeTarget.empty()){
        buildArguments.push_back("--target");
        buildArguments.push_back(cmakeTarget);
    }
    buildArguments.push_back("--parallel");
    buildArguments.push_back("4");

    if(!engineg::platform::runProcess(
           buildArguments,
           projectRoot,
           logPath,
           true,
           toolchainDir,
           exitCode,
           outcome.error
       )){
        outcome.log = readBuildLog(logPath);
        return outcome;
    }
    outcome.log = readBuildLog(logPath);
    if(exitCode != 0){
        outcome.error = "Build command failed (exit code " +
            std::to_string(exitCode) + ").";
        return outcome;
    }

    if(cmakeTarget.empty()){
        const fs::path executable =
            binDir /
            engineg::platform::executableFileName(projectTarget);
        if(!fs::is_regular_file(executable)){
            outcome.error = "Build finished but " +
                pathText(executable) + " was not produced.";
            return outcome;
        }
    }

    outcome.success = true;
    return outcome;
}

void runBuildJob(
    std::shared_ptr<BuildJob> job,
    Project project,
    std::filesystem::path projectRoot
){
    try{
        if(job->codegenAttempted){
            job->stage.store(
                BuildJob::Generating,
                std::memory_order_release
            );
            std::string codegenError;
            if(job->fullGeneration){
                job->codegenSuccess = CodeGenerator::generate(
                    project,
                    projectRoot,
                    codegenError
                );
            }else{
                job->codegenSuccess = true;
                for(const int objectId : job->objectIds){
                    if(!CodeGenerator::generateObject(
                           project,
                           projectRoot,
                           objectId,
                           codegenError
                       )){
                        job->codegenSuccess = false;
                        break;
                    }
                }
            }
            if(!job->codegenSuccess){
                job->error = codegenError.empty()
                    ? "Code generation failed."
                    : codegenError;
                job->success = false;
                job->done.store(true, std::memory_order_release);
                return;
            }
        }

        job->stage.store(
            BuildJob::Compiling,
            std::memory_order_release
        );
        job->buildAttempted = true;
        const std::string cmakeTarget = job->startRuntime
            ? job->projectTarget + "Runtime"
            : std::string{};
        BuildProcessOutcome outcome = runProjectBuildProcess(
            projectRoot,
            job->projectTarget,
            cmakeTarget
        );
        job->buildSuccess = outcome.success;
        job->buildLog = outcome.log;
        job->error = outcome.error;
        job->success = job->codegenSuccess && outcome.success;
    }catch(const std::exception& exception){
        job->error = std::string("Build job failed: ") + exception.what();
        job->success = false;
    }catch(...){
        job->error = "Build job failed.";
        job->success = false;
    }
    job->done.store(true, std::memory_order_release);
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
        if(!state.is_object() || !state.contains("recentProjects") ||
           !state["recentProjects"].is_array()){
            return;
        }

        for(const nlohmann::json& entry : state["recentProjects"]){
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
    }catch(const nlohmann::json::exception&){
        recentProjects_.clear();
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

    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if(!stream){
        return;
    }
    stream << state.dump(4, ' ', false) << '\n';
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
    }
    if(!popupOpen && session_.isOpen()){
        if(ImGui::IsKeyPressed(ImGuiKey_F1, false)){
            focusScenePending_ = true;
        }
        if(ImGui::IsKeyPressed(ImGuiKey_F2, false)){
            focusGamePending_ = true;
        }
        if(ImGui::IsKeyPressed(ImGuiKey_F7, false)){
            generateProjectCode();
        }
        if(io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_B, false)){
            buildProject();
        }
    }

    drawMenuBar();

    if(session_.isOpen()){
        ensureSelection();
        drawDockSpaceAndPanels();
    }else{
        drawWelcome();
    }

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
        if(ImGui::MenuItem("Exit", "Alt+F4")){
            requestAction(PendingAction::Quit);
        }
        ImGui::EndMenu();
    }

    if(ImGui::BeginMenu("View")){
        if(ImGui::MenuItem("Reset Layout", nullptr, false, projectOpen)){
            layoutPending_ = true;
        }
        ImGui::Separator();
        if(ImGui::MenuItem("Scene", "F1", false, projectOpen)){
            focusScenePending_ = true;
        }
        if(ImGui::MenuItem("Game", "F2", false, projectOpen)){
            focusGamePending_ = true;
        }
        ImGui::EndMenu();
    }

    if(ImGui::BeginMenu("Tools", projectOpen)){
        const auto toolItem = [&](const char* label, TransformTool tool){
            if(ImGui::MenuItem(label, nullptr, activeTool_ == tool)){
                if(gizmoDragging_){
                    endGizmoDrag();
                }
                activeTool_ = tool;
                sceneLeftDragActive_ = false;
                sceneLeftDragging_ = false;
            }
        };
        toolItem("View", TransformTool::View);
        toolItem("Move", TransformTool::Move);
        toolItem("Rotate", TransformTool::Rotate);
        toolItem("Scale", TransformTool::Scale);
        ImGui::EndMenu();
    }

    if(ImGui::BeginMenu("Project", projectOpen)){
        if(ImGui::MenuItem("Generate Code", "F7")){
            generateProjectCode();
        }
        if(ImGui::MenuItem("Build Project", "Ctrl+B")){
            buildProject();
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
        ImGui::DockBuilderDockWindow("Inspector", inspector);
        ImGui::DockBuilderDockWindow("Project", project);
        ImGui::DockBuilderDockWindow("Game", remaining);
        ImGui::DockBuilderDockWindow("Scene", remaining);
        ImGui::DockBuilderFinish(dockspaceId);
        focusScenePending_ = true;
        layoutPending_ = false;
    }

    drawObjectsPanel();
    drawInspectorPanel();
    drawProjectPanel();
    drawScenePanel();
    drawGamePanel();
    if(focusScenePending_){
        ImGui::SetWindowFocus("Scene");
        focusScenePending_ = false;
    }
    if(focusGamePending_){
        ImGui::SetWindowFocus("Game");
        focusGamePending_ = false;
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

void EditorApp::drawObjectNode(int id, std::unordered_set<int>& visited){
    Project& project = session_.project();
    const auto found = project.objects.find(id);
    if(found == project.objects.end() || !visited.insert(id).second){
        return;
    }

    ObjectData& object = found->second;
    bool hasChildren = false;
    for(const int childId : object.children){
        const ObjectData* child = project.findObject(childId);
        if(child != nullptr &&
           child->world == object.world &&
           visited.count(childId) == 0){
            hasChildren = true;
            break;
        }
    }

    ImGuiTreeNodeFlags flags =
        ImGuiTreeNodeFlags_OpenOnArrow |
        ImGuiTreeNodeFlags_SpanAvailWidth |
        ImGuiTreeNodeFlags_DefaultOpen;
    if(id == selectedObjectId_){
        flags |= ImGuiTreeNodeFlags_Selected;
    }
    if(!hasChildren){
        flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    }

    std::string label = object.name;
    if(isRootObject(id)){
        label += " (root)";
    }
    if(object.props.camera.has_value()){
        label += "  [Camera]";
    }
    if(object.props.light.has_value()){
        label += "  [Light]";
    }

    const bool open = ImGui::TreeNodeEx(
        reinterpret_cast<void*>(static_cast<intptr_t>(id)),
        flags,
        "%s",
        label.c_str()
    );

    if(ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()){
        selectedObjectId_ = id;
    }
    if(ImGui::IsItemHovered()){
        ImGui::SetTooltip(
            "ID %d\nClass: %s\nWorld: %s",
            id,
            object.className.c_str(),
            worldName(object.world)
        );
    }
    if(ImGui::IsItemHovered() &&
       ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)){
        renameCandidateId_ = id;
        std::snprintf(renameBuffer_, sizeof(renameBuffer_), "%s", object.name.c_str());
        modalError_.clear();
        renamePopupRequested_ = true;
    }

    if(open && hasChildren){
        for(const int childId : object.children){
            const ObjectData* child = project.findObject(childId);
            if(child == nullptr || child->world != object.world){
                continue;
            }
            drawObjectNode(childId, visited);
        }
        ImGui::TreePop();
    }
}

std::string EditorApp::uniqueClassName(const std::string& base) const{
    std::unordered_set<std::string> existing;
    for(const auto& entry : session_.project().objects){
        existing.insert(lowerAscii(entry.second.className));
    }

    if(existing.count(lowerAscii(base)) == 0){
        return base;
    }

    for(int suffix = 1; ; ++suffix){
        const std::string candidate = base + std::to_string(suffix);
        if(existing.count(lowerAscii(candidate)) == 0){
            return candidate;
        }
    }
}

void EditorApp::addObjectFromPreset(){
    if(!session_.isOpen()){
        return;
    }

    Project& project = session_.project();
    const ObjectData* selected = selectedObject();
    World world = World::ThreeD;

    switch(newObjectPreset_){
        case PresetMesh:
        case PresetCamera:
        case PresetLight:
            world = World::ThreeD;
            break;
        case PresetRect:
        case PresetCanvas:
            world = World::TwoD;
            break;
        default:
            world = selected != nullptr ? selected->world : World::ThreeD;
            break;
    }

    const int worldRoot =
        world == World::ThreeD ? project.engine.world3D : project.engine.ui2D;
    if(project.findObject(worldRoot) == nullptr){
        scheduleMessage(
            "Cannot Add Object",
            std::string("The ") + worldName(world) + " root object is missing."
        );
        return;
    }

    const int parentId =
        selected != nullptr && selected->world == world ? selected->id : worldRoot;

    const char* baseName = "Object";
    switch(newObjectPreset_){
        case PresetMesh:
            baseName = "MeshObject";
            break;
        case PresetCamera:
            baseName = "CameraObject";
            break;
        case PresetLight:
            baseName = "LightObject";
            break;
        case PresetRect:
            baseName = "RectObject";
            break;
        case PresetCanvas:
            baseName = "CanvasObject";
            break;
        default:
            break;
    }

    const std::string className = uniqueClassName(baseName);
    ObjectData object = makeObjectData(0, world, className, className);
    object.parent = parentId;

    double nextZ = 0.0;
    for(const auto& entry : project.objects){
        if(entry.second.world == World::TwoD && entry.second.transform2D.has_value()){
            nextZ = std::max(nextZ, entry.second.transform2D->position[2]);
        }
    }
    nextZ += 1.0;

    if(world == World::TwoD){
        object.transform2D->position = {0.1, 0.1, nextZ};
        object.transform2D->width = 0.25;
        object.transform2D->height = 0.25;
    }

    switch(newObjectPreset_){
        case PresetMesh:
            object.props.mesh = MeshPropData{};
            object.props.shader = ShaderPropData{"mesh.json"};
            break;
        case PresetCamera:
            object.props.camera = CameraPropData{};
            break;
        case PresetLight:
            object.props.light = LightPropData{};
            break;
        case PresetRect:
            object.props.rect = Rect2DPropData{};
            break;
        case PresetCanvas:
            object.transform2D->width = 0.5;
            object.transform2D->height = 0.5;
            object.props.canvas = CanvasPropData{};
            break;
        default:
            break;
    }

    ObjectData& added = project.addObject(std::move(object));
    selectedObjectId_ = added.id;
    if(ObjectData* parent = project.findObject(parentId)){
        parent->children.push_back(added.id);
    }
    markStructureModified();
    setStatus("Added " + added.className);
}

int EditorApp::duplicateSubtree(int sourceId, int parentId){
    Project& project = session_.project();
    const ObjectData* sourcePointer = project.findObject(sourceId);
    if(sourcePointer == nullptr){
        return 0;
    }

    const ObjectData source = *sourcePointer;
    ObjectData copy = source;
    copy.id = 0;
    copy.parent = parentId;
    copy.children.clear();
    copy.name += " Copy";
    copy.className = uniqueClassName(source.className + "Copy");
    if(copy.props.graphicPipeInput.has_value()){
        copy.props.graphicPipeInput->pipe = 0;
    }
    if(copy.props.canvas.has_value()){
        copy.props.canvas->pipe = 0;
    }

    ObjectData& added = project.addObject(std::move(copy));
    const int newId = added.id;

    for(const int childId : source.children){
        const ObjectData* child = project.findObject(childId);
        if(child == nullptr || child->world != source.world){
            continue;
        }
        const int childCopyId = duplicateSubtree(childId, newId);
        if(childCopyId != 0){
            added.children.push_back(childCopyId);
        }
    }

    return newId;
}

void EditorApp::duplicateSelectedObject(){
    ObjectData* source = selectedObject();
    if(source == nullptr || isRootObject(source->id)){
        return;
    }

    const int parentId = source->parent;
    const int newId = duplicateSubtree(source->id, parentId);
    if(newId == 0){
        return;
    }

    Project& project = session_.project();
    if(ObjectData* parent = project.findObject(parentId)){
        const auto position = std::find(
            parent->children.begin(),
            parent->children.end(),
            source->id
        );
        if(position != parent->children.end()){
            parent->children.insert(position + 1, newId);
        }else{
            parent->children.push_back(newId);
        }
    }

    selectedObjectId_ = newId;
    markStructureModified();
    setStatus("Duplicated object");
}

void EditorApp::collectSubtreeIds(int id, std::unordered_set<int>& ids) const{
    if(!session_.isOpen() || !ids.insert(id).second){
        return;
    }
    const ObjectData* object = session_.project().findObject(id);
    if(object == nullptr){
        return;
    }
    for(const int childId : object->children){
        collectSubtreeIds(childId, ids);
    }
}

void EditorApp::deleteSubtree(int id){
    Project& project = session_.project();
    if(project.findObject(id) == nullptr || isRootObject(id)){
        return;
    }

    std::unordered_set<int> ids;
    collectSubtreeIds(id, ids);

    const auto objectIt = project.objects.find(id);
    if(objectIt == project.objects.end()){
        return;
    }
    const int parentId = objectIt->second.parent;
    if(ObjectData* parent = project.findObject(parentId)){
        parent->children.erase(
            std::remove(parent->children.begin(), parent->children.end(), id),
            parent->children.end()
        );
    }
    for(const int removeId : ids){
        project.objects.erase(removeId);
    }
}

void EditorApp::requestRenameSelected(){
    if(const ObjectData* object = selectedObject()){
        renameCandidateId_ = object->id;
        std::snprintf(
            renameBuffer_,
            sizeof(renameBuffer_),
            "%s",
            object->name.c_str()
        );
        modalError_.clear();
        renamePopupRequested_ = true;
    }
}

void EditorApp::requestDeleteSelected(){
    ObjectData* object = selectedObject();
    if(object == nullptr || isRootObject(object->id)){
        return;
    }
    deleteCandidateId_ = object->id;
    modalError_.clear();
    deletePopupRequested_ = true;
}

void EditorApp::performRename(){
    ObjectData* object = session_.isOpen()
        ? session_.project().findObject(renameCandidateId_)
        : nullptr;
    if(object == nullptr){
        modalError_ = "The selected object no longer exists.";
        return;
    }

    const std::string name = trimCopy(renameBuffer_);
    if(name.empty()){
        modalError_ = "Name must not be empty.";
        return;
    }

    object->name = name;
    markObjectModified(object->id);
    setStatus("Renamed object");
    ImGui::CloseCurrentPopup();
}

void EditorApp::performDelete(){
    ObjectData* object = session_.isOpen()
        ? session_.project().findObject(deleteCandidateId_)
        : nullptr;
    if(object == nullptr){
        ImGui::CloseCurrentPopup();
        return;
    }

    const int parentId = object->parent;
    deleteSubtree(object->id);
    if(session_.project().findObject(parentId) != nullptr){
        selectedObjectId_ = parentId;
    }else{
        selectedObjectId_ = 0;
        ensureSelection();
    }
    markStructureModified();
    setStatus("Deleted object and its descendants");
    ImGui::CloseCurrentPopup();
}

void EditorApp::drawObjectsPanel(){
    ImGui::Begin("Objects", nullptr, ImGuiWindowFlags_NoCollapse);

    if(!session_.isOpen()){
        ImGui::End();
        return;
    }

    Project& project = session_.project();

    ImGui::SetNextItemWidth(150.0f);
    ImGui::Combo(
        "##objectPreset",
        &newObjectPreset_,
        kPresetNames,
        static_cast<int>(IM_ARRAYSIZE(kPresetNames))
    );
    ImGui::SameLine();
    if(ImGui::Button("Add")){
        addObjectFromPreset();
    }

    const ObjectData* selected = selectedObject();
    const bool canRename = selected != nullptr;
    const bool canDeleteOrDuplicate =
        selected != nullptr && !isRootObject(selected->id);

    ImGui::BeginDisabled(!canRename);
    if(ImGui::Button("Rename")){
        requestRenameSelected();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!canDeleteOrDuplicate);
    if(ImGui::Button("Duplicate")){
        duplicateSelectedObject();
    }
    ImGui::SameLine();
    if(ImGui::Button("Delete")){
        requestDeleteSelected();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!canRename);
    if(ImGui::Button("Deselect")){
        selectedObjectId_ = 0;
    }
    ImGui::EndDisabled();

    ImGui::Separator();

    std::unordered_set<int> visited;

    ImGui::SeparatorText("3D");
    if(project.findObject(project.engine.world3D) != nullptr){
        drawObjectNode(project.engine.world3D, visited);
    }else{
        ImGui::TextDisabled("3D root object is missing.");
    }

    ImGui::SeparatorText("2D");
    if(project.findObject(project.engine.ui2D) != nullptr){
        drawObjectNode(project.engine.ui2D, visited);
    }else{
        ImGui::TextDisabled("2D root object is missing.");
    }

    ImGui::Separator();
    ImGui::TextDisabled("Objects: %zu  Pipes: %zu", project.objects.size(), project.engine.pipes.size());
    ImGui::TextDisabled("Preview: LMB orbit, RMB look, MMB pan, Wheel zoom, WASD/QE move");

    ImGui::End();
}

void EditorApp::drawInspectorPanel(){
    ImGui::Begin("Inspector", nullptr, ImGuiWindowFlags_NoCollapse);

    ObjectData* object = selectedObject();
    if(object == nullptr){
        ImGui::TextDisabled("Select an object in the Objects panel.");
        ImGui::End();
        return;
    }

    ImGui::Text("ID %d  |  %s", object->id, worldName(object->world));
    ImGui::TextWrapped("Class: %s", object->className.c_str());

    bool changed = false;

    ImGui::SeparatorText("Transform");
    if(object->transform.has_value()){
        TransformData& transform = *object->transform;
        changed |= ImGui::DragScalarN(
            "Translate",
            ImGuiDataType_Double,
            transform.translate.data(),
            3,
            0.01f,
            nullptr,
            nullptr,
            "%.3f"
        );
        changed |= ImGui::DragScalarN(
            "Rotate",
            ImGuiDataType_Double,
            transform.rotate.data(),
            4,
            0.01f,
            nullptr,
            nullptr,
            "%.3f"
        );
        changed |= ImGui::DragScalarN(
            "Scale",
            ImGuiDataType_Double,
            transform.scale.data(),
            3,
            0.01f,
            nullptr,
            nullptr,
            "%.3f"
        );
    }
    if(object->transform2D.has_value()){
        Transform2DData& transform = *object->transform2D;
        changed |= ImGui::DragScalarN(
            "Position",
            ImGuiDataType_Double,
            transform.position.data(),
            3,
            0.01f,
            nullptr,
            nullptr,
            "%.3f"
        );
        changed |= ImGui::DragScalar(
            "Width",
            ImGuiDataType_Double,
            &transform.width,
            0.01f,
            nullptr,
            nullptr,
            "%.3f"
        );
        changed |= ImGui::DragScalar(
            "Height",
            ImGuiDataType_Double,
            &transform.height,
            0.01f,
            nullptr,
            nullptr,
            "%.3f"
        );
    }

    if(object->props.mesh.has_value()){
        ImGui::PushID("mesh");
        ImGui::SeparatorText("Mesh");
        MeshPropData& mesh = *object->props.mesh;
        char source[1024];
        std::snprintf(source, sizeof(source), "%s", mesh.source.c_str());
        if(ImGui::InputText("Source", source, sizeof(source))){
            mesh.source = source;
            changed = true;
        }
        changed |= ImGui::DragScalarN(
            "Color",
            ImGuiDataType_Double,
            mesh.color.data(),
            3,
            0.01f,
            nullptr,
            nullptr,
            "%.3f"
        );
        ImGui::PopID();
    }

    if(object->props.shader.has_value()){
        ImGui::PushID("shader");
        ImGui::SeparatorText("Shader");
        ShaderPropData& shader = *object->props.shader;
        char config[512];
        std::snprintf(config, sizeof(config), "%s", shader.config.c_str());
        if(ImGui::InputText("Config", config, sizeof(config))){
            shader.config = config;
            changed = true;
        }
        ImGui::PopID();
    }

    if(object->props.camera.has_value()){
        ImGui::PushID("camera");
        ImGui::SeparatorText("Camera");
        CameraPropData& camera = *object->props.camera;
        changed |= ImGui::DragScalar(
            "FOV", ImGuiDataType_Double, &camera.fov, 0.01f,
            nullptr, nullptr, "%.4f"
        );
        changed |= ImGui::DragScalar(
            "Near", ImGuiDataType_Double, &camera.nearPlane, 0.01f,
            nullptr, nullptr, "%.4f"
        );
        changed |= ImGui::DragScalar(
            "Far", ImGuiDataType_Double, &camera.farPlane, 1.0f,
            nullptr, nullptr, "%.4f"
        );
        changed |= ImGui::Checkbox("Ray tracing", &camera.rayTracing);
        changed |= ImGui::DragInt(
            "Supersampling",
            &camera.rayTracingSupersampling,
            0.1f,
            1,
            16
        );
        ImGui::PopID();
    }

    if(object->props.light.has_value()){
        ImGui::PushID("light");
        ImGui::SeparatorText("Light");
        LightPropData& light = *object->props.light;
        const char* const types[] = {"directional", "point"};
        int typeIndex = light.type == "point" ? 1 : 0;
        if(ImGui::Combo("Type", &typeIndex, types, 2)){
            light.type = types[typeIndex];
            changed = true;
        }
        changed |= ImGui::DragScalarN(
            "Color",
            ImGuiDataType_Double,
            light.color.data(),
            3,
            0.01f,
            nullptr,
            nullptr,
            "%.3f"
        );
        changed |= ImGui::DragScalar(
            "Intensity",
            ImGuiDataType_Double,
            &light.intensity,
            0.05f,
            nullptr,
            nullptr,
            "%.3f"
        );
        changed |= ImGui::DragScalar(
            "Range", ImGuiDataType_Double, &light.range, 0.1f,
            nullptr, nullptr, "%.3f"
        );
        ImGui::PopID();
    }

    if(object->props.graphicPipeInput.has_value()){
        ImGui::PushID("graphicPipeInput");
        ImGui::SeparatorText("Graphic Pipe Input");
        GraphicPipeInputPropData& input = *object->props.graphicPipeInput;
        changed |= ImGui::DragInt("Pipe", &input.pipe, 0.1f, 0, 999999);
        ImGui::PopID();
    }

    if(object->props.animator.has_value()){
        ImGui::PushID("animator");
        ImGui::SeparatorText("Animator");
        AnimatorPropData& animator = *object->props.animator;
        char clip[256];
        std::snprintf(clip, sizeof(clip), "%s", animator.clip.c_str());
        if(ImGui::InputText("Clip", clip, sizeof(clip))){
            animator.clip = clip;
            changed = true;
        }
        changed |= ImGui::DragFloat("Speed", &animator.speed, 0.01f);
        changed |= ImGui::Checkbox("Loop", &animator.loop);
        changed |= ImGui::Checkbox("Autoplay", &animator.autoplay);
        ImGui::PopID();
    }

    if(object->props.rect.has_value()){
        ImGui::PushID("rect");
        ImGui::SeparatorText("Rect");
        Rect2DPropData& rect = *object->props.rect;
        changed |= ImGui::DragScalarN(
            "Color",
            ImGuiDataType_Double,
            rect.color.data(),
            4,
            0.01f,
            nullptr,
            nullptr,
            "%.3f"
        );
        ImGui::PopID();
    }

    if(object->props.canvas.has_value()){
        ImGui::PushID("canvas");
        ImGui::SeparatorText("Canvas");
        CanvasPropData& canvas = *object->props.canvas;
        changed |= ImGui::DragInt("Pipe", &canvas.pipe, 0.1f, 0, 999999);
        ImGui::PopID();
    }

    ImGui::SeparatorText("Behaviors");
    if(object->behaviors.empty()){
        ImGui::TextDisabled("No scripts attached.");
    }else{
        for(const std::string& behavior : object->behaviors){
            ImGui::BulletText("%s", behavior.c_str());
        }
    }

    if(changed){
        markObjectModified(object->id);
    }

    ImGui::End();
}

void EditorApp::drawProjectPanel(){
    ImGui::Begin("Project", nullptr, ImGuiWindowFlags_NoCollapse);

    if(!session_.isOpen()){
        ImGui::End();
        return;
    }

    if(validationDirty_){
        refreshValidation();
    }

    const Project& project = session_.project();
    if(!statusText_.empty()){
        ImGui::TextColored(ImVec4(0.55f, 0.86f, 0.56f, 1.0f), "%s", statusText_.c_str());
    }

    ImGui::SeparatorText("Project");
    ImGui::TextWrapped("%s", pathText(session_.root()).c_str());
    ImGui::Text("Name: %s", project.data.name.c_str());
    ImGui::Text("Target: %s", project.data.target.c_str());
    ImGui::Text(
        "Window: %d x %d",
        project.data.window.width,
        project.data.window.height
    );
    ImGui::Text("Objects: %zu  Pipes: %zu", project.objects.size(), project.engine.pipes.size());
    if(modified_){
        ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.35f, 1.0f), "Unsaved changes");
    }else{
        ImGui::TextDisabled("Saved");
    }

    if(ImGui::Button("Save")){
        saveProject();
    }
    ImGui::SameLine();
    if(ImGui::Button("Close Project")){
        requestAction(PendingAction::CloseProject);
    }
    ImGui::SameLine();
    if(ImGui::Button("Generate")){
        generateProjectCode();
    }
    ImGui::SameLine();
    if(ImGui::Button("Build")){
        buildProject();
    }

    ImGui::SeparatorText("Validation");
    if(validation_.issues.empty()){
        ImGui::TextColored(ImVec4(0.55f, 0.86f, 0.56f, 1.0f), "No problems found.");
    }else{
        for(const ValidationIssue& issue : validation_.issues){
            const bool isError = issue.severity == Severity::Error;
            const ImVec4 color = isError
                ? ImVec4(1.0f, 0.46f, 0.46f, 1.0f)
                : ImVec4(1.0f, 0.80f, 0.35f, 1.0f);
            ImGui::PushStyleColor(ImGuiCol_Text, color);
            ImGui::TextWrapped(
                "%s: %s",
                issue.location.c_str(),
                issue.message.c_str()
            );
            ImGui::PopStyleColor();
        }
    }

    const std::string& previewErrors =
        displayedPreviewMode_ == PreviewMode::Scene
            ? scenePreview_.errors()
            : gamePreview_.errors();
    if(!previewErrors.empty()){
        ImGui::SeparatorText("Preview");
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.80f, 0.35f, 1.0f));
        ImGui::TextWrapped("%s", previewErrors.c_str());
        ImGui::PopStyleColor();
    }

    if(!buildLog_.empty()){
        ImGui::SeparatorText("Build Log");
        ImGui::BeginChild("##buildLog", ImVec2(0.0f, 160.0f), true);
        ImGui::TextUnformatted(buildLog_.c_str());
        ImGui::EndChild();
    }

    ImGui::End();
}

bool EditorApp::selectedObjectWorld(
    glm::mat4& world,
    glm::mat4& parentWorld
) const{
    const ObjectData* selected = selectedObject();
    if(selected == nullptr ||
       selected->world != World::ThreeD ||
       !selected->transform.has_value()){
        return false;
    }

    std::vector<const ObjectData*> chain;
    std::unordered_set<int> visited;
    int id = selected->id;
    while(id > 0){
        const ObjectData* object = session_.project().findObject(id);
        if(object == nullptr || !visited.insert(id).second){
            break;
        }
        chain.push_back(object);
        id = object->parent;
    }
    if(chain.empty() || chain.front() != selected){
        return false;
    }

    glm::mat4 current(1.0f);
    parentWorld = glm::mat4(1.0f);
    for(int index = static_cast<int>(chain.size()) - 1; index >= 0; --index){
        if(index == 0){
            parentWorld = current;
        }
        if(chain[index]->transform.has_value()){
            current *= transformMatrix(*chain[index]->transform);
        }
    }
    world = current;
    return true;
}

void EditorApp::endGizmoDrag(){
    gizmoDragging_ = false;
    gizmoDragObjectId_ = 0;
    gizmoDragHandle_ = -1;
}

void EditorApp::applyGizmoDrag(
    float contentX,
    float contentY,
    float contentWidth,
    float contentHeight
){
    if(!gizmoDragging_ || !session_.isOpen()){
        endGizmoDrag();
        return;
    }

    ObjectData* object = session_.project().findObject(gizmoDragObjectId_);
    if(object == nullptr || !object->transform.has_value()){
        endGizmoDrag();
        return;
    }

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const float deltaX = mouse.x - gizmoDragStartMouse_[0];
    const float deltaY = mouse.y - gizmoDragStartMouse_[1];
    const float projected =
        deltaX * gizmoAxisScreen_[0] + deltaY * gizmoAxisScreen_[1];
    TransformData& transform = *object->transform;

    if(gizmoDragTool_ == TransformTool::Move){
        glm::vec3 worldPosition;
        if(isGizmoPlaneHandle(gizmoDragHandle_)){
            const ImVec2 contentPosition(contentX, contentY);
            const ImVec2 contentSize(contentWidth, contentHeight);
            const EditorCamera3D& camera = scenePreview_.editorCamera();
            const glm::mat4 cameraWorld =
                transformMatrix(camera.transform);
            const float aspect = contentWidth / contentHeight;
            const glm::mat4 projection = glm::perspective(
                static_cast<float>(camera.camera.fov),
                aspect,
                static_cast<float>(camera.camera.nearPlane),
                static_cast<float>(camera.camera.farPlane)
            );
            const glm::mat4 viewProjection =
                projection * glm::inverse(cameraWorld);
            glm::vec3 rayOrigin;
            glm::vec3 rayDirection;
            glm::vec3 planeHit;
            if(!screenToWorldRay(
                   viewProjection,
                   mouse,
                   contentPosition,
                   contentSize,
                   rayOrigin,
                   rayDirection
               ) ||
               !intersectRayWithPlane(
                   rayOrigin,
                   rayDirection,
                   gizmoStartCenter_,
                   gizmoAxisWorld_,
                   planeHit
               )){
                return;
            }
            worldPosition = gizmoStartCenter_ +
                (planeHit - gizmoStartPlaneHit_);
        }else{
            if(gizmoDragHandle_ < kGizmoHandleX ||
               gizmoDragHandle_ > kGizmoHandleZ){
                endGizmoDrag();
                return;
            }
            const float amount =
                projected / std::max(gizmoAxisPixels_, 0.0001f);
            worldPosition =
                gizmoStartCenter_ + gizmoAxisWorld_ * amount;
        }
        const glm::vec3 localPosition = glm::vec3(
            glm::inverse(gizmoStartParentWorld_) *
            glm::vec4(worldPosition, 1.0f)
        );
        transform.translate = {
            localPosition.x,
            localPosition.y,
            localPosition.z
        };
    }else if(gizmoDragTool_ == TransformTool::Scale){
        int firstAxis = -1;
        int secondAxis = -1;
        int thirdAxis = -1;
        if(gizmoDragHandle_ >= kGizmoHandleX &&
           gizmoDragHandle_ <= kGizmoHandleZ){
            firstAxis = gizmoDragHandle_;
        }else if(isGizmoPlaneHandle(gizmoDragHandle_)){
            const int normalAxis =
                gizmoPlaneNormalAxis(gizmoDragHandle_);
            firstAxis = gizmoPlaneFirstAxis(normalAxis);
            secondAxis = gizmoPlaneSecondAxis(normalAxis);
        }else if(gizmoDragHandle_ == kGizmoHandleUniform){
            firstAxis = 0;
            secondAxis = 1;
            thirdAxis = 2;
        }else{
            endGizmoDrag();
            return;
        }
        const float factor = std::max(
            0.01f,
            1.0f + projected / std::max(gizmoAxisPixels_, 0.0001f)
        );
        if(firstAxis >= 0){
            transform.scale[firstAxis] =
                gizmoStartTransform_.scale[firstAxis] *
                static_cast<double>(factor);
        }
        if(secondAxis >= 0){
            transform.scale[secondAxis] =
                gizmoStartTransform_.scale[secondAxis] *
                static_cast<double>(factor);
        }
        if(thirdAxis >= 0){
            transform.scale[thirdAxis] =
                gizmoStartTransform_.scale[thirdAxis] *
                static_cast<double>(factor);
        }
    }else if(gizmoDragTool_ == TransformTool::Rotate){
        const float angle =
            projected / std::max(gizmoAxisPixels_, 0.0001f);
        const glm::quat startRotation(
            static_cast<float>(gizmoStartTransform_.rotate[3]),
            static_cast<float>(gizmoStartTransform_.rotate[0]),
            static_cast<float>(gizmoStartTransform_.rotate[1]),
            static_cast<float>(gizmoStartTransform_.rotate[2])
        );

        glm::mat3 parentLinear(gizmoStartParentWorld_);
        for(int column = 0; column < 3; ++column){
            const float length = glm::length(parentLinear[column]);
            if(length > 1.0e-5f){
                parentLinear[column] /= length;
            }
        }
        glm::quat parentRotation = glm::quat_cast(parentLinear);
        parentRotation = glm::length(parentRotation) > 1.0e-5f
            ? glm::normalize(parentRotation)
            : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        const glm::quat deltaWorld =
            glm::angleAxis(angle, gizmoAxisWorld_);
        const glm::quat localRotation = glm::normalize(
            glm::inverse(parentRotation) *
            deltaWorld *
            parentRotation *
            startRotation
        );
        transform.rotate = {
            localRotation.x,
            localRotation.y,
            localRotation.z,
            localRotation.w
        };
    }

    markObjectModified(gizmoDragObjectId_);
}

bool EditorApp::updateTransformGizmo(
    float contentX,
    float contentY,
    float contentWidth,
    float contentHeight
){
    gizmoHoverHandle_ = -1;
    if(!session_.isOpen() || contentWidth <= 1.0f || contentHeight <= 1.0f){
        if(gizmoDragging_){
            endGizmoDrag();
        }
        return false;
    }

    if(gizmoDragging_){
        applyGizmoDrag(
            contentX,
            contentY,
            contentWidth,
            contentHeight
        );
        if(!gizmoDragging_ || !ImGui::IsMouseDown(ImGuiMouseButton_Left)){
            endGizmoDrag();
        }
    }

    if(activeTool_ == TransformTool::View){
        if(gizmoDragging_){
            endGizmoDrag();
        }
        return false;
    }

    ObjectData* selected = selectedObject();
    if(selected == nullptr ||
       selected->world != World::ThreeD ||
       !selected->transform.has_value()){
        if(gizmoDragging_){
            endGizmoDrag();
        }
        return false;
    }
    if(gizmoDragging_ && gizmoDragObjectId_ != selected->id){
        endGizmoDrag();
    }

    glm::mat4 world;
    glm::mat4 parentWorld;
    if(!selectedObjectWorld(world, parentWorld)){
        if(gizmoDragging_){
            endGizmoDrag();
        }
        return false;
    }

    const ImVec2 contentPosition(contentX, contentY);
    const ImVec2 contentSize(contentWidth, contentHeight);
    const EditorCamera3D& camera = scenePreview_.editorCamera();
    const glm::mat4 cameraWorld = transformMatrix(camera.transform);
    const float aspect = contentWidth / contentHeight;
    const glm::mat4 projection = glm::perspective(
        static_cast<float>(camera.camera.fov),
        aspect,
        static_cast<float>(camera.camera.nearPlane),
        static_cast<float>(camera.camera.farPlane)
    );
    const glm::mat4 viewProjection =
        projection * glm::inverse(cameraWorld);

    const glm::vec3 centerWorld(world[3]);
    ImVec2 centerScreen;
    if(!projectToViewport(
           viewProjection,
           centerWorld,
           contentPosition,
           contentSize,
           centerScreen
       )){
        if(gizmoDragging_){
            endGizmoDrag();
        }
        return false;
    }

    const glm::vec3 cameraRight = glm::vec3(
        cameraWorld * glm::vec4(1.0f, 0.0f, 0.0f, 0.0f)
    );
    ImVec2 unitScreen;
    float pixelsPerUnit = 1.0f;
    if(projectUnchecked(
           viewProjection,
           centerWorld + cameraRight,
           contentPosition,
           contentSize,
           unitScreen
       )){
        pixelsPerUnit = glm::length(glm::vec2(
            unitScreen.x - centerScreen.x,
            unitScreen.y - centerScreen.y
        ));
        if(!(pixelsPerUnit > 1.0e-4f)){
            pixelsPerUnit = 1.0f;
        }
    }

    const glm::vec3 worldAxes[3] = {
        glm::vec3(1.0f, 0.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f),
        glm::vec3(0.0f, 0.0f, 1.0f)
    };
    glm::vec3 displayAxes[3] = {
        worldAxes[0], worldAxes[1], worldAxes[2]
    };
    if(activeTool_ == TransformTool::Scale){
        for(int axis = 0; axis < 3; ++axis){
            const glm::vec3 column = glm::vec3(world[axis]);
            const float length = glm::length(column);
            displayAxes[axis] = length > 1.0e-5f
                ? column / length
                : worldAxes[axis];
        }
    }

    constexpr float axisLengthPixels = 96.0f;
    constexpr float ringRadiusPixels = 82.0f;
    constexpr int ringSegments = 64;

    ImVec2 axisEnds[3]{};
    bool axisEndsValid[3] = {false, false, false};
    for(int axis = 0; axis < 3; ++axis){
        axisEndsValid[axis] = projectUnchecked(
            viewProjection,
            centerWorld + displayAxes[axis] *
                (axisLengthPixels / pixelsPerUnit),
            contentPosition,
            contentSize,
            axisEnds[axis]
        );
    }

    constexpr float planeHandleHalfPixels = 7.0f;
    ImVec2 planeHandles[3]{};
    ImVec2 planeCorners[3][4]{};
    bool planeHandlesValid[3] = {false, false, false};
    if(activeTool_ == TransformTool::Move ||
       activeTool_ == TransformTool::Scale){
        const float planeOffsetWorld =
            axisLengthPixels * 0.5f / pixelsPerUnit;
        const float planeHalfWorld =
            planeHandleHalfPixels / pixelsPerUnit;
        const float cornerSignA[4] = {-1.0f, 1.0f, 1.0f, -1.0f};
        const float cornerSignB[4] = {-1.0f, -1.0f, 1.0f, 1.0f};
        for(int normalAxis = 0; normalAxis < 3; ++normalAxis){
            const int firstAxis = gizmoPlaneFirstAxis(normalAxis);
            const int secondAxis = gizmoPlaneSecondAxis(normalAxis);
            const glm::vec3 handleWorld = centerWorld +
                (displayAxes[firstAxis] + displayAxes[secondAxis]) *
                planeOffsetWorld;
            planeHandlesValid[normalAxis] = projectUnchecked(
                viewProjection,
                handleWorld,
                contentPosition,
                contentSize,
                planeHandles[normalAxis]
            );
            if(!planeHandlesValid[normalAxis]){
                continue;
            }
            for(int corner = 0; corner < 4; ++corner){
                const glm::vec3 cornerWorld = handleWorld +
                    (displayAxes[firstAxis] * cornerSignA[corner] +
                     displayAxes[secondAxis] * cornerSignB[corner]) *
                    planeHalfWorld;
                if(!projectUnchecked(
                       viewProjection,
                       cornerWorld,
                       contentPosition,
                       contentSize,
                       planeCorners[normalAxis][corner]
                   )){
                    planeHandlesValid[normalAxis] = false;
                    break;
                }
            }
        }
    }

    ImVec2 ringPoints[3][ringSegments + 1];
    bool ringValid[3] = {true, true, true};
    if(activeTool_ == TransformTool::Rotate){
        const glm::vec3 ringU[3] = {
            worldAxes[1], worldAxes[2], worldAxes[0]
        };
        const glm::vec3 ringV[3] = {
            worldAxes[2], worldAxes[0], worldAxes[1]
        };
        const float ringRadiusWorld = ringRadiusPixels / pixelsPerUnit;
        constexpr float twoPi = 6.28318530717958647692f;
        for(int axis = 0; axis < 3; ++axis){
            for(int segment = 0; segment <= ringSegments; ++segment){
                const float angle =
                    twoPi * static_cast<float>(segment) /
                    static_cast<float>(ringSegments);
                const glm::vec3 point = centerWorld +
                    (ringU[axis] * std::cos(angle) +
                     ringV[axis] * std::sin(angle)) * ringRadiusWorld;
                if(!projectUnchecked(
                       viewProjection,
                       point,
                       contentPosition,
                       contentSize,
                       ringPoints[axis][segment]
                   )){
                    ringValid[axis] = false;
                    break;
                }
            }
        }
    }

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool mouseInViewport =
        mouse.x >= contentX &&
        mouse.x <= contentX + contentWidth &&
        mouse.y >= contentY &&
        mouse.y <= contentY + contentHeight;

    int pickedHandle = -1;
    float bestDistance = std::numeric_limits<float>::max();
    ImVec2 pickedScreenDirection(1.0f, 0.0f);
    glm::vec3 pickedAxisWorld = worldAxes[0];
    float pickedAxisPixels = pixelsPerUnit;

    if(!gizmoDragging_ && mouseInViewport){
        if(activeTool_ == TransformTool::Rotate){
            for(int axis = 0; axis < 3; ++axis){
                if(!ringValid[axis]){
                    continue;
                }
                for(int segment = 0; segment < ringSegments; ++segment){
                    const ImVec2& first = ringPoints[axis][segment];
                    const ImVec2& second = ringPoints[axis][segment + 1];
                    const float distance = pointSegmentDistance(
                        mouse,
                        first,
                        second
                    );
                    if(distance >= bestDistance){
                        continue;
                    }
                    const float dx = second.x - first.x;
                    const float dy = second.y - first.y;
                    const float length = std::sqrt(dx * dx + dy * dy);
                    if(length <= 1.0e-4f){
                        continue;
                    }
                    bestDistance = distance;
                    pickedHandle = axis;
                    pickedScreenDirection = ImVec2(dx / length, dy / length);
                    pickedAxisWorld = worldAxes[axis];
                    pickedAxisPixels = ringRadiusPixels;
                }
            }
            if(bestDistance > 6.0f){
                pickedHandle = -1;
            }
        }else{
            const float centerDistance = glm::length(glm::vec2(
                mouse.x - centerScreen.x,
                mouse.y - centerScreen.y
            ));

            // Plane handles sit inside the axes. Test their projected
            // quadrilaterals first so they win over intersecting axis lines.
            for(int normalAxis = 0; normalAxis < 3; ++normalAxis){
                if(!planeHandlesValid[normalAxis]){
                    continue;
                }
                const ImVec2 planeHandle = planeHandles[normalAxis];
                if(!pointInConvexQuad(
                       mouse,
                       planeCorners[normalAxis]
                   )){
                    continue;
                }
                pickedHandle =
                    kGizmoHandlePlaneYZ + normalAxis;
                const float dx = planeHandle.x - centerScreen.x;
                const float dy = planeHandle.y - centerScreen.y;
                const float length = std::sqrt(dx * dx + dy * dy);
                if(length > 1.0e-4f){
                    pickedScreenDirection = ImVec2(dx / length, dy / length);
                    pickedAxisPixels = length;
                }
                pickedAxisWorld = displayAxes[normalAxis];
                break;
            }

            if(pickedHandle < 0 &&
               activeTool_ == TransformTool::Scale &&
               centerDistance <= 8.0f){
                pickedHandle = kGizmoHandleUniform;
                pickedScreenDirection = ImVec2(0.0f, -1.0f);
                pickedAxisPixels = 80.0f;
                pickedAxisWorld = glm::vec3(0.0f, 1.0f, 0.0f);
            }

            if(pickedHandle < 0 && centerDistance > 7.0f){
                for(int axis = 0; axis < 3; ++axis){
                    if(!axisEndsValid[axis]){
                        continue;
                    }
                    const float distance = pointSegmentDistance(
                        mouse,
                        centerScreen,
                        axisEnds[axis]
                    );
                    if(distance >= bestDistance){
                        continue;
                    }
                    const float dx = axisEnds[axis].x - centerScreen.x;
                    const float dy = axisEnds[axis].y - centerScreen.y;
                    const float length = std::sqrt(dx * dx + dy * dy);
                    if(length <= 1.0e-4f){
                        continue;
                    }
                    bestDistance = distance;
                    pickedHandle = axis;
                    pickedScreenDirection = ImVec2(dx / length, dy / length);
                    pickedAxisWorld = displayAxes[axis];
                    pickedAxisPixels = activeTool_ == TransformTool::Scale
                        ? axisLengthPixels
                    : pixelsPerUnit;
                }
                if(bestDistance >
                   (activeTool_ == TransformTool::Scale ? 7.0f : 6.0f)){
                    pickedHandle = -1;
                }
            }
        }
        gizmoHoverHandle_ = pickedHandle;
    }

    bool consumedClick = false;
    if(!gizmoDragging_ &&
       gizmoHoverHandle_ >= 0 &&
       ImGui::IsMouseClicked(ImGuiMouseButton_Left)){
        bool canBegin = true;
        glm::vec3 startPlaneHit = centerWorld;
        if(activeTool_ == TransformTool::Move &&
           isGizmoPlaneHandle(gizmoHoverHandle_)){
            glm::vec3 rayOrigin;
            glm::vec3 rayDirection;
            canBegin = screenToWorldRay(
                           viewProjection,
                           mouse,
                           contentPosition,
                           contentSize,
                           rayOrigin,
                           rayDirection
                       ) &&
                intersectRayWithPlane(
                    rayOrigin,
                    rayDirection,
                    centerWorld,
                    pickedAxisWorld,
                    startPlaneHit
                );
        }
        if(canBegin){
            gizmoDragging_ = true;
            gizmoDragObjectId_ = selected->id;
            gizmoDragHandle_ = gizmoHoverHandle_;
            gizmoDragTool_ = activeTool_;
            gizmoDragStartMouse_[0] = mouse.x;
            gizmoDragStartMouse_[1] = mouse.y;
            gizmoAxisScreen_[0] = pickedScreenDirection.x;
            gizmoAxisScreen_[1] = pickedScreenDirection.y;
            gizmoAxisPixels_ = pickedAxisPixels;
            gizmoStartCenter_ = centerWorld;
            gizmoAxisWorld_ = pickedAxisWorld;
            gizmoStartPlaneHit_ = startPlaneHit;
            gizmoStartParentWorld_ = parentWorld;
            gizmoStartTransform_ = *selected->transform;
            consumedClick = true;
        }
    }

    const int highlightedHandle = gizmoDragging_
        ? gizmoDragHandle_
        : gizmoHoverHandle_;
    static const ImU32 axisColors[3] = {
        IM_COL32(238, 82, 92, 255),
        IM_COL32(104, 214, 116, 255),
        IM_COL32(84, 146, 255, 255)
    };
    const ImU32 highlightColor = IM_COL32(255, 220, 95, 255);
    const auto axisColor = [&](int axis){
        return axis == highlightedHandle
            ? highlightColor
            : axisColors[axis];
    };

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    if(activeTool_ == TransformTool::Move ||
       activeTool_ == TransformTool::Scale){
        for(int axis = 0; axis < 3; ++axis){
            if(!axisEndsValid[axis]){
                continue;
            }
            const ImVec2 end = axisEnds[axis];
            const float dx = end.x - centerScreen.x;
            const float dy = end.y - centerScreen.y;
            const float length = std::sqrt(dx * dx + dy * dy);
            if(length <= 1.0e-4f){
                continue;
            }
            const ImVec2 direction(dx / length, dy / length);
            const ImVec2 perpendicular(-direction.y, direction.x);
            const ImU32 color = axisColor(axis);
            const float thickness = axis == highlightedHandle ? 4.0f : 2.5f;

            if(activeTool_ == TransformTool::Move){
                const ImVec2 arrowBase(
                    end.x - direction.x * 13.0f,
                    end.y - direction.y * 13.0f
                );
                drawList->AddLine(centerScreen, arrowBase, color, thickness);
                drawList->AddTriangleFilled(
                    end,
                    ImVec2(
                        arrowBase.x + perpendicular.x * 5.5f,
                        arrowBase.y + perpendicular.y * 5.5f
                    ),
                    ImVec2(
                        arrowBase.x - perpendicular.x * 5.5f,
                        arrowBase.y - perpendicular.y * 5.5f
                    ),
                    color
                );
            }else{
                const ImVec2 boxCenter(
                    end.x - direction.x * 5.0f,
                    end.y - direction.y * 5.0f
                );
                drawList->AddLine(centerScreen, boxCenter, color, thickness);
                drawList->AddRectFilled(
                    ImVec2(boxCenter.x - 5.5f, boxCenter.y - 5.5f),
                    ImVec2(boxCenter.x + 5.5f, boxCenter.y + 5.5f),
                    color,
                    1.0f
                );
                drawList->AddRect(
                    ImVec2(boxCenter.x - 5.5f, boxCenter.y - 5.5f),
                    ImVec2(boxCenter.x + 5.5f, boxCenter.y + 5.5f),
                    IM_COL32(15, 20, 28, 220),
                    1.0f,
                    0,
                    1.0f
                );
            }

            drawIconLabel(
                drawList,
                ImVec2(
                    end.x + direction.x * 10.0f,
                    end.y + direction.y * 10.0f
                ),
                color,
                axis == 0 ? "X" : (axis == 1 ? "Y" : "Z")
            );
        }
        for(int normalAxis = 0; normalAxis < 3; ++normalAxis){
            if(!planeHandlesValid[normalAxis]){
                continue;
            }
            const int handle = kGizmoHandlePlaneYZ + normalAxis;
            const bool highlighted = highlightedHandle == handle;
            const ImU32 baseColor = axisColors[normalAxis];
            ImVec4 fillColor = ImGui::ColorConvertU32ToFloat4(baseColor);
            fillColor.w = highlighted ? 0.62f : 0.30f;
            drawList->AddConvexPolyFilled(
                planeCorners[normalAxis],
                4,
                ImGui::ColorConvertFloat4ToU32(fillColor)
            );
            drawList->AddPolyline(
                planeCorners[normalAxis],
                4,
                highlighted ? highlightColor : baseColor,
                ImDrawFlags_Closed,
                highlighted ? 2.0f : 1.2f
            );
        }

        if(activeTool_ == TransformTool::Scale){
            const bool uniformHighlighted =
                highlightedHandle == kGizmoHandleUniform;
            const ImU32 uniformColor = uniformHighlighted
                ? highlightColor
                : IM_COL32(232, 232, 232, 235);
            drawList->AddRectFilled(
                ImVec2(centerScreen.x - 8.0f, centerScreen.y - 8.0f),
                ImVec2(centerScreen.x + 8.0f, centerScreen.y + 8.0f),
                uniformColor,
                1.5f
            );
            drawList->AddRect(
                ImVec2(centerScreen.x - 8.0f, centerScreen.y - 8.0f),
                ImVec2(centerScreen.x + 8.0f, centerScreen.y + 8.0f),
                IM_COL32(15, 20, 28, 220),
                1.5f,
                0,
                1.0f
            );
            drawList->AddRect(
                ImVec2(centerScreen.x - 3.5f, centerScreen.y - 3.5f),
                ImVec2(centerScreen.x + 3.5f, centerScreen.y + 3.5f),
                IM_COL32(15, 20, 28, 130),
                0.5f,
                0,
                1.0f
            );
        }else{
            drawList->AddCircleFilled(
                centerScreen,
                3.0f,
                IM_COL32(235, 235, 235, 230)
            );
        }
    }else if(activeTool_ == TransformTool::Rotate){
        for(int axis = 0; axis < 3; ++axis){
            if(!ringValid[axis]){
                continue;
            }
            const ImU32 color = axisColor(axis);
            const float thickness = axis == highlightedHandle ? 3.5f : 2.0f;
            for(int segment = 0; segment < ringSegments; ++segment){
                drawList->AddLine(
                    ringPoints[axis][segment],
                    ringPoints[axis][segment + 1],
                    color,
                    thickness
                );
            }
        }
        drawList->AddCircleFilled(
            centerScreen,
            2.5f,
            IM_COL32(235, 235, 235, 230)
        );
    }

    return consumedClick;
}

void EditorApp::drawScenePanel(){
    sceneViewportHovered_ = false;
    sceneViewportFocused_ = false;
    sceneViewportActive_ = false;
    gizmoHoverHandle_ = -1;

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    const bool open = ImGui::Begin(
        "Scene",
        nullptr,
        ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoBackground |
            ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoScrollWithMouse
    );
    ImGui::PopStyleColor();

    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const bool selectedTab =
        window->DockNode == nullptr || window->DockNode->SelectedTabId == window->TabId;

    if(open && selectedTab){
        sceneTabSelected_ = true;
        gameTabSelected_ = false;
        activePreviewMode_ = PreviewMode::Scene;

        const auto toolButton = [&](const char* label, TransformTool tool, float width){
            const bool active = activeTool_ == tool;
            if(active){
                ImGui::PushStyleColor(
                    ImGuiCol_Button,
                    ImVec4(0.20f, 0.43f, 0.78f, 1.0f)
                );
                ImGui::PushStyleColor(
                    ImGuiCol_ButtonHovered,
                    ImVec4(0.26f, 0.51f, 0.86f, 1.0f)
                );
            }
            if(ImGui::Button(label, ImVec2(width, 0.0f))){
                if(gizmoDragging_){
                    endGizmoDrag();
                }
                activeTool_ = tool;
                sceneLeftDragActive_ = false;
                sceneLeftDragging_ = false;
            }
            if(active){
                ImGui::PopStyleColor(2);
            }
        };

        toolButton("View", TransformTool::View, 52.0f);
        ImGui::SameLine();
        toolButton("Move", TransformTool::Move, 52.0f);
        ImGui::SameLine();
        toolButton("Rotate", TransformTool::Rotate, 62.0f);
        ImGui::SameLine();
        toolButton("Scale", TransformTool::Scale, 52.0f);

        const ImVec2 contentPosition = ImGui::GetCursorScreenPos();
        const ImVec2 contentSize = ImGui::GetContentRegionAvail();
        if(contentSize.x <= 1.0f || contentSize.y <= 1.0f){
            ImGui::End();
            return;
        }

        normalizedViewportRect(contentPosition, contentSize, sceneViewport_);
        ImGui::InvisibleButton(
            "##sceneViewport",
            contentSize,
            ImGuiButtonFlags_MouseButtonLeft |
                ImGuiButtonFlags_MouseButtonRight |
                ImGuiButtonFlags_MouseButtonMiddle
        );
        sceneViewportHovered_ = ImGui::IsItemHovered();
        sceneViewportActive_ = ImGui::IsItemActive();
        sceneViewportFocused_ = ImGui::IsWindowFocused(
            ImGuiFocusedFlags_RootAndChildWindows
        );

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        drawList->PushClipRect(
            contentPosition,
            ImVec2(
                contentPosition.x + contentSize.x,
                contentPosition.y + contentSize.y
            ),
            true
        );
        drawList->AddRect(
            contentPosition,
            ImVec2(
                contentPosition.x + contentSize.x - 1.0f,
                contentPosition.y + contentSize.y - 1.0f
            ),
            IM_COL32(95, 112, 138, 120)
        );
        drawList->AddText(
            ImVec2(contentPosition.x + 10.0f, contentPosition.y + 8.0f),
            IM_COL32(210, 220, 235, 170),
            "Scene  |  LMB drag: orbit camera   gizmo: axis / plane / uniform   RMB look  MMB pan  Wheel zoom  WASD/QE move"
        );

        // Unity-style scene markers for project cameras and lights. They are
        // annotations only: they never modify or replace the objects.
        const Project& markerProject = session_.project();
        const EditorCamera3D& editorCamera = scenePreview_.editorCamera();
        const glm::mat4 editorWorld = transformMatrix(editorCamera.transform);
        const float aspect = contentSize.x / contentSize.y;
        const glm::mat4 projection = glm::perspective(
            static_cast<float>(editorCamera.camera.fov),
            aspect,
            static_cast<float>(editorCamera.camera.nearPlane),
            static_cast<float>(editorCamera.camera.farPlane)
        );
        const glm::mat4 viewProjection = projection * glm::inverse(editorWorld);

        std::vector<SceneMarkerHit> markerHits;
        std::unordered_set<int> markerVisited;
        const auto drawMarkers =
            [&](auto&& self, int id, const glm::mat4& parentWorld) -> void {
                const ObjectData* object = markerProject.findObject(id);
                if(object == nullptr ||
                   object->world != World::ThreeD ||
                   !markerVisited.insert(id).second){
                    return;
                }
                glm::mat4 world = parentWorld;
                if(object->transform.has_value()){
                    world *= transformMatrix(*object->transform);
                }
                ImVec2 screenPosition;
                if(projectToViewport(
                       viewProjection,
                       glm::vec3(world[3]),
                       contentPosition,
                       contentSize,
                       screenPosition
                   )){
                    if(id == selectedObjectId_){
                        drawList->AddCircle(
                            screenPosition,
                            17.0f,
                            IM_COL32(255, 171, 45, 230),
                            24,
                            2.0f
                        );
                        drawList->AddCircle(
                            screenPosition,
                            19.5f,
                            IM_COL32(255, 171, 45, 65),
                            24,
                            4.0f
                        );
                    }
                    if(object->props.camera.has_value()){
                        drawCameraMarker(
                            drawList,
                            screenPosition,
                            object->name.c_str()
                        );
                    }
                    if(object->props.light.has_value()){
                        drawLightMarker(
                            drawList,
                            screenPosition,
                            object->name.c_str()
                        );
                    }
                    if(object->props.camera.has_value() ||
                       object->props.light.has_value()){
                        markerHits.push_back({id, screenPosition});
                    }
                }
                for(const int childId : object->children){
                    self(self, childId, world);
                }
            };
        if(markerProject.findObject(markerProject.engine.world3D) != nullptr){
            drawMarkers(
                drawMarkers,
                markerProject.engine.world3D,
                glm::mat4(1.0f)
            );
        }

        if(selectedObjectId_ != 0 && session_.isOpen()){
            glm::vec3 boundsMinimum;
            glm::vec3 boundsMaximum;
            if(scenePreview_.computeObjectBounds(
                   session_.project(),
                   selectedObjectId_,
                   boundsMinimum,
                   boundsMaximum
               )){
                ImVec2 corners[8];
                bool cornersValid = true;
                for(int corner = 0; corner < 8; ++corner){
                    const glm::vec3 point(
                        (corner & 1) != 0
                            ? boundsMaximum.x
                            : boundsMinimum.x,
                        (corner & 2) != 0
                            ? boundsMaximum.y
                            : boundsMinimum.y,
                        (corner & 4) != 0
                            ? boundsMaximum.z
                            : boundsMinimum.z
                    );
                    if(!projectUnchecked(
                           viewProjection,
                           point,
                           contentPosition,
                           contentSize,
                           corners[corner]
                       )){
                        cornersValid = false;
                        break;
                    }
                }
                if(cornersValid){
                    static const int edges[12][2] = {
                        {0, 1}, {2, 3}, {4, 5}, {6, 7},
                        {0, 2}, {1, 3}, {4, 6}, {5, 7},
                        {0, 4}, {1, 5}, {2, 6}, {3, 7}
                    };
                    for(const auto& edge : edges){
                        drawList->AddLine(
                            corners[edge[0]],
                            corners[edge[1]],
                            IM_COL32(255, 171, 45, 130),
                            1.3f
                        );
                    }
                }
            }
        }

        // Gizmo handles are drawn above markers and consume their own clicks.
        const bool gizmoConsumedClick = updateTransformGizmo(
            contentPosition.x,
            contentPosition.y,
            contentSize.x,
            contentSize.y
        );

        const bool leftDown = ImGui::IsMouseDown(ImGuiMouseButton_Left);
        const bool leftClickedThisFrame =
            sceneViewportHovered_ &&
            ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
            !gizmoConsumedClick &&
            !gizmoDragging_;
        if(leftClickedThisFrame){
            if(gizmoDragging_){
                endGizmoDrag();
            }
            sceneLeftDragActive_ = true;
            sceneLeftDragging_ = false;
            sceneLeftTravel_ = 0.0f;
        }

        if(gizmoDragging_ || gizmoConsumedClick){
            sceneLeftDragActive_ = false;
            sceneLeftDragging_ = false;
        }else if(sceneLeftDragActive_ && leftDown && !leftClickedThisFrame){
            const ImVec2 mouseDelta = ImGui::GetIO().MouseDelta;
            sceneLeftTravel_ +=
                std::fabs(mouseDelta.x) + std::fabs(mouseDelta.y);
            if(sceneLeftTravel_ > 3.0f){
                sceneLeftDragging_ = true;
            }
        }

        if(sceneLeftDragActive_ && ImGui::IsMouseReleased(ImGuiMouseButton_Left)){
            if(!sceneLeftDragging_){
                const ImVec2 releaseMouse = ImGui::GetIO().MousePos;
                int pickedId = 0;
                float bestMarkerDistance =
                    std::numeric_limits<float>::max();
                for(const SceneMarkerHit& marker : markerHits){
                    const float dx = releaseMouse.x - marker.position.x;
                    const float dy = releaseMouse.y - marker.position.y;
                    if(std::fabs(dx) > 16.0f || std::fabs(dy) > 14.0f){
                        continue;
                    }
                    const float distance = dx * dx + dy * dy;
                    if(distance < bestMarkerDistance){
                        bestMarkerDistance = distance;
                        pickedId = marker.objectId;
                    }
                }

                if(pickedId == 0){
                    glm::vec3 rayOrigin;
                    glm::vec3 rayDirection;
                    if(screenToWorldRay(
                           viewProjection,
                           releaseMouse,
                           contentPosition,
                           contentSize,
                           rayOrigin,
                           rayDirection
                       )){
                        float hitDistance = 0.0f;
                        pickedId = scenePreview_.pickObject(
                            session_.project(),
                            rayOrigin,
                            rayDirection,
                            hitDistance
                        );
                    }
                }
                selectedObjectId_ = pickedId;
            }
            sceneLeftDragActive_ = false;
            sceneLeftDragging_ = false;
            sceneLeftTravel_ = 0.0f;
        }

        if(sceneViewportFocused_ && ImGui::IsKeyPressed(ImGuiKey_Escape, false)){
            selectedObjectId_ = 0;
        }

        drawList->PopClipRect();
    }else{
        if(gizmoDragging_){
            endGizmoDrag();
        }
        sceneLeftDragActive_ = false;
        sceneLeftDragging_ = false;
    }

    ImGui::End();
}

void EditorApp::drawGamePanel(){
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    const bool open = ImGui::Begin(
        "Game",
        nullptr,
        ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoBackground |
            ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoScrollWithMouse
    );
    ImGui::PopStyleColor();

    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const bool selectedTab =
        window->DockNode == nullptr || window->DockNode->SelectedTabId == window->TabId;

    if(open && selectedTab){
        sceneTabSelected_ = false;
        gameTabSelected_ = true;
        activePreviewMode_ = PreviewMode::Game;

        const ImVec4 startColor(0.15f, 0.48f, 0.24f, 1.0f);
        const ImVec4 startHover(0.19f, 0.60f, 0.30f, 1.0f);
        const ImVec4 stopColor(0.55f, 0.18f, 0.18f, 1.0f);
        const ImVec4 stopHover(0.68f, 0.22f, 0.22f, 1.0f);

        const bool building = buildJob_ != nullptr;
        const bool canStart =
            !building && !gameRunning_ && !runtimeActive_;
        const bool canStop = !building && gameRunning_;

        ImGui::BeginDisabled(!canStart);
        if(canStart){
            ImGui::PushStyleColor(ImGuiCol_Button, startColor);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, startHover);
        }
        if(ImGui::Button("Start", ImVec2(66.0f, 0.0f)) && canStart){
            beginBuild(true);
        }
        if(canStart){
            ImGui::PopStyleColor(2);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!canStop);
        if(canStop){
            ImGui::PushStyleColor(ImGuiCol_Button, stopColor);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, stopHover);
        }
        if(ImGui::Button("Stop", ImVec2(66.0f, 0.0f)) && canStop){
            gameRunning_ = false;
            gameStopRequested_ = true;
            gameSignature_ = "<stale>";
        }
        if(canStop){
            ImGui::PopStyleColor(2);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if(building){
            ImGui::TextDisabled(
                buildJob_->stage.load(std::memory_order_relaxed) ==
                    BuildJob::Compiling
                    ? "Compiling..."
                    : "Generating..."
            );
        }else{
            ImGui::TextDisabled(gameRunning_ ? "Running" : "Stopped");
        }

        const ImVec2 contentPosition = ImGui::GetCursorScreenPos();
        const ImVec2 contentSize = ImGui::GetContentRegionAvail();
        if(contentSize.x <= 1.0f || contentSize.y <= 1.0f){
            ImGui::End();
            return;
        }

        normalizedViewportRect(contentPosition, contentSize, gameViewport_);
        ImGui::InvisibleButton(
            "##gameViewport",
            contentSize,
            ImGuiButtonFlags_MouseButtonLeft |
                ImGuiButtonFlags_MouseButtonRight |
                ImGuiButtonFlags_MouseButtonMiddle
        );

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        drawList->AddRect(
            contentPosition,
            ImVec2(
                contentPosition.x + contentSize.x - 1.0f,
                contentPosition.y + contentSize.y - 1.0f
            ),
            IM_COL32(95, 112, 138, 120)
        );
        drawList->AddText(
            ImVec2(contentPosition.x + 10.0f, contentPosition.y + 8.0f),
            IM_COL32(210, 220, 235, 170),
            building
                ? (buildJob_->stage.load(std::memory_order_relaxed) ==
                       BuildJob::Compiling
                       ? "Game  |  compiling project..."
                       : "Game  |  generating project code...")
                : (gameRunning_
                       ? "Game  |  running generated project runtime"
                       : "Game  |  stopped - click Start to run")
        );
    }

    ImGui::End();
}

void EditorApp::refreshValidation(){
    validationDirty_ = false;
    if(!session_.isOpen()){
        validation_ = ValidationResult{};
        return;
    }
    validation_ = session_.validate();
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
    selectedObjectId_ = 0;
    layoutPending_ = true;
    modified_ = false;
    validationDirty_ = false;
    validation_ = session_.validation();
    sceneSignature_ = "<stale>";
    gameSignature_ = "<stale>";
    activePreviewMode_ = PreviewMode::Scene;
    gameRunning_ = false;
    gameStopRequested_ = false;
    runtimeActive_ = false;
    codegenDirtyObjects_.clear();
    codegenFullDirty_ = false;
    codegenFailed_ = false;
    codegenError_.clear();
    lastCodegenSelectionId_ = 0;
    focusScenePending_ = true;
    buildLog_.clear();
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

void EditorApp::resetEditorCamera(){
    cameraYaw_ = 0.0f;
    cameraPitch_ = glm::radians(-15.0f);

    EditorCamera3D& camera = scenePreview_.editorCamera();
    camera.transform.translate = {0.0, 2.5, 8.0};
    const glm::quat rotation =
        glm::angleAxis(cameraYaw_, glm::vec3(0.0f, 1.0f, 0.0f)) *
        glm::angleAxis(cameraPitch_, glm::vec3(1.0f, 0.0f, 0.0f));
    camera.transform.rotate = {rotation.x, rotation.y, rotation.z, rotation.w};
}

std::string EditorApp::previewSignature() const{
    if(!session_.isOpen()){
        return {};
    }

    const Project& project = session_.project();
    std::string signature = std::to_string(project.engine.world3D);
    signature += "|";

    for(const auto& entry : project.objects){
        const ObjectData& object = entry.second;
        if(object.world != World::ThreeD){
            continue;
        }
        signature += std::to_string(entry.first);
        signature += ':';
        signature += object.props.mesh.has_value() ? 'm' : '-';
        signature += object.props.light.has_value() ? 'l' : '-';
        signature += object.props.animator.has_value() ? 'a' : '-';
        if(object.props.mesh.has_value()){
            signature += '=';
            signature += object.props.mesh->source;
        }
        signature += '@';
        signature += std::to_string(object.parent);
        signature += '[';
        for(const int childId : object.children){
            signature += std::to_string(childId);
            signature += ',';
        }
        signature += "];";
    }
    return signature;
}

std::string EditorApp::gamePreviewSignature() const{
    if(!session_.isOpen()){
        return {};
    }

    const Project& project = session_.project();
    std::string signature =
        std::to_string(project.engine.world3D) + "/"
        + std::to_string(project.engine.ui2D) + "|";

    for(const PipeData& pipe : project.engine.pipes){
        signature += "p";
        signature += std::to_string(pipe.id);
        signature += ":";
        signature += std::to_string(pipe.imageWidth);
        signature += "x";
        signature += std::to_string(pipe.imageHeight);
        signature += ";";
    }

    for(const auto& entry : project.objects){
        const ObjectData& object = entry.second;
        signature += std::to_string(entry.first);
        signature += ':';
        signature += object.world == World::ThreeD ? '3' : '2';
        signature += object.props.mesh.has_value() ? 'm' : '-';
        signature += object.props.light.has_value() ? 'l' : '-';
        signature += object.props.animator.has_value() ? 'a' : '-';
        signature += object.props.camera.has_value() ? 'c' : '-';
        signature += object.props.graphicPipeInput.has_value() ? 'g' : '-';
        signature += object.props.rect.has_value() ? 'r' : '-';
        signature += object.props.canvas.has_value() ? 'v' : '-';
        if(object.props.mesh.has_value()){
            signature += '=';
            signature += object.props.mesh->source;
        }
        if(object.props.graphicPipeInput.has_value()){
            signature += '<';
            signature += std::to_string(object.props.graphicPipeInput->pipe);
        }
        if(object.props.canvas.has_value()){
            signature += '>';
            signature += std::to_string(object.props.canvas->pipe);
        }
        signature += '@';
        signature += std::to_string(object.parent);
        signature += '[';
        for(const int childId : object.children){
            signature += std::to_string(childId);
            signature += ',';
        }
        signature += "];";
    }
    return signature;
}

void EditorApp::syncPreview(){
    if(!imguiReady_){
        return;
    }

    if(runtimeActive_ && !session_.isOpen()){
        stopGameRuntime();
    }

    if(!session_.isOpen()){
        if(sceneSignature_ != "" || gameSignature_ != "" ||
           displayedPreviewMode_ != PreviewMode::Scene){
            scenePreview_.clear();
            gamePreview_.clear();
            sceneSignature_.clear();
            gameSignature_.clear();
            scenePreview_.setViewportRect(0.0f, 0.0f, 1.0f, 1.0f);
            engine_.setSceneRoots(
                scenePreview_.root3D(),
                scenePreview_.root2D()
            );
            engine_.setPreviewCamera(&scenePreview_.editorCamera(), true);
            displayedPreviewMode_ = PreviewMode::Scene;
            activePreviewMode_ = PreviewMode::Scene;
            engine_.reloadSceneAssets();
        }
        return;
    }

    const Project& project = session_.project();
    bool needReload = false;
    bool modeChanged = false;

    if(gameStopRequested_ ||
       (runtimeActive_ && activePreviewMode_ != PreviewMode::Game)){
        gameStopRequested_ = false;
        stopGameRuntime();
    }

    if(runtimeActive_ && activePreviewMode_ == PreviewMode::Game){
        engine_.setContentViewport(
            gameViewport_[0],
            gameViewport_[1],
            gameViewport_[2],
            gameViewport_[3]
        );
        engine_.setPreviewCamera(nullptr, false);
        gameRunning_ = true;
        displayedPreviewMode_ = PreviewMode::Game;
        return;
    }

    serviceIncrementalCodegen();
    engine_.setContentViewport(0.0f, 0.0f, 1.0f, 1.0f);

    if(activePreviewMode_ == PreviewMode::Scene){
        scenePreview_.setViewportRect(
            sceneViewport_[0],
            sceneViewport_[1],
            sceneViewport_[2],
            sceneViewport_[3]
        );

        const std::string signature = previewSignature();
        const bool needsRebuild = signature != sceneSignature_;
        bool builtNow = false;
        if(needsRebuild && !ImGui::IsAnyItemActive()){
            scenePreview_.rebuild(project, session_.root());
            sceneSignature_ = signature;
            builtNow = true;
            needReload = true;
        }

        const bool ready = !needsRebuild || builtNow;
        if(ready && displayedPreviewMode_ != PreviewMode::Scene){
            engine_.setSceneRoots(
                scenePreview_.root3D(),
                scenePreview_.root2D()
            );
            displayedPreviewMode_ = PreviewMode::Scene;
            modeChanged = true;
        }
        if(ready){
            scenePreview_.sync(project);
        }
    }else{
        const std::string signature = gamePreviewSignature();
        const bool needsRebuild = signature != gameSignature_;
        bool builtNow = false;
        if(needsRebuild && !ImGui::IsAnyItemActive()){
            gamePreview_.rebuild(project, session_.root());
            gameSignature_ = signature;
            builtNow = true;
            needReload = true;
        }

        const bool ready = !needsRebuild || builtNow;
        if(ready && displayedPreviewMode_ != PreviewMode::Game){
            engine_.setSceneRoots(
                gamePreview_.root3D(),
                gamePreview_.root2D()
            );
            displayedPreviewMode_ = PreviewMode::Game;
            modeChanged = true;
        }
        if(ready){
            gamePreview_.sync(
                project,
                gameViewport_[0],
                gameViewport_[1],
                gameViewport_[2],
                gameViewport_[3]
            );
        }
    }

    if(needReload || modeChanged){
        engine_.reloadSceneAssets();
    }

    if(displayedPreviewMode_ == PreviewMode::Scene){
        engine_.setPreviewCamera(&scenePreview_.editorCamera(), true);
    }else{
        engine_.setPreviewCamera(nullptr, false);
    }
}

void EditorApp::updateEditorCamera(double deltaSeconds){
    if(!session_.isOpen() ||
       !imguiReady_ ||
       activePreviewMode_ != PreviewMode::Scene){
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();
    EditorCamera3D& camera = scenePreview_.editorCamera();
    const MouseState& mouse = engine_.mouseState();
    GLFWwindow* window = engine_.window();
    const bool sceneMouse =
        sceneViewportHovered_ || sceneViewportActive_;
    const bool leftDragLook = sceneLeftDragging_ && !gizmoDragging_;

    constexpr float lookSpeed = 0.0032f;
    if(sceneMouse && engine_.isMouseButtonDown(Engine::MouseButton::Right)){
        cameraYaw_ -= static_cast<float>(mouse.deltaX) * lookSpeed;
        cameraPitch_ -= static_cast<float>(mouse.deltaY) * lookSpeed;
    }
    if(leftDragLook){
        // Use our own anchor position for the left-drag orbit. This avoids a
        // first-frame jump when the cursor enters the viewport and the click
        // arrives in the same poll as a large cursor movement.
        if(!sceneOrbitHasLast_){
            sceneOrbitLastX_ = mouse.x;
            sceneOrbitLastY_ = mouse.y;
            sceneOrbitHasLast_ = true;
        }else{
            const double deltaX = mouse.x - sceneOrbitLastX_;
            const double deltaY = mouse.y - sceneOrbitLastY_;
            sceneOrbitLastX_ = mouse.x;
            sceneOrbitLastY_ = mouse.y;
            cameraYaw_ -= static_cast<float>(deltaX) * lookSpeed;
            cameraPitch_ -= static_cast<float>(deltaY) * lookSpeed;
        }
    }else{
        sceneOrbitHasLast_ = false;
    }
    cameraPitch_ = std::clamp(
        cameraPitch_,
        glm::radians(-89.0f),
        glm::radians(89.0f)
    );

    const glm::quat rotation =
        glm::angleAxis(cameraYaw_, glm::vec3(0.0f, 1.0f, 0.0f)) *
        glm::angleAxis(cameraPitch_, glm::vec3(1.0f, 0.0f, 0.0f));
    camera.transform.rotate = {rotation.x, rotation.y, rotation.z, rotation.w};

    const glm::vec3 forward = rotation * glm::vec3(0.0f, 0.0f, -1.0f);
    const glm::vec3 right = rotation * glm::vec3(1.0f, 0.0f, 0.0f);
    const glm::vec3 up = rotation * glm::vec3(0.0f, 1.0f, 0.0f);
    glm::vec3 position(
        camera.transform.translate.x,
        camera.transform.translate.y,
        camera.transform.translate.z
    );

    if(sceneMouse){
        if(mouse.scrollY != 0.0){
            position += forward * static_cast<float>(mouse.scrollY) * 0.8f;
        }
        if(engine_.isMouseButtonDown(Engine::MouseButton::Middle)){
            constexpr float panSpeed = 0.0045f;
            position += right * static_cast<float>(-mouse.deltaX) * panSpeed;
            position += up * static_cast<float>(mouse.deltaY) * panSpeed;
        }
    }

    if(sceneViewportFocused_ && !io.WantTextInput && window != nullptr){
        glm::vec3 movement(0.0f);
        if(engine_.isKeyDown(Engine::Key::W)) movement += forward;
        if(engine_.isKeyDown(Engine::Key::S)) movement -= forward;
        if(engine_.isKeyDown(Engine::Key::D)) movement += right;
        if(engine_.isKeyDown(Engine::Key::A)) movement -= right;
        if(glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS) movement += up;
        if(glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS) movement -= up;

        if(glm::dot(movement, movement) > 1.0e-6f){
            float speed = 4.0f;
            if(glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
               glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS){
                speed *= 4.0f;
            }
            position += glm::normalize(movement) * speed
                * static_cast<float>(deltaSeconds);
        }
    }

    camera.transform.translate = {position.x, position.y, position.z};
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

void EditorApp::generateProjectCode(){
    if(!session_.isOpen() || buildJob_){
        return;
    }

    std::string error;
    if(!CodeGenerator::generate(session_.project(), session_.root(), error)){
        scheduleMessage("Code Generation Failed", error);
        return;
    }
    codegenFullDirty_ = false;
    codegenDirtyObjects_.clear();
    codegenFailed_ = false;
    codegenError_.clear();
    lastCodegenSelectionId_ = selectedObjectId_;
    setStatus("Generated code in Generated/");
}

bool EditorApp::generatedCodeMissing() const{
    if(!session_.isOpen()){
        return true;
    }
    namespace fs = std::filesystem;
    const fs::path generatedDir = session_.root() / "Generated";
    std::error_code filesystemError;
    const fs::path requiredFiles[] = {
        "EngineState.hpp",
        "EngineState.cpp",
        "main.cpp",
        ".manifest.json"
    };
    for(const fs::path& file : requiredFiles){
        if(!fs::is_regular_file(generatedDir / file, filesystemError)){
            return true;
        }
    }
    for(const auto& entry : session_.project().objects){
        const fs::path header =
            generatedDir / "Classes" / (entry.second.className + ".hpp");
        const fs::path source =
            generatedDir / "Classes" / (entry.second.className + ".cpp");
        if(!fs::is_regular_file(header, filesystemError) ||
           !fs::is_regular_file(source, filesystemError)){
            return true;
        }
    }
    return false;
}

void EditorApp::serviceIncrementalCodegen(){
    if(!session_.isOpen() || runtimeActive_ || buildJob_){
        return;
    }

    if(selectedObjectId_ != lastCodegenSelectionId_){
        lastCodegenSelectionId_ = selectedObjectId_;
        codegenFailed_ = false;
        if(selectedObjectId_ > 0){
            codegenDirtyObjects_.insert(selectedObjectId_);
        }
    }

    if(ImGui::IsAnyItemActive() || gizmoDragging_ || codegenFailed_){
        return;
    }
    if(!codegenFullDirty_ && codegenDirtyObjects_.empty()){
        return;
    }

    std::string error;
    bool success = true;
    if(codegenFullDirty_ || generatedCodeMissing()){
        success = CodeGenerator::generate(
            session_.project(),
            session_.root(),
            error
        );
        if(success){
            codegenFullDirty_ = false;
            codegenDirtyObjects_.clear();
        }
    }else{
        for(const int objectId : codegenDirtyObjects_){
            if(session_.project().findObject(objectId) == nullptr){
                continue;
            }
            if(!CodeGenerator::generateObject(
                   session_.project(),
                   session_.root(),
                   objectId,
                   error
               )){
                success = false;
                break;
            }
        }
        if(success){
            codegenDirtyObjects_.clear();
        }
    }

    if(success){
        codegenFailed_ = false;
        codegenError_.clear();
    }else{
        codegenFailed_ = true;
        codegenError_ = error;
        setStatus("Code generation failed - see Validation");
    }
}

void EditorApp::buildProject(){
    if(!session_.isOpen() || buildJob_){
        return;
    }

    if(runtimeActive_){
        stopGameRuntime();
    }
    beginBuild(false);
}

void EditorApp::beginBuild(bool startRuntime){
    if(!session_.isOpen() || buildJob_){
        return;
    }
    if(buildThread_.joinable()){
        buildThread_.join();
    }

    auto job = std::make_shared<BuildJob>();
    job->startRuntime = startRuntime;
    job->projectTarget = session_.project().data.target;
    job->selectedObjectId = selectedObjectId_;

    if(startRuntime){
        const bool fullGeneration =
            codegenFullDirty_ || generatedCodeMissing();
        job->fullGeneration = fullGeneration;
        if(!fullGeneration){
            if(selectedObjectId_ > 0){
                job->objectIds.push_back(selectedObjectId_);
            }
            for(const int objectId : codegenDirtyObjects_){
                if(objectId != selectedObjectId_){
                    job->objectIds.push_back(objectId);
                }
            }
        }
        job->codegenAttempted =
            job->fullGeneration || !job->objectIds.empty();
    }else{
        job->fullGeneration = true;
        job->codegenAttempted = true;
    }

    job->stage.store(BuildJob::Generating, std::memory_order_release);
    Project snapshot = session_.project();
    gameRunning_ = false;
    buildJob_ = job;
    buildPopupRequested_ = true;
    buildThread_ = std::thread(
        runBuildJob,
        job,
        std::move(snapshot),
        session_.root()
    );
}

void EditorApp::pollBuildJob(){
    if(!buildJob_ ||
       !buildJob_->done.load(std::memory_order_acquire)){
        return;
    }

    if(buildThread_.joinable()){
        buildThread_.join();
    }
    auto job = buildJob_;
    buildJob_.reset();

    if(job->codegenAttempted){
        if(job->codegenSuccess){
            if(job->fullGeneration){
                codegenFullDirty_ = false;
                codegenDirtyObjects_.clear();
            }else{
                for(const int objectId : job->objectIds){
                    codegenDirtyObjects_.erase(objectId);
                }
            }
            codegenFailed_ = false;
            codegenError_.clear();
            lastCodegenSelectionId_ = job->selectedObjectId;
        }else{
            codegenFailed_ = true;
            codegenError_ = job->error;
        }
    }

    if(job->buildAttempted){
        buildLog_ = job->buildLog;
    }

    const auto appendBuildLog = [&](std::string& body){
        if(job->buildAttempted && !job->buildLog.empty()){
            body += "\n\n";
            body += buildLogTail(job->buildLog, 3500);
        }
    };

    if(job->startRuntime){
        if(job->success){
            std::string activationError;
            if(!activateGameRuntime(activationError)){
                gameRunning_ = false;
                setStatus("Failed to start game runtime");
                scheduleMessage(
                    "Game Start Failed",
                    activationError
                );
            }
        }else{
            gameRunning_ = false;
            std::string body = job->error;
            appendBuildLog(body);
            setStatus("Game build failed");
            scheduleMessage("Game Start Failed", body);
        }
    }else{
        if(job->success){
            setStatus(
                "Built Bin/" +
                engineg::platform::executableFileName(
                    job->projectTarget
                )
            );
        }else{
            std::string body = job->error;
            appendBuildLog(body);
            setStatus("Build failed");
            scheduleMessage("Build Failed", body);
        }
    }
}

bool EditorApp::activateGameRuntime(std::string& error){
    if(!session_.isOpen()){
        error = "No project is open.";
        return false;
    }
    if(runtimeActive_){
        return true;
    }

    namespace fs = std::filesystem;
    const fs::path projectRoot = session_.root();
    const fs::path modulePath = projectRoot / "Bin" /
        engineg::platform::sharedLibraryFileName(
            session_.project().data.target + "Runtime"
        );
    std::error_code filesystemError;
    if(!fs::is_regular_file(modulePath, filesystemError)){
        error = "Build finished but runtime module was not produced: " +
            pathText(modulePath);
        return false;
    }

    const fs::path previousCwd = fs::current_path(filesystemError);
    if(filesystemError){
        error = "Cannot read current directory: " + filesystemError.message();
        return false;
    }
    fs::current_path(projectRoot, filesystemError);
    if(filesystemError){
        error = "Cannot enter project folder: " + filesystemError.message();
        return false;
    }

    if(!runtimeLibrary_.load(modulePath, error)){
        fs::current_path(previousCwd, filesystemError);
        return false;
    }
    runtimePreviousCwd_ = previousCwd;

    runtimeState_ = runtimeLibrary_.createState(error);
    if(runtimeState_ == nullptr){
        runtimeLibrary_.unload();
        runtimePreviousCwd_.clear();
        fs::current_path(previousCwd, filesystemError);
        return false;
    }

    runtimeRoot3D_ = static_cast<BasicObject*>(
        runtimeLibrary_.root3D(runtimeState_)
    );
    runtimeRoot2D_ = static_cast<BasicObject2D*>(
        runtimeLibrary_.root2D(runtimeState_)
    );
    if(runtimeRoot3D_ == nullptr){
        runtimeLibrary_.destroyState(runtimeState_);
        runtimeState_ = nullptr;
        runtimeRoot3D_ = nullptr;
        runtimeRoot2D_ = nullptr;
        runtimeLibrary_.unload();
        runtimePreviousCwd_.clear();
        fs::current_path(previousCwd, filesystemError);
        error = "Runtime module returned no 3D root.";
        return false;
    }

    bool rootSwitched = false;
    const auto rollback = [&](const std::string& message) -> bool {
        try{
            destroyBehaviorsRecursive(runtimeRoot3D_);
        }catch(...){
        }
        try{
            destroyBehaviorsRecursive(runtimeRoot2D_);
        }catch(...){
        }
        try{
            detachEngineRecursive(runtimeRoot3D_);
        }catch(...){
        }
        try{
            detachEngineRecursive(runtimeRoot2D_);
        }catch(...){
        }
        if(rootSwitched){
            engine_.setSceneRoots(
                gamePreview_.root3D(),
                gamePreview_.root2D()
            );
            engine_.setPreviewCamera(nullptr, false);
            try{
                engine_.reloadSceneAssets();
            }catch(...){
            }
        }
        if(runtimeState_ != nullptr){
            try{
                runtimeLibrary_.destroyState(runtimeState_);
            }catch(...){
            }
            runtimeState_ = nullptr;
        }
        runtimeRoot3D_ = nullptr;
        runtimeRoot2D_ = nullptr;
        runtimeLibrary_.unload();
        if(!runtimePreviousCwd_.empty()){
            std::error_code restoreError;
            fs::current_path(runtimePreviousCwd_, restoreError);
            runtimePreviousCwd_.clear();
        }
        runtimeActive_ = false;
        gameRunning_ = false;
        error = message;
        return false;
    };

    try{
        attachEngineRecursive(runtimeRoot3D_, engine_);
        initBehaviorsRecursive(runtimeRoot3D_);
        attachEngineRecursive(runtimeRoot2D_, engine_);
        initBehaviorsRecursive(runtimeRoot2D_);

        engine_.setSceneRoots(runtimeRoot3D_, runtimeRoot2D_);
        engine_.setPreviewCamera(nullptr, false);
        rootSwitched = true;
        engine_.reloadSceneAssets();

        startBehaviorsRecursive(runtimeRoot3D_);
        startBehaviorsRecursive(runtimeRoot2D_);
    }catch(const std::exception& exception){
        return rollback(
            std::string("Game runtime initialization failed: ") +
            exception.what()
        );
    }catch(...){
        return rollback("Game runtime initialization failed.");
    }

    runtimeActive_ = true;
    gameRunning_ = true;
    gameStopRequested_ = false;
    setStatus("Running " + session_.project().data.name + " runtime");
    return true;
}

void EditorApp::stopGameRuntime(){
    if(!runtimeActive_ &&
       runtimeState_ == nullptr &&
       !runtimeLibrary_.loaded()){
        return;
    }

    std::string warning;
    try{
        destroyBehaviorsRecursive(runtimeRoot3D_);
    }catch(const std::exception& exception){
        warning = exception.what();
    }catch(...){
        warning = "Unknown error while destroying runtime behaviors.";
    }
    try{
        destroyBehaviorsRecursive(runtimeRoot2D_);
    }catch(...){
    }
    try{
        detachEngineRecursive(runtimeRoot3D_);
    }catch(...){
    }
    try{
        detachEngineRecursive(runtimeRoot2D_);
    }catch(...){
    }

    engine_.setSceneRoots(
        gamePreview_.root3D(),
        gamePreview_.root2D()
    );
    engine_.setPreviewCamera(nullptr, false);
    engine_.setContentViewport(0.0f, 0.0f, 1.0f, 1.0f);
    try{
        engine_.reloadSceneAssets();
    }catch(const std::exception& exception){
        if(warning.empty()){
            warning = exception.what();
        }
    }catch(...){
    }

    if(runtimeState_ != nullptr){
        try{
            runtimeLibrary_.destroyState(runtimeState_);
        }catch(...){
        }
        runtimeState_ = nullptr;
    }
    runtimeLibrary_.unload();
    runtimeRoot3D_ = nullptr;
    runtimeRoot2D_ = nullptr;
    if(!runtimePreviousCwd_.empty()){
        std::error_code filesystemError;
        std::filesystem::current_path(
            runtimePreviousCwd_,
            filesystemError
        );
        runtimePreviousCwd_.clear();
    }

    runtimeActive_ = false;
    gameRunning_ = false;
    gameStopRequested_ = false;
    gameSignature_ = "<stale>";
    if(!warning.empty()){
        scheduleMessage("Runtime Stop Warning", warning);
    }else if(session_.isOpen()){
        setStatus("Stopped " + session_.project().data.name + " runtime");
    }
}

void EditorApp::closeProject(){
    if(buildThread_.joinable()){
        buildThread_.join();
    }
    buildJob_.reset();
    buildPopupRequested_ = false;
    stopGameRuntime();
    session_.close();
    selectedObjectId_ = 0;
    layoutPending_ = false;
    modified_ = false;
    validationDirty_ = false;
    validation_ = ValidationResult{};
    sceneSignature_ = "<stale>";
    gameSignature_ = "<stale>";
    activePreviewMode_ = PreviewMode::Scene;
    gameRunning_ = false;
    gameStopRequested_ = false;
    runtimeActive_ = false;
    codegenDirtyObjects_.clear();
    codegenFullDirty_ = false;
    codegenFailed_ = false;
    codegenError_.clear();
    lastCodegenSelectionId_ = 0;
    buildLog_.clear();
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

void EditorApp::drawModals(){
    // Popups must be opened at the same top-level context where their modal
    // windows are submitted. Opening them from inside another window (menu,
    // Welcome or Objects panel) associates them with the wrong popup stack.
    if(buildPopupRequested_){
        buildPopupRequested_ = false;
        ImGui::OpenPopup(kPopupBuilding);
    }
    drawBuildModal();

    if(newProjectPopupRequested_){
        newProjectPopupRequested_ = false;
        ImGui::OpenPopup(kPopupNewProject);
    }
    if(openProjectPopupRequested_){
        openProjectPopupRequested_ = false;
        ImGui::OpenPopup(kPopupOpenProject);
    }
    if(renamePopupRequested_){
        renamePopupRequested_ = false;
        ImGui::OpenPopup(kPopupRename);
    }
    if(deletePopupRequested_){
        deletePopupRequested_ = false;
        ImGui::OpenPopup(kPopupDelete);
    }
    if(discardPopupRequested_){
        discardPopupRequested_ = false;
        ImGui::OpenPopup(kPopupDiscard);
    }
    if(messageRequested_ && !buildJob_){
        messageRequested_ = false;
        ImGui::OpenPopup(kPopupMessage);
    }
    if(folderPickerRequested_){
        folderPickerRequested_ = false;
        ImGui::OpenPopup(kPopupFolderPicker);
    }

    drawNewProjectModal();
    drawOpenProjectModal();
    drawRenameModal();
    drawDeleteModal();
    drawDiscardModal();
    drawMessageModal();
    drawFolderPickerModal();
}

void EditorApp::openFolderPicker(
    bool forOpenProject,
    const std::string& startPath
){
    folderPickerForOpenProject_ = forOpenProject;
    folderPickerError_.clear();
    folderPickerEntries_.clear();
    folderPickerNeedsRefresh_ = false;

    namespace fs = std::filesystem;
    std::error_code filesystemError;
    fs::path directory = trimCopy(startPath);
    if(directory.empty()){
        directory = fs::current_path(filesystemError);
    }
    if(!directory.empty() &&
       !fs::is_directory(directory, filesystemError)){
        directory = directory.parent_path();
    }
    while(!directory.empty() &&
          !fs::is_directory(directory, filesystemError)){
        directory = directory.parent_path();
    }
    if(directory.empty()){
        directory = fs::current_path(filesystemError);
    }
    if(!directory.empty()){
        const fs::path canonical =
            fs::weakly_canonical(directory, filesystemError);
        if(!filesystemError){
            directory = canonical;
        }
    }

    std::snprintf(
        folderPickerPath_,
        sizeof(folderPickerPath_),
        "%s",
        pathText(directory).c_str()
    );
    folderPickerNeedsRefresh_ = true;
    folderPickerRequested_ = true;
}

void EditorApp::refreshFolderPicker(){
    namespace fs = std::filesystem;
    folderPickerEntries_.clear();
    folderPickerError_.clear();

    std::error_code filesystemError;
    fs::path directory = trimCopy(folderPickerPath_);
    if(directory.empty()){
        directory = fs::current_path(filesystemError);
        if(filesystemError){
            folderPickerError_ = "Cannot resolve current folder: " +
                filesystemError.message();
            return;
        }
        std::snprintf(
            folderPickerPath_,
            sizeof(folderPickerPath_),
            "%s",
            pathText(directory).c_str()
        );
    }
    if(!fs::is_directory(directory, filesystemError)){
        folderPickerError_ = "Folder does not exist: " +
            pathText(directory);
        return;
    }

    std::vector<std::string> entries;
    fs::directory_iterator iterator(
        directory,
        fs::directory_options::skip_permission_denied,
        filesystemError
    );
    if(filesystemError){
        folderPickerError_ = "Cannot read folder: " +
            filesystemError.message();
        return;
    }
    const fs::directory_iterator end;
    while(iterator != end){
        std::error_code entryError;
        if(iterator->is_directory(entryError) && !entryError){
            entries.push_back(
                iterator->path().filename().generic_string()
            );
        }
        iterator.increment(filesystemError);
        if(filesystemError){
            folderPickerError_ = "Cannot read folder: " +
                filesystemError.message();
            break;
        }
    }

    std::sort(
        entries.begin(),
        entries.end(),
        [](const std::string& left, const std::string& right){
            return lowerAscii(left) < lowerAscii(right);
        }
    );
    folderPickerEntries_ = std::move(entries);
}

void EditorApp::drawFolderPickerModal(){
    if(!ImGui::BeginPopupModal(
           kPopupFolderPicker,
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    ImGui::TextUnformatted("Choose a project folder.");
    ImGui::Separator();
    ImGui::SetNextItemWidth(560.0f);
    ImGui::InputText(
        "Folder",
        folderPickerPath_,
        sizeof(folderPickerPath_)
    );
    if(ImGui::IsItemDeactivatedAfterEdit() ||
       (ImGui::IsItemFocused() &&
        (ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
         ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)))){
        folderPickerNeedsRefresh_ = true;
    }

    if(folderPickerNeedsRefresh_){
        refreshFolderPicker();
        folderPickerNeedsRefresh_ = false;
    }

    if(ImGui::Button("Up")){
        const std::filesystem::path parent =
            std::filesystem::path(folderPickerPath_).parent_path();
        if(!parent.empty()){
            std::snprintf(
                folderPickerPath_,
                sizeof(folderPickerPath_),
                "%s",
                pathText(parent).c_str()
            );
            folderPickerNeedsRefresh_ = true;
        }
    }
    ImGui::SameLine();
    if(ImGui::Button("Refresh")){
        folderPickerNeedsRefresh_ = true;
    }

    if(!folderPickerError_.empty()){
        ImGui::PushStyleColor(
            ImGuiCol_Text,
            ImVec4(1.0f, 0.45f, 0.45f, 1.0f)
        );
        ImGui::TextWrapped("%s", folderPickerError_.c_str());
        ImGui::PopStyleColor();
    }

    ImGui::BeginChild("##folderPickerList", ImVec2(560.0f, 260.0f), true);
    if(folderPickerEntries_.empty()){
        ImGui::TextDisabled("No subfolders.");
    }else{
        for(const std::string& entry : folderPickerEntries_){
            if(ImGui::Selectable(entry.c_str())){
                const std::filesystem::path next =
                    std::filesystem::path(folderPickerPath_) / entry;
                std::snprintf(
                    folderPickerPath_,
                    sizeof(folderPickerPath_),
                    "%s",
                    pathText(next).c_str()
                );
                folderPickerNeedsRefresh_ = true;
            }
        }
    }
    ImGui::EndChild();

    ImGui::Spacing();
    if(ImGui::Button("Select Folder", ImVec2(140.0f, 0.0f))){
        std::error_code filesystemError;
        const std::filesystem::path selected(folderPickerPath_);
        if(!std::filesystem::is_directory(selected, filesystemError)){
            folderPickerError_ = "Folder does not exist: " +
                std::string(folderPickerPath_);
        }else{
            char* target = folderPickerForOpenProject_
                ? openProjectPath_
                : projectParent_;
            const std::size_t capacity = folderPickerForOpenProject_
                ? sizeof(openProjectPath_)
                : sizeof(projectParent_);
            std::snprintf(
                target,
                capacity,
                "%s",
                pathText(selected).c_str()
            );
            modalError_.clear();
            folderPickerError_.clear();
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::SameLine();
    if(ImGui::Button("Cancel", ImVec2(120.0f, 0.0f)) ||
       ImGui::IsKeyPressed(ImGuiKey_Escape, false)){
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
}

void EditorApp::drawBuildModal(){
    if(!ImGui::BeginPopupModal(
           kPopupBuilding,
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    if(!buildJob_){
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }

    const int stage = buildJob_->stage.load(
        std::memory_order_acquire
    );
    const bool compiling = stage == BuildJob::Compiling;
    const char* stageText = compiling
        ? "Compiling project"
        : "Generating project code";

    ImGui::TextUnformatted(stageText);

    if(compiling && session_.isOpen()){
        ImGui::TextDisabled("Build log");
        const std::filesystem::path logPath =
            session_.root() / "Bin" / "build.log";
        const std::string log = readBuildLog(logPath);
        ImGui::BeginChild(
            "##buildProgressLog",
            ImVec2(520.0f, 180.0f),
            true
        );
        if(log.empty()){
            ImGui::TextDisabled("Waiting for compiler output...");
        }else{
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(
                buildLogTail(log, 4000).c_str()
            );
            ImGui::PopTextWrapPos();
        }
        ImGui::EndChild();
    }else{
        ImGui::TextDisabled(
            "The editor stays responsive while this runs."
        );
    }

    ImGui::EndPopup();
}

void EditorApp::drawNewProjectModal(){
    if(!ImGui::BeginPopupModal(
           kPopupNewProject,
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    ImGui::TextUnformatted("Create a new project in an empty folder.");
    ImGui::Separator();
    ImGui::InputText("Name", projectName_, sizeof(projectName_));
    ImGui::InputText("Target", projectTarget_, sizeof(projectTarget_));
    ImGui::InputText(
        "Window title",
        projectWindowTitle_,
        sizeof(projectWindowTitle_)
    );
    ImGui::DragInt("Window width", &projectWindowWidth_, 1.0f, 64, 7680);
    ImGui::DragInt("Window height", &projectWindowHeight_, 1.0f, 64, 4320);
    ImGui::InputText("Parent folder", projectParent_, sizeof(projectParent_));
    ImGui::SameLine();
    if(ImGui::Button("Browse...")){
        openFolderPicker(false, projectParent_);
    }

    const std::filesystem::path targetRoot =
        std::filesystem::path(trimCopy(projectParent_)) / trimCopy(projectName_);
    ImGui::TextDisabled("Project folder: %s", pathText(targetRoot).c_str());

    if(!modalError_.empty()){
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.45f, 1.0f));
        ImGui::TextWrapped("%s", modalError_.c_str());
        ImGui::PopStyleColor();
    }

    ImGui::Spacing();
    const bool enterPressed =
        ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
        ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
    if(ImGui::Button("Create", ImVec2(120.0f, 0.0f)) || enterPressed){
        createProjectFromForm();
    }
    ImGui::SameLine();
    if(ImGui::Button("Cancel", ImVec2(120.0f, 0.0f)) ||
       ImGui::IsKeyPressed(ImGuiKey_Escape, false)){
        modalError_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::drawOpenProjectModal(){
    if(!ImGui::BeginPopupModal(
           kPopupOpenProject,
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    ImGui::TextUnformatted("Open an existing EngineG project folder.");
    ImGui::Separator();
    ImGui::SetNextItemWidth(560.0f);
    ImGui::InputText(
        "Project folder",
        openProjectPath_,
        sizeof(openProjectPath_)
    );
    ImGui::SameLine();
    if(ImGui::Button("Browse...")){
        openFolderPicker(true, openProjectPath_);
    }

    if(!modalError_.empty()){
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.45f, 1.0f));
        ImGui::TextWrapped("%s", modalError_.c_str());
        ImGui::PopStyleColor();
    }

    ImGui::Spacing();
    const bool enterPressed =
        ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
        ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
    if(ImGui::Button("Open", ImVec2(120.0f, 0.0f)) || enterPressed){
        openProjectFromForm();
    }
    ImGui::SameLine();
    if(ImGui::Button("Cancel", ImVec2(120.0f, 0.0f)) ||
       ImGui::IsKeyPressed(ImGuiKey_Escape, false)){
        modalError_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::drawRenameModal(){
    if(!ImGui::BeginPopupModal(
           kPopupRename,
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    ImGui::Text("Object ID %d", renameCandidateId_);
    ImGui::SetNextItemWidth(320.0f);
    ImGui::InputText("Name", renameBuffer_, sizeof(renameBuffer_));
    if(!modalError_.empty()){
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.45f, 1.0f));
        ImGui::TextWrapped("%s", modalError_.c_str());
        ImGui::PopStyleColor();
    }

    ImGui::Spacing();
    const bool enterPressed =
        ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
        ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
    if(ImGui::Button("Rename", ImVec2(120.0f, 0.0f)) || enterPressed){
        performRename();
    }
    ImGui::SameLine();
    if(ImGui::Button("Cancel", ImVec2(120.0f, 0.0f)) ||
       ImGui::IsKeyPressed(ImGuiKey_Escape, false)){
        modalError_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::drawDeleteModal(){
    if(!ImGui::BeginPopupModal(
           kPopupDelete,
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    std::string name = "object";
    int descendants = 0;
    if(session_.isOpen()){
        if(const ObjectData* object = session_.project().findObject(deleteCandidateId_)){
            name = object->name;
            std::unordered_set<int> ids;
            collectSubtreeIds(deleteCandidateId_, ids);
            descendants = std::max(0, static_cast<int>(ids.size()) - 1);
        }
    }

    ImGui::TextWrapped(
        "Delete \"%s\"%s? This cannot be undone.",
        name.c_str(),
        descendants > 0 ? " and all of its descendants" : ""
    );
    ImGui::Spacing();
    if(ImGui::Button("Delete", ImVec2(120.0f, 0.0f))){
        performDelete();
    }
    ImGui::SameLine();
    if(ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))){
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::drawDiscardModal(){
    if(!ImGui::BeginPopupModal(
           kPopupDiscard,
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    ImGui::TextWrapped(
        "The current project has unsaved changes."
    );
    ImGui::Spacing();
    if(ImGui::Button("Save & Continue", ImVec2(150.0f, 0.0f))){
        const PendingAction action = discardAction_;
        discardAction_ = PendingAction::None;
        if(saveProject()){
            ImGui::CloseCurrentPopup();
            deferredAction_ = action;
        }else{
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::SameLine();
    if(ImGui::Button("Discard", ImVec2(120.0f, 0.0f))){
        deferredAction_ = discardAction_;
        discardAction_ = PendingAction::None;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if(ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))){
        discardAction_ = PendingAction::None;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::drawMessageModal(){
    if(!ImGui::BeginPopupModal(
           kPopupMessage,
           nullptr,
           ImGuiWindowFlags_AlwaysAutoResize
       )){
        return;
    }

    if(!messageTitle_.empty()){
        ImGui::TextUnformatted(messageTitle_.c_str());
        ImGui::Separator();
    }
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 36.0f);
    ImGui::TextUnformatted(messageBody_.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    if(ImGui::Button("OK", ImVec2(120.0f, 0.0f))){
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace editor
