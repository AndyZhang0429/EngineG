// Scene viewport: editor camera overlays, selection, picking and 3D gizmos.
#include "Editor.hpp"
#include "EditorShared.hpp"

#include <imgui.h>
#include <imgui_internal.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace editor {

namespace {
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


} // namespace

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
        uiTitle("engineg.panel.scene.title").c_str(),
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
    scenePanelVisible_ = open && selectedTab;

    if(open && selectedTab){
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

        toolButton(
            Strings::getString("engineg.scene.tool.view").c_str(),
            TransformTool::View,
            52.0f
        );
        ImGui::SameLine();
        toolButton(
            Strings::getString("engineg.scene.tool.move").c_str(),
            TransformTool::Move,
            52.0f
        );
        ImGui::SameLine();
        toolButton(
            Strings::getString("engineg.scene.tool.rotate").c_str(),
            TransformTool::Rotate,
            62.0f
        );
        ImGui::SameLine();
        toolButton(
            Strings::getString("engineg.scene.tool.scale").c_str(),
            TransformTool::Scale,
            52.0f
        );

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
            Strings::getString("engineg.scene.overlay_hint").c_str()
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


} // namespace editor
