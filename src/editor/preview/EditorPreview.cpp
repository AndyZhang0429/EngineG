// Preview-world selection, the editor camera, and the shared Scene/Game
// multi-camera path used when both views are visible.
#include "Editor.hpp"
#include "EditorShared.hpp"

#include "pipeline/PipelineModel.hpp"

#include <imgui.h>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>
#include <vector>

namespace editor {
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
        if(object.world != World::ThreeD &&
           !(object.world == World::TwoD && object.props.audioSource2D.has_value())){
            continue;
        }
        signature += std::to_string(entry.first);
        signature += ':';
        signature += object.props.mesh.has_value() ? 'm' : '-';
        signature += object.props.light.has_value() ? 'l' : '-';
        signature += object.props.animator.has_value() ? 'a' : '-';
        signature += object.props.audioEmitter.has_value() ? 'e' : '-';
        signature += object.props.acoustic.has_value() ? 'h' : '-';
        signature += object.props.recorder.has_value() ? 'r' : '-';
        signature += object.props.audioSource2D.has_value() ? 's' : '-';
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
        signature += object.props.text.has_value() ? 't' : '-';
        signature += object.props.text3D.has_value() ? 'T' : '-';
        signature += object.props.sprite.has_value() ? 's' : '-';
        signature += object.props.svg.has_value() ? 'S' : '-';
        signature += object.props.video.has_value() ? 'V' : '-';
        signature += object.props.particleSystem.has_value() ? 'p' : '-';
        signature += object.props.particleSystem2D.has_value() ? 'P' : '-';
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
        if(object.props.sprite.has_value()){
            signature += '=';
            signature += object.props.sprite->source;
        }
        if(object.props.svg.has_value()){
            signature += '=';
            signature += object.props.svg->source;
        }
        if(object.props.text.has_value()){
            signature += '=';
            signature += object.props.text->text;
            signature += ':';
            signature += object.props.text->font;
            signature += ':';
            signature += std::to_string(object.props.text->fontSize);
        }
        if(object.props.text3D.has_value()){
            signature += '=';
            signature += object.props.text3D->text;
            signature += ':';
            signature += object.props.text3D->font;
            signature += ':';
            signature += std::to_string(object.props.text3D->fontSize);
        }
        if(object.props.video.has_value()){
            signature += '=';
            signature += object.props.video->source;
        }
        if(object.props.particleSystem.has_value()){
            signature += '=';
            signature += object.props.particleSystem->texture;
            signature += ':';
            signature += std::to_string(object.props.particleSystem->seed);
        }
        if(object.props.particleSystem2D.has_value()){
            signature += '=';
            signature += object.props.particleSystem2D->texture;
            signature += ':';
            signature += std::to_string(object.props.particleSystem2D->seed);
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

void EditorApp::syncPipelineMappingGraph(){
    if(!session_.isOpen() || runtimeActive_ || !gamePanelVisible_){
        engine_.setPipelineMappingGraph(PipelineMappingGraph{});
        return;
    }

    const PipelineGraph graph = buildPipelineGraph(session_.project());
    if(!graph.valid()){
        engine_.setPipelineMappingGraph(PipelineMappingGraph{});
        return;
    }

    PipelineMappingGraph mapping;
    std::unordered_map<int, int> nodeIndexById;
    for(const PipelineNode& node : graph.nodes){
        PipelineMappingNode mappingNode;
        if(node.category == PipelineNodeCategory::Object){
            if(node.world == World::ThreeD){
                mappingNode.kind = PipelineMappingNodeKind::Camera;
                mappingNode.object3D = gamePreview_.object3D(node.objectId);
            }else{
                mappingNode.kind = PipelineMappingNodeKind::Canvas;
                mappingNode.object2D = gamePreview_.object2D(node.objectId);
            }
            if(mappingNode.object3D == nullptr &&
               mappingNode.object2D == nullptr){
                continue;
            }
        }else{
            switch(node.toolKind){
                case PipelineToolKind::Invert:
                    mappingNode.kind = PipelineMappingNodeKind::Invert;
                    break;
                case PipelineToolKind::Blend:
                    mappingNode.kind = PipelineMappingNodeKind::Blend;
                    break;
                case PipelineToolKind::Split:
                    mappingNode.kind = PipelineMappingNodeKind::Split;
                    break;
                case PipelineToolKind::Copy:
                    mappingNode.kind = PipelineMappingNodeKind::Copy;
                    break;
                case PipelineToolKind::Color:
                    mappingNode.kind = PipelineMappingNodeKind::ColorSource;
                    break;
                case PipelineToolKind::Value:
                    mappingNode.kind = PipelineMappingNodeKind::ValueSource;
                    break;
                case PipelineToolKind::Image:
                    mappingNode.kind = PipelineMappingNodeKind::ImageSource;
                    break;
            }
            mappingNode.factor = node.toolFactor;
            for(std::size_t index = 0; index < 4; ++index){
                mappingNode.color[index] =
                    static_cast<float>(node.toolColor[index]);
            }
            mappingNode.value = node.toolValue;
            mappingNode.image = node.toolImage;
            if(node.toolKind == PipelineToolKind::Image &&
               !node.toolImage.empty()){
                std::filesystem::path imagePath(node.toolImage);
                if(imagePath.is_relative()){
                    imagePath = session_.root() / "Assets" / "Images" /
                        imagePath;
                }
                mappingNode.image = pathText(imagePath);
            }
        }
        nodeIndexById[node.objectId] = static_cast<int>(mapping.nodes.size());
        mapping.nodes.push_back(mappingNode);
    }

    const auto appendLinks = [&](const std::vector<PipelineLink>& links){
        for(const PipelineLink& link : links){
            const auto fromIt = nodeIndexById.find(link.fromObjectId);
            const auto toIt = nodeIndexById.find(link.toObjectId);
            if(fromIt == nodeIndexById.end() || toIt == nodeIndexById.end()){
                continue;
            }
            PipelineMappingLink mappingLink;
            mappingLink.from = fromIt->second;
            mappingLink.to = toIt->second;
            mappingLink.kind = link.kind == PipelinePortKind::Image
                ? PipelineMappingPortKind::Image
                : PipelineMappingPortKind::Integer;
            mappingLink.dynamic = link.dynamic;
            mappingLink.stretch = link.dynamic;
            mappingLink.fromPort = link.fromPort;
            mappingLink.toPort = link.toPort;
            mapping.links.push_back(mappingLink);
        }
    };
    appendLinks(graph.dynamicLinks);
    appendLinks(graph.propertyLinks);

    for(const int objectId : graph.topoOrder){
        const auto indexIt = nodeIndexById.find(objectId);
        if(indexIt != nodeIndexById.end()){
            mapping.order.push_back(indexIt->second);
        }
    }

    engine_.setPipelineMappingGraph(mapping);
}

void EditorApp::ensureGamePreviewSceneViewport(){
    BasicObject2D* canvas = scenePreview_.viewportCanvas();
    if(canvas == nullptr){
        return;
    }
    auto& children = gamePreview_.root2D()->const_children;
    if(std::find(children.begin(), children.end(), canvas) ==
       children.end()){
        children.push_back(canvas);
    }
}

void EditorApp::attachSceneViewportToRuntime(){
    if(runtimeRoot2D_ == nullptr){
        return;
    }
    BasicObject2D* canvas = scenePreview_.viewportCanvas();
    if(canvas == nullptr){
        return;
    }
    auto& children = runtimeRoot2D_->const_children;
    if(std::find(children.begin(), children.end(), canvas) ==
       children.end()){
        children.push_back(canvas);
    }
}

void EditorApp::detachSceneViewportFromRuntime(){
    if(runtimeRoot2D_ == nullptr){
        return;
    }
    BasicObject2D* canvas = scenePreview_.viewportCanvas();
    if(canvas == nullptr){
        return;
    }
    auto& children = runtimeRoot2D_->const_children;
    children.erase(
        std::remove(children.begin(), children.end(), canvas),
        children.end()
    );
}

void EditorApp::positionRuntimeSceneViewport(){
    BasicObject2D* canvas = scenePreview_.viewportCanvas();
    if(canvas == nullptr){
        return;
    }
    const float contentWidth = gameViewport_[2];
    const float contentHeight = gameViewport_[3];
    if(contentWidth <= 1.0e-4f || contentHeight <= 1.0e-4f){
        return;
    }
    canvas->transform2D.position = {
        static_cast<double>(
            (sceneViewport_[0] - gameViewport_[0]) / contentWidth
        ),
        static_cast<double>(
            (sceneViewport_[1] - gameViewport_[1]) / contentHeight
        ),
        0.0
    };
    canvas->transform2D.width = static_cast<double>(
        sceneViewport_[2] / contentWidth
    );
    canvas->transform2D.height = static_cast<double>(
        sceneViewport_[3] / contentHeight
    );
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
            engine_.reloadSceneAssets();
        }
        engine_.setPipelineMappingGraph(PipelineMappingGraph{});
        engine_.setAudioGraph(AudioGraph{});
        return;
    }

