// Objects tree plus object creation/duplication/rename/delete actions.
#include "Editor.hpp"
#include "EditorShared.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace editor {

namespace {

enum Preset : int {
    PresetEmpty = 0,
    PresetMesh = 1,
    PresetCamera = 2,
    PresetLight = 3,
    PresetRect = 4,
    PresetCanvas = 5,
    PresetAudioEmitter = 6,
    PresetAudioSource2D = 7
};

} // namespace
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
        label += Strings::getString("engineg.objects.label.root_suffix");
    }
    if(object.props.camera.has_value()){
        label += Strings::getString("engineg.objects.label.camera_suffix");
    }
    if(object.props.light.has_value()){
        label += Strings::getString("engineg.objects.label.light_suffix");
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
    if(ImGui::IsItemClicked(ImGuiMouseButton_Right)){
        selectedObjectId_ = id;
        objectContextId_ = id;
        objectContextPending_ = true;
    }
    if(!isRootObject(id) && ImGui::BeginDragDropSource()){
        ImGui::SetDragDropPayload(
            "ENGINEG_OBJECT",
            &id,
            sizeof(int)
        );
        ImGui::TextUnformatted(object.name.c_str());
        ImGui::EndDragDropSource();
    }
    if(ImGui::BeginDragDropTarget()){
        if(const ImGuiPayload* payload =
               ImGui::AcceptDragDropPayload("ENGINEG_OBJECT")){
            if(payload->DataSize == static_cast<int>(sizeof(int))){
                const int sourceId = *static_cast<const int*>(payload->Data);
                reparentObject(sourceId, id);
            }
        }
        ImGui::EndDragDropTarget();
    }
    if(ImGui::IsItemHovered()){
        ImGui::SetTooltip(
            Strings::getString("engineg.objects.tooltip").c_str(),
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
        renameFocusInput_ = true;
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
        case PresetAudioEmitter:
            world = World::ThreeD;
            break;
        case PresetRect:
        case PresetCanvas:
        case PresetAudioSource2D:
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
            Strings::getString("engineg.objects.error.cannot_add_title"),
            Strings::format(
                "engineg.objects.error.root_missing",
                worldName(world)
            )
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
        case PresetAudioEmitter:
            baseName = "AudioEmitter";
            break;
        case PresetAudioSource2D:
            baseName = "AudioSource2D";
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
            // Pipeline nodes are cameras with a Graphic Pipe Input; keep the
            // Camera preset directly visible in the Pipeline panel.
            object.props.graphicPipeInput = GraphicPipeInputPropData{};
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
        case PresetAudioEmitter:
            object.props.audioEmitter = AudioEmitterPropData{};
            break;
        case PresetAudioSource2D:
            object.props.audioSource2D = AudioSource2DPropData{};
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
    setStatus(Strings::format("engineg.status.added_object", added.className));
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
    copy.name += Strings::getString("engineg.objects.copy_suffix");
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
    setStatus(Strings::getString("engineg.status.duplicated_object"));
}

bool EditorApp::reparentObject(int sourceId, int newParentId){
    if(!session_.isOpen()){
        return false;
    }
    if(sourceId <= 0 || newParentId <= 0 || sourceId == newParentId ||
       isRootObject(sourceId)){
        return false;
    }

    Project& project = session_.project();
    ObjectData* source = project.findObject(sourceId);
    ObjectData* newParent = project.findObject(newParentId);
    if(source == nullptr || newParent == nullptr ||
       source->world != newParent->world ||
       source->parent == newParentId){
        return false;
    }

    std::unordered_set<int> subtree;
    collectSubtreeIds(sourceId, subtree);
    if(subtree.count(newParentId) != 0){
        return false;
    }

    if(ObjectData* oldParent = project.findObject(source->parent)){
        oldParent->children.erase(
            std::remove(
                oldParent->children.begin(),
                oldParent->children.end(),
                sourceId
            ),
            oldParent->children.end()
        );
    }
    newParent->children.erase(
        std::remove(
            newParent->children.begin(),
            newParent->children.end(),
            sourceId
        ),
        newParent->children.end()
    );
    newParent->children.push_back(sourceId);
    source->parent = newParentId;
    markStructureModified();
    setStatus(Strings::format("engineg.status.moved_object", newParent->name));
    return true;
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
    // Audio graph nodes are derived from objects; drop links that referenced
    // the removed components (same policy as stale image pipeline links:
    // validation reports anything that remains inconsistent).
    std::unordered_set<int> removedAudioNodes;
    for(const int removeId : ids){
        for(int kind = 0; kind < 3; ++kind){
            removedAudioNodes.insert(audioComponentNodeId(
                removeId,
                static_cast<AudioComponentKind>(kind)
            ));
        }
    }
    auto& audioLinks = project.engine.audioLinks;
    audioLinks.erase(
        std::remove_if(
            audioLinks.begin(),
            audioLinks.end(),
            [&](const AudioLinkData& link){
                return removedAudioNodes.count(link.sourceNode) != 0 ||
                    removedAudioNodes.count(link.targetNode) != 0;
            }
        ),
        audioLinks.end()
    );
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
        renameFocusInput_ = true;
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
        modalError_ = Strings::getString(
            "engineg.objects.error.object_missing"
        );
        return;
    }

    const std::string name = trimCopy(renameBuffer_);
    if(name.empty()){
        modalError_ = Strings::getString(
            "engineg.objects.error.name_empty"
        );
        return;
    }

    object->name = name;
    markObjectModified(object->id);
    setStatus(Strings::getString("engineg.status.renamed_object"));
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
    setStatus(Strings::getString("engineg.status.deleted_object"));
    ImGui::CloseCurrentPopup();
}

void EditorApp::drawObjectsPanel(){
    ImGui::Begin(
        uiTitle("engineg.panel.objects.title").c_str(),
        nullptr,
        ImGuiWindowFlags_NoCollapse
    );

    if(!session_.isOpen()){
        ImGui::End();
        return;
    }

    Project& project = session_.project();

    const ObjectData* selected = selectedObject();
    const bool canRename = selected != nullptr;
    const bool canDeleteOrDuplicate =
        selected != nullptr && !isRootObject(selected->id);

    ImGui::BeginDisabled(!canRename);
    if(ImGui::Button(Strings::getString("engineg.common.rename").c_str())){
        requestRenameSelected();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!canDeleteOrDuplicate);
    if(ImGui::Button(Strings::getString("engineg.common.duplicate").c_str())){
        duplicateSelectedObject();
    }
    ImGui::SameLine();
    if(ImGui::Button(Strings::getString("engineg.common.delete").c_str())){
        requestDeleteSelected();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!canRename);
    if(ImGui::Button(Strings::getString("engineg.objects.deselect").c_str())){
        selectedObjectId_ = 0;
    }
    ImGui::EndDisabled();

    ImGui::Separator();

    std::unordered_set<int> visited;

    ImGui::SeparatorText(
        Strings::getString("engineg.common.world_3d").c_str()
    );
    if(project.findObject(project.engine.world3D) != nullptr){
        drawObjectNode(project.engine.world3D, visited);
    }else{
        ImGui::TextDisabled(
            "%s",
            Strings::getString("engineg.objects.error.root3d_missing").c_str()
        );
    }

    ImGui::SeparatorText(
        Strings::getString("engineg.common.world_2d").c_str()
    );
    if(project.findObject(project.engine.ui2D) != nullptr){
        drawObjectNode(project.engine.ui2D, visited);
    }else{
        ImGui::TextDisabled(
            "%s",
            Strings::getString("engineg.objects.error.root2d_missing").c_str()
        );
    }

    if(objectContextPending_){
        objectContextPending_ = false;
        ImGui::OpenPopup("##ObjectContext");
    }
    if(ImGui::BeginPopup("##ObjectContext")){
        ObjectData* target = project.findObject(objectContextId_);
        if(target == nullptr){
            ImGui::CloseCurrentPopup();
        }else{
            const int targetId = target->id;
            const World targetWorld = target->world;
            ImGui::TextDisabled("%s", target->name.c_str());
            ImGui::Separator();
            if(ImGui::BeginMenu(
                   Strings::getString(
                       "engineg.objects.context.add_child"
                   ).c_str()
               )){
                if(targetWorld == World::ThreeD){
                    if(ImGui::MenuItem(
                           Strings::getString(
                               "engineg.objects.preset.empty"
                           ).c_str()
                       )){
                        newObjectPreset_ = PresetEmpty;
                        selectedObjectId_ = targetId;
                        addObjectFromPreset();
                    }
                    if(ImGui::MenuItem(
                           Strings::getString(
                               "engineg.property.mesh"
                           ).c_str()
                       )){
                        newObjectPreset_ = PresetMesh;
                        selectedObjectId_ = targetId;
                        addObjectFromPreset();
                    }
                    if(ImGui::MenuItem(
                           Strings::getString(
                               "engineg.property.camera"
                           ).c_str()
                       )){
                        newObjectPreset_ = PresetCamera;
                        selectedObjectId_ = targetId;
                        addObjectFromPreset();
                    }
                    if(ImGui::MenuItem(
                           Strings::getString(
                               "engineg.property.light"
                           ).c_str()
                       )){
                        newObjectPreset_ = PresetLight;
                        selectedObjectId_ = targetId;
                        addObjectFromPreset();
                    }
                    if(ImGui::MenuItem(
                           Strings::getString(
                               "engineg.property.audio_emitter"
                           ).c_str()
                       )){
                        newObjectPreset_ = PresetAudioEmitter;
                        selectedObjectId_ = targetId;
                        addObjectFromPreset();
                    }
                }else{
                    if(ImGui::MenuItem(
                           Strings::getString(
                               "engineg.objects.preset.empty"
                           ).c_str()
                       )){
                        newObjectPreset_ = PresetEmpty;
                        selectedObjectId_ = targetId;
                        addObjectFromPreset();
                    }
                    if(ImGui::MenuItem(
                           Strings::getString(
                               "engineg.property.rect"
                           ).c_str()
                       )){
                        newObjectPreset_ = PresetRect;
                        selectedObjectId_ = targetId;
                        addObjectFromPreset();
                    }
                    if(ImGui::MenuItem(
                           Strings::getString(
                               "engineg.property.canvas"
                           ).c_str()
                       )){
                        newObjectPreset_ = PresetCanvas;
                        selectedObjectId_ = targetId;
                        addObjectFromPreset();
                    }
                    if(ImGui::MenuItem(
                           Strings::getString(
                               "engineg.property.audio_source_2d"
                           ).c_str()
                       )){
                        newObjectPreset_ = PresetAudioSource2D;
                        selectedObjectId_ = targetId;
                        addObjectFromPreset();
                    }
                }
                ImGui::EndMenu();
            }
            ImGui::Separator();
            if(ImGui::MenuItem(
                   Strings::getString("engineg.common.rename").c_str()
               )){
                selectedObjectId_ = targetId;
                requestRenameSelected();
            }
            if(ImGui::MenuItem(
                   Strings::getString(
                       "engineg.common.duplicate"
                   ).c_str(),
                   nullptr,
                   false,
                   !isRootObject(targetId)
               )){
                selectedObjectId_ = targetId;
                duplicateSelectedObject();
            }
            if(ImGui::MenuItem(
                   Strings::getString("engineg.common.delete").c_str(),
                   nullptr,
                   false,
                   !isRootObject(targetId)
               )){
                selectedObjectId_ = targetId;
                requestDeleteSelected();
            }
        }
        ImGui::EndPopup();
    }

    ImGui::Separator();
    ImGui::TextDisabled(
        Strings::getString("engineg.project.objects_pipes").c_str(),
        project.objects.size(),
        project.engine.pipes.size() + project.engine.propertyPipes.size() +
            project.engine.pipelineLinks.size()
    );
    ImGui::TextDisabled(
        "%s",
        Strings::getString("engineg.objects.hint.rename_f2").c_str()
    );
    ImGui::TextDisabled(
        "%s",
        Strings::getString("engineg.objects.hint.reparent").c_str()
    );
    ImGui::TextDisabled(
        "%s",
        Strings::getString("engineg.objects.hint.context_child").c_str()
    );
    ImGui::TextDisabled(
        "%s",
        Strings::getString("engineg.objects.hint.preview_controls").c_str()
    );

    if(ImGui::IsWindowFocused() &&
       ImGui::IsKeyPressed(ImGuiKey_F2, false)){
        requestRenameSelected();
    }

    ImGui::End();
}


} // namespace editor
