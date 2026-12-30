// Visual 2D layout editor. Coordinates remain normalized; the edit frame aspect
// is independent from the runtime window.
#include "panels/Layout2DPanel.hpp"

#include "EditorShared.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <unordered_set>
#include <vector>

namespace editor {

namespace {

struct AspectOption {
    const char* labelKey;
    float aspect;
};

constexpr AspectOption kAspectOptions[] = {
    {"engineg.layout2d.aspect.square", 1.0f},
    {"engineg.layout2d.aspect.4_3", 4.0f / 3.0f},
    {"engineg.layout2d.aspect.3_2", 3.0f / 2.0f},
    {"engineg.layout2d.aspect.16_10", 16.0f / 10.0f},
    {"engineg.layout2d.aspect.16_9", 16.0f / 9.0f},
    {"engineg.layout2d.aspect.3_4", 3.0f / 4.0f},
    {"engineg.layout2d.aspect.2_3", 2.0f / 3.0f},
    {"engineg.layout2d.aspect.9_16", 9.0f / 16.0f}
};

ImU32 toColor(const std::array<double, 4>& source){
    const auto channel = [](double value){
        return static_cast<float>(std::clamp(value, 0.0, 1.0));
    };
    return ImGui::ColorConvertFloat4ToU32(
        ImVec4(
            channel(source[0]),
            channel(source[1]),
            channel(source[2]),
            channel(source[3])
        )
    );
}

ImGuiMouseCursor resizeCursorForHandle(int handle){
    switch(handle){
        case 0:
        case 4:
            return ImGuiMouseCursor_ResizeNWSE;
        case 2:
        case 6:
            return ImGuiMouseCursor_ResizeNESW;
        case 3:
        case 7:
            return ImGuiMouseCursor_ResizeEW;
        case 1:
        case 5:
            return ImGuiMouseCursor_ResizeNS;
        default:
            return ImGuiMouseCursor_Arrow;
    }
}

} // namespace

void Layout2DPanel::reset(){
    dragObjectId_ = 0;
    dragMode_ = 0;
    dragHandle_ = -1;
}

void Layout2DPanel::draw(
    Project& project,
    int& selectedObjectId,
    const ModifiedCallback& onObjectModified
){
    const bool open = ImGui::Begin(
        uiTitle("engineg.panel.layout2d.title").c_str(),
        nullptr,
        ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoScrollWithMouse
    );
    if(open){
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(
            Strings::getString("engineg.layout2d.edit_frame").c_str()
        );
        ImGui::SameLine();
        ImGui::SetNextItemWidth(150.0f);
        const std::string selectedAspectLabel = Strings::getString(
            kAspectOptions[aspectIndex_].labelKey
        );
        if(ImGui::BeginCombo(
               "##layout2dAspect",
               selectedAspectLabel.c_str()
           )){
            for(int index = 0;
                index < IM_ARRAYSIZE(kAspectOptions);
                ++index){
                const bool selected = index == aspectIndex_;
                const std::string aspectLabel = Strings::getString(
                    kAspectOptions[index].labelKey
                );
                if(ImGui::Selectable(
                       aspectLabel.c_str(),
                       selected
                   )){
                    aspectIndex_ = index;
                }
                if(selected){
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }
        if(ImGui::IsItemHovered()){
            ImGui::SetTooltip(
                "%s",
                Strings::getString("engineg.layout2d.edit_frame_tooltip").c_str()
            );
        }
        ImGui::SameLine();
        ImGui::TextDisabled(
            "%s",
            Strings::getString("engineg.layout2d.edit_frame_note").c_str()
        );
        ImGui::TextDisabled(
            "%s",
            Strings::getString("engineg.layout2d.controls_hint").c_str()
        );

        const ImVec2 contentPosition = ImGui::GetCursorScreenPos();
        const ImVec2 contentSize = ImGui::GetContentRegionAvail();
        if(contentSize.x > 8.0f && contentSize.y > 8.0f){
            const float margin = 10.0f;
            const float availableWidth = std::max(
                1.0f,
                contentSize.x - margin * 2.0f
            );
            const float availableHeight = std::max(
                1.0f,
                contentSize.y - margin * 2.0f
            );

            const float aspect = kAspectOptions[aspectIndex_].aspect;
            float screenWidth = availableWidth;
            float screenHeight = screenWidth / aspect;
            if(screenHeight > availableHeight){
                screenHeight = availableHeight;
                screenWidth = screenHeight * aspect;
            }
            screenWidth = std::max(1.0f, screenWidth);
            screenHeight = std::max(1.0f, screenHeight);

            const ImVec2 screenMin(
                contentPosition.x + (contentSize.x - screenWidth) * 0.5f,
                contentPosition.y + (contentSize.y - screenHeight) * 0.5f
            );
            const ImVec2 screenMax(
                screenMin.x + screenWidth,
                screenMin.y + screenHeight
            );

            ImGui::InvisibleButton(
                "##layout2DViewport",
                contentSize,
                ImGuiButtonFlags_MouseButtonLeft
            );
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            const bool clicked =
                ImGui::IsItemHovered() &&
                ImGui::IsMouseClicked(ImGuiMouseButton_Left);

            struct Layout2DItem {
                int id = 0;
                bool hasRect = false;
                bool hasCanvas = false;
                double x = 0.0;
                double y = 0.0;
                double width = 0.0;
                double height = 0.0;
                double z = 0.0;
                std::size_t order = 0;
                ImU32 color = 0;
            };

            const auto collectItems = [&](){
                std::vector<Layout2DItem> items;
                std::unordered_set<int> visited;
                std::size_t order = 0;
                const auto visit = [&](auto&& self, int id) -> void {
                    const ObjectData* object = project.findObject(id);
                    if(object == nullptr ||
                       object->world != World::TwoD ||
                       !visited.insert(id).second){
                        return;
                    }
                    if(object->transform2D.has_value()){
                        Layout2DItem item;
                        item.id = id;
                        item.hasRect = object->props.rect.has_value() ||
                            object->props.text.has_value() ||
                            object->props.sprite.has_value() ||
                            object->props.svg.has_value() ||
                            object->props.video.has_value();
                        item.hasCanvas = object->props.canvas.has_value();
                        const Transform2DData& transform =
                            *object->transform2D;
                        item.x = transform.position[0];
                        item.y = transform.position[1];
                        item.width = transform.width;
                        item.height = transform.height;
                        item.z = transform.position[2];
                        item.order = order++;
                        if(object->props.rect.has_value()){
                            item.color = toColor(
                                object->props.rect->color
                            );
                        }else if(object->props.text.has_value()){
                            item.color = toColor(
                                object->props.text->color
                            );
                        }else if(object->props.sprite.has_value()){
                            item.color = toColor(
                                object->props.sprite->color
                            );
                        }else if(object->props.svg.has_value()){
                            item.color = toColor(
                                object->props.svg->color
                            );
                        }else if(object->props.video.has_value()){
                            item.color = IM_COL32(96, 128, 220, 160);
                        }
                        items.push_back(item);
                    }
                    for(const int childId : object->children){
                        self(self, childId);
                    }
                };
                if(project.findObject(project.engine.ui2D) != nullptr){
                    visit(visit, project.engine.ui2D);
                }
                return items;
            };

            std::vector<Layout2DItem> items = collectItems();

            const auto selectedTransform = [&]() -> Transform2DData* {
                if(selectedObjectId == 0 ||
                   selectedObjectId == project.engine.ui2D){
                    return nullptr;
                }
                ObjectData* object = project.findObject(selectedObjectId);
                if(object == nullptr ||
                   object->world != World::TwoD ||
                   !object->transform2D.has_value()){
                    return nullptr;
                }
                return &(*object->transform2D);
            };

            const auto pickAt = [&](double u, double v) -> int {
                int bestId = 0;
                double bestZ = std::numeric_limits<double>::lowest();
                std::size_t bestOrder = 0;
                for(const Layout2DItem& item : items){
                    if(!item.hasRect ||
                       item.id == project.engine.ui2D ||
                       item.width <= 0.0 ||
                       item.height <= 0.0){
                        continue;
                    }
                    if(u < item.x || u > item.x + item.width ||
                       v < item.y || v > item.y + item.height){
                        continue;
                    }
                    if(bestId == 0 ||
                       item.z > bestZ ||
                       (item.z == bestZ && item.order > bestOrder)){
                        bestId = item.id;
                        bestZ = item.z;
                        bestOrder = item.order;
                    }
                }
                if(bestId != 0){
                    return bestId;
                }
                for(const Layout2DItem& item : items){
                    if(!item.hasCanvas ||
                       item.id == project.engine.ui2D ||
                       item.width <= 0.0 ||
                       item.height <= 0.0){
                        continue;
                    }
                    if(u < item.x || u > item.x + item.width ||
                       v < item.y || v > item.y + item.height){
                        continue;
                    }
                    if(bestId == 0 ||
                       item.z > bestZ ||
                       (item.z == bestZ && item.order > bestOrder)){
                        bestId = item.id;
                        bestZ = item.z;
                        bestOrder = item.order;
                    }
                }
                return bestId;
            };

            const auto handlePosition =
                [&](const Transform2DData& transform, int handle) -> ImVec2 {
                    const float left =
                        screenMin.x +
                        static_cast<float>(transform.position[0]) * screenWidth;
                    const float top =
                        screenMin.y +
                        static_cast<float>(transform.position[1]) * screenHeight;
                    const float right =
                        left + static_cast<float>(transform.width) * screenWidth;
                    const float bottom =
                        top + static_cast<float>(transform.height) * screenHeight;
                    const float centerX = (left + right) * 0.5f;
                    const float centerY = (top + bottom) * 0.5f;
                    switch(handle){
                        case 0: return ImVec2(left, top);
                        case 1: return ImVec2(centerX, top);
                        case 2: return ImVec2(right, top);
                        case 3: return ImVec2(right, centerY);
                        case 4: return ImVec2(right, bottom);
                        case 5: return ImVec2(centerX, bottom);
                        case 6: return ImVec2(left, bottom);
                        default: return ImVec2(left, centerY);
                    }
                };

            const auto handleUnderMouse =
                [&](const Transform2DData& transform) -> int {
                    const float radius = 7.0f;
                    int best = -1;
                    float bestDistance = radius * radius;
                    for(int handle = 0; handle < 8; ++handle){
                        const ImVec2 position =
                            handlePosition(transform, handle);
                        const float dx = position.x - mouse.x;
                        const float dy = position.y - mouse.y;
                        const float distance = dx * dx + dy * dy;
                        if(distance <= bestDistance){
                            bestDistance = distance;
                            best = handle;
                        }
                    }
                    return best;
                };

            int hoveredHandle = -1;
            if(ImGui::IsItemHovered() && dragMode_ == 0){
                if(const Transform2DData* selected = selectedTransform()){
                    hoveredHandle = handleUnderMouse(*selected);
                    if(hoveredHandle >= 0){
                        ImGui::SetMouseCursor(
                            resizeCursorForHandle(hoveredHandle)
                        );
                    }
                }
            }

            if(clicked){
                int handle = -1;
                if(const Transform2DData* selected = selectedTransform()){
                    handle = handleUnderMouse(*selected);
                }
                if(handle >= 0 && selectedObjectId != 0){
                    dragObjectId_ = selectedObjectId;
                    dragMode_ = 2;
                    dragHandle_ = handle;
                    dragStartMouse_[0] = mouse.x;
                    dragStartMouse_[1] = mouse.y;
                    dragScreenRect_[0] = screenMin.x;
                    dragScreenRect_[1] = screenMin.y;
                    dragScreenRect_[2] = screenWidth;
                    dragScreenRect_[3] = screenHeight;
                    if(const Transform2DData* selected =
                           selectedTransform()){
                        dragStartTransform_ = *selected;
                    }
                }else{
                    int picked = 0;
                    if(mouse.x >= screenMin.x && mouse.x <= screenMax.x &&
                       mouse.y >= screenMin.y && mouse.y <= screenMax.y){
                        picked = pickAt(
                            static_cast<double>(mouse.x - screenMin.x) /
                                screenWidth,
                            static_cast<double>(mouse.y - screenMin.y) /
                                screenHeight
                        );
                    }
                    selectedObjectId = picked;
                    dragObjectId_ = 0;
                    dragMode_ = 0;
                    dragHandle_ = -1;
                    if(picked != 0 && picked != project.engine.ui2D){
                        ObjectData* pickedObject =
                            project.findObject(picked);
                        if(pickedObject != nullptr &&
                           pickedObject->transform2D.has_value()){
                            dragObjectId_ = picked;
                            dragMode_ = 1;
                            dragStartMouse_[0] = mouse.x;
                            dragStartMouse_[1] = mouse.y;
                            dragScreenRect_[0] = screenMin.x;
                            dragScreenRect_[1] = screenMin.y;
                            dragScreenRect_[2] = screenWidth;
                            dragScreenRect_[3] = screenHeight;
                            dragStartTransform_ =
                                *pickedObject->transform2D;
                        }
                    }
                }
            }

            if(dragObjectId_ != 0){
                if(!ImGui::IsMouseDown(ImGuiMouseButton_Left)){
                    dragObjectId_ = 0;
                    dragMode_ = 0;
                    dragHandle_ = -1;
                }else{
                    ObjectData* dragged =
                        project.findObject(dragObjectId_);
                    if(dragged == nullptr ||
                       dragged->world != World::TwoD ||
                       !dragged->transform2D.has_value()){
                        dragObjectId_ = 0;
                        dragMode_ = 0;
                        dragHandle_ = -1;
                    }else{
                        const double dragScreenWidth = std::max(
                            1.0,
                            static_cast<double>(dragScreenRect_[2])
                        );
                        const double dragScreenHeight = std::max(
                            1.0,
                            static_cast<double>(dragScreenRect_[3])
                        );
                        const double deltaX =
                            (mouse.x - dragStartMouse_[0]) /
                            dragScreenWidth;
                        const double deltaY =
                            (mouse.y - dragStartMouse_[1]) /
                            dragScreenHeight;
                        Transform2DData updated = dragStartTransform_;
                        if(dragMode_ == 1){
                            updated.position[0] += deltaX;
                            updated.position[1] += deltaY;
                        }else if(dragMode_ == 2){
                            double left = updated.position[0];
                            double top = updated.position[1];
                            double right = left + updated.width;
                            double bottom = top + updated.height;
                            switch(dragHandle_){
                                case 0:
                                    left += deltaX;
                                    top += deltaY;
                                    break;
                                case 1:
                                    top += deltaY;
                                    break;
                                case 2:
                                    right += deltaX;
                                    top += deltaY;
                                    break;
                                case 3:
                                    right += deltaX;
                                    break;
                                case 4:
                                    right += deltaX;
                                    bottom += deltaY;
                                    break;
                                case 5:
                                    bottom += deltaY;
                                    break;
                                case 6:
                                    left += deltaX;
                                    bottom += deltaY;
                                    break;
                                case 7:
                                    left += deltaX;
                                    break;
                                default:
                                    break;
                            }
                            const double minimumWidth = std::max(
                                1.0e-4,
                                std::min(
                                    dragStartTransform_.width,
                                    6.0 / dragScreenWidth
                                )
                            );
                            const double minimumHeight = std::max(
                                1.0e-4,
                                std::min(
                                    dragStartTransform_.height,
                                    6.0 / dragScreenHeight
                                )
                            );
                            if(right - left < minimumWidth){
                                if(dragHandle_ == 0 ||
                                   dragHandle_ == 6 ||
                                   dragHandle_ == 7){
                                    left = right - minimumWidth;
                                }else{
                                    right = left + minimumWidth;
                                }
                            }
                            if(bottom - top < minimumHeight){
                                if(dragHandle_ == 0 ||
                                   dragHandle_ == 1 ||
                                   dragHandle_ == 2){
                                    top = bottom - minimumHeight;
                                }else{
                                    bottom = top + minimumHeight;
                                }
                            }
                            updated.position[0] = left;
                            updated.position[1] = top;
                            updated.width = right - left;
                            updated.height = bottom - top;
                        }
                        Transform2DData& current = *dragged->transform2D;
                        const bool changed =
                            std::fabs(
                                updated.position[0] - current.position[0]
                            ) > 1.0e-9 ||
                            std::fabs(
                                updated.position[1] - current.position[1]
                            ) > 1.0e-9 ||
                            std::fabs(updated.width - current.width) >
                                1.0e-9 ||
                            std::fabs(updated.height - current.height) >
                                1.0e-9;
                        if(changed){
                            current = updated;
                            if(onObjectModified){
                                onObjectModified(dragged->id);
                            }
                        }
                    }
                }
            }

            if(ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
               ImGui::IsKeyPressed(ImGuiKey_Escape, false)){
                selectedObjectId = 0;
                dragObjectId_ = 0;
                dragMode_ = 0;
                dragHandle_ = -1;
            }

            items = collectItems();
            const Transform2DData* selectedTransformAfter =
                selectedTransform();
            const ObjectData* selectedObjectAfter =
                selectedObjectId != 0
                    ? project.findObject(selectedObjectId)
                    : nullptr;

            ImDrawList* drawList = ImGui::GetWindowDrawList();
            drawList->PushClipRect(
                contentPosition,
                ImVec2(
                    contentPosition.x + contentSize.x,
                    contentPosition.y + contentSize.y
                ),
                true
            );
            drawList->AddRectFilled(
                screenMin,
                screenMax,
                IM_COL32(27, 32, 44, 255)
            );
            drawList->PushClipRect(screenMin, screenMax, true);
            for(int line = 1; line < 10; ++line){
                const float fraction =
                    static_cast<float>(line) / 10.0f;
                const ImU32 gridColor = line == 5
                    ? IM_COL32(255, 255, 255, 28)
                    : IM_COL32(255, 255, 255, 14);
                drawList->AddLine(
                    ImVec2(
                        screenMin.x + screenWidth * fraction,
                        screenMin.y
                    ),
                    ImVec2(
                        screenMin.x + screenWidth * fraction,
                        screenMax.y
                    ),
                    gridColor
                );
                drawList->AddLine(
                    ImVec2(
                        screenMin.x,
                        screenMin.y + screenHeight * fraction
                    ),
                    ImVec2(
                        screenMax.x,
                        screenMin.y + screenHeight * fraction
                    ),
                    gridColor
                );
            }

            std::vector<const Layout2DItem*> rects;
            rects.reserve(items.size());
            for(const Layout2DItem& item : items){
                if(item.hasRect){
                    rects.push_back(&item);
                }
            }
            std::stable_sort(
                rects.begin(),
                rects.end(),
                [](const Layout2DItem* left, const Layout2DItem* right){
                    return left->z < right->z;
                }
            );
            for(const Layout2DItem* item : rects){
                if(item->width <= 0.0 || item->height <= 0.0){
                    continue;
                }
                const ImVec2 minimum(
                    screenMin.x +
                        static_cast<float>(item->x) * screenWidth,
                    screenMin.y +
                        static_cast<float>(item->y) * screenHeight
                );
                const ImVec2 maximum(
                    minimum.x +
                        static_cast<float>(item->width) * screenWidth,
                    minimum.y +
                        static_cast<float>(item->height) * screenHeight
                );
                drawList->AddRectFilled(minimum, maximum, item->color);
            }
            for(const Layout2DItem& item : items){
                if(!item.hasCanvas ||
                   item.width <= 0.0 ||
                   item.height <= 0.0){
                    continue;
                }
                const ImVec2 minimum(
                    screenMin.x +
                        static_cast<float>(item.x) * screenWidth,
                    screenMin.y +
                        static_cast<float>(item.y) * screenHeight
                );
                const ImVec2 maximum(
                    minimum.x +
                        static_cast<float>(item.width) * screenWidth,
                    minimum.y +
                        static_cast<float>(item.height) * screenHeight
                );
                drawList->AddRect(
                    minimum,
                    maximum,
                    IM_COL32(95, 175, 255, 125),
                    0.0f,
                    0,
                    1.0f
                );
            }
            drawList->PopClipRect();

            drawList->AddRect(
                screenMin,
                screenMax,
                IM_COL32(110, 130, 160, 210),
                0.0f,
                0,
                1.0f
            );

            if(selectedTransformAfter != nullptr){
                const ImVec2 minimum(
                    screenMin.x +
                        static_cast<float>(
                            selectedTransformAfter->position[0]
                        ) * screenWidth,
                    screenMin.y +
                        static_cast<float>(
                            selectedTransformAfter->position[1]
                        ) * screenHeight
                );
                const ImVec2 maximum(
                    minimum.x +
                        static_cast<float>(
                            selectedTransformAfter->width
                        ) * screenWidth,
                    minimum.y +
                        static_cast<float>(
                            selectedTransformAfter->height
                        ) * screenHeight
                );
                drawList->AddRect(
                    minimum,
                    maximum,
                    IM_COL32(255, 171, 45, 75),
                    0.0f,
                    0,
                    5.0f
                );
                drawList->AddRect(
                    minimum,
                    maximum,
                    IM_COL32(255, 171, 45, 235),
                    0.0f,
                    0,
                    2.0f
                );
                for(int handle = 0; handle < 8; ++handle){
                    const ImVec2 position =
                        handlePosition(*selectedTransformAfter, handle);
                    const bool activeHandle =
                        dragMode_ == 2 &&
                        dragObjectId_ == selectedObjectId &&
                        dragHandle_ == handle;
                    const bool highlight =
                        activeHandle || handle == hoveredHandle;
                    drawList->AddRectFilled(
                        ImVec2(position.x - 4.0f, position.y - 4.0f),
                        ImVec2(position.x + 4.0f, position.y + 4.0f),
                        highlight
                            ? IM_COL32(255, 171, 45, 255)
                            : IM_COL32(245, 243, 235, 255)
                    );
                    drawList->AddRect(
                        ImVec2(position.x - 4.0f, position.y - 4.0f),
                        ImVec2(position.x + 4.0f, position.y + 4.0f),
                        IM_COL32(20, 24, 32, 255),
                        0.0f,
                        0,
                        1.0f
                    );
                }
            }else if(selectedObjectAfter != nullptr &&
                     selectedObjectAfter->id == project.engine.ui2D){
                drawList->AddRect(
                    screenMin,
                    screenMax,
                    IM_COL32(255, 171, 45, 200),
                    0.0f,
                    0,
                    2.0f
                );
            }

            if(project.findObject(project.engine.ui2D) == nullptr){
                drawList->AddText(
                    ImVec2(screenMin.x + 10.0f, screenMin.y + 10.0f),
                    IM_COL32(255, 120, 120, 220),
                    Strings::getString(
                        "engineg.layout2d.root_missing"
                    ).c_str()
                );
            }

            drawList->PopClipRect();
        }
    }
    ImGui::End();
}

} // namespace editor