    Project& project = session_.project();
    const bool sceneVisible = scenePanelVisible_;
    const bool gameVisible = gamePanelVisible_;

    // Leaving the Game view for a Scene-only view stops the running project,
    // matching the previous tab behavior. If neither view is visible (the
    // 2D Layout tab is selected), leave the runtime alive in the background.
    if(gameStopRequested_ ||
       (runtimeActive_ && sceneVisible && !gameVisible)){
        gameStopRequested_ = false;
        stopGameRuntime();
    }

    if(runtimeActive_){
        if(gameVisible){
            if(sceneVisible){
                attachSceneViewportToRuntime();
                positionRuntimeSceneViewport();
                engine_.setPreviewCamera(
                    &scenePreview_.editorCamera(),
                    false
                );
            }else{
                engine_.setPreviewCamera(nullptr, false);
            }
            engine_.setContentViewport(
                gameViewport_[0],
                gameViewport_[1],
                gameViewport_[2],
                gameViewport_[3]
            );
            gameRunning_ = true;
            displayedPreviewMode_ = sceneVisible
                ? PreviewMode::Dual
                : PreviewMode::Game;
            return;
        }
        // Scene-only runtime was stopped above. With no Scene/Game view
        // visible, keep the current runtime roots and hidden rendering.
        if(!sceneVisible){
            return;
        }
    }

    if(!sceneVisible && !gameVisible){
        engine_.setPipelineMappingGraph(PipelineMappingGraph{});
        engine_.setAudioGraph(AudioGraph{});
        return;
    }

    serviceIncrementalCodegen();

    bool needReload = false;
    bool sceneReady = true;
    bool gameReady = true;

    if(sceneVisible){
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
        sceneReady = !needsRebuild || builtNow;
        if(sceneReady){
            scenePreview_.sync(project);
        }
    }

    if(gameVisible){
        const std::string signature = gamePreviewSignature();
        const bool needsRebuild = signature != gameSignature_;
        bool builtNow = false;
        if(needsRebuild && !ImGui::IsAnyItemActive()){
            gamePreview_.rebuild(project, session_.root());
            gameSignature_ = signature;
            builtNow = true;
            needReload = true;
        }
        ensureGamePreviewSceneViewport();
        gameReady = !needsRebuild || builtNow;
        if(gameReady){
            gamePreview_.sync(
                project,
                gameViewport_[0],
                gameViewport_[1],
                gameViewport_[2],
                gameViewport_[3]
            );
        }
    }

    const bool dual = sceneVisible && gameVisible;
    const PreviewMode desiredMode = dual
        ? PreviewMode::Dual
        : (gameVisible ? PreviewMode::Game : PreviewMode::Scene);
    const bool ready = dual
        ? (sceneReady && gameReady)
        : (gameVisible ? gameReady : sceneReady);
    if(!ready){
        engine_.setPipelineMappingGraph(PipelineMappingGraph{});
        engine_.setAudioGraph(AudioGraph{});
        return;
    }

    const bool desiredSceneWorld =
        desiredMode == PreviewMode::Scene;
    const bool displayedSceneWorld =
        displayedPreviewMode_ == PreviewMode::Scene;
    if(desiredSceneWorld != displayedSceneWorld){
        if(desiredSceneWorld){
            engine_.setSceneRoots(
                scenePreview_.root3D(),
                scenePreview_.root2D()
            );
        }else{
            ensureGamePreviewSceneViewport();
            engine_.setSceneRoots(
                gamePreview_.root3D(),
                gamePreview_.root2D()
            );
        }
        needReload = true;
    }

    engine_.setContentViewport(0.0f, 0.0f, 1.0f, 1.0f);
    if(desiredMode == PreviewMode::Scene){
        engine_.setPreviewCamera(
            &scenePreview_.editorCamera(),
            true
        );
    }else if(desiredMode == PreviewMode::Dual){
        engine_.setPreviewCamera(
            &scenePreview_.editorCamera(),
            false
        );
    }else{
        engine_.setPreviewCamera(nullptr, false);
    }
    displayedPreviewMode_ = desiredMode;
    syncPipelineMappingGraph();

    if(needReload){
        engine_.reloadSceneAssets();
    }
}

void EditorApp::updateEditorCamera(double deltaSeconds){
    if(!session_.isOpen() ||
       !imguiReady_ ||
       !scenePanelVisible_){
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


} // namespace editor
