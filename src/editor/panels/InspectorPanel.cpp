// Unity-style Inspector: built-in Transform plus add/remove property blocks and
// script behaviors. Property fields live one indentation level below their
// collapsible property header.
#include "Editor.hpp"
#include "EditorShared.hpp"

#include "scripts/ScriptCatalog.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace editor {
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
    bool structureChanged = false;
    std::string removeProperty;

    if(ImGui::CollapsingHeader(
           "Transform",
           ImGuiTreeNodeFlags_DefaultOpen
       )){
        ImGui::Indent();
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
        if(!object->transform.has_value() && !object->transform2D.has_value()){
            ImGui::TextDisabled("Transform is missing for this world.");
        }
        ImGui::TextDisabled(
            "Transform is built in and cannot be removed."
        );
        ImGui::Unindent();
    }

    if(object->props.mesh.has_value()){
        ImGui::PushID("mesh");
        if(ImGui::CollapsingHeader(
               "Mesh",
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            MeshPropData& mesh = *object->props.mesh;
            char source[1024];
            std::snprintf(source, sizeof(source), "%s", mesh.source.c_str());
            if(ImGui::InputText("Source", source, sizeof(source))){
                mesh.source = source;
                changed = true;
            }
            std::string dropped;
            if(acceptFilePathDrop("Assets/Models/", dropped)){
                mesh.source = dropped;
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
            if(ImGui::Button("Remove Mesh")){
                removeProperty = "mesh";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.shader.has_value()){
        ImGui::PushID("shader");
        if(ImGui::CollapsingHeader(
               "Shader",
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            ShaderPropData& shader = *object->props.shader;
            char config[512];
            std::snprintf(config, sizeof(config), "%s", shader.config.c_str());
            if(ImGui::InputText("Config", config, sizeof(config))){
                shader.config = config;
                changed = true;
            }
            std::string dropped;
            if(acceptFilePathDrop("Assets/Shaders/", dropped)){
                shader.config = dropped;
                changed = true;
            }
            if(ImGui::Button("Remove Shader")){
                removeProperty = "shader";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.camera.has_value()){
        ImGui::PushID("camera");
        if(ImGui::CollapsingHeader(
               "Camera",
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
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
            char rayTracingShader[512];
            std::snprintf(
                rayTracingShader,
                sizeof(rayTracingShader),
                "%s",
                camera.raytracingShader.c_str()
            );
            if(ImGui::InputText(
                   "Raytracing shader",
                   rayTracingShader,
                   sizeof(rayTracingShader)
               )){
                camera.raytracingShader = rayTracingShader;
                changed = true;
            }
            std::string droppedRayTracingShader;
            if(acceptFilePathDrop(
                   "Assets/Shaders/",
                   droppedRayTracingShader
               ) &&
               lowerAscii(std::filesystem::path(
                   droppedRayTracingShader
               ).extension().generic_string()) == ".json"){
                camera.raytracingShader = droppedRayTracingShader;
                changed = true;
            }
            ImGui::TextDisabled(
                "JSON config under Assets/Shaders; its 'shader' field names "
                "a compute SPIR-V."
            );

            ImGui::Separator();
            ImGui::SeparatorText("Skybox");
            static const char* const skyboxModeLabels[] = {
                "Solid Color",
                "Cubemap",
                "Skybox Shader"
            };
            const int skyboxModeIndex =
                static_cast<int>(camera.skyboxMode);
            if(ImGui::BeginCombo(
                   "Skybox",
                   skyboxModeLabels[std::clamp(
                       skyboxModeIndex,
                       0,
                       2
                   )]
               )){
                for(int mode = 0; mode < 3; ++mode){
                    const bool selected = mode == skyboxModeIndex;
                    if(ImGui::Selectable(
                           skyboxModeLabels[mode],
                           selected
                       )){
                        if(mode != skyboxModeIndex){
                            camera.skyboxMode =
                                static_cast<SkyboxMode>(mode);
                            changed = true;
                        }
                    }
                    if(selected){
                        ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }

            float clearColor[4] = {
                static_cast<float>(camera.clearColor[0]),
                static_cast<float>(camera.clearColor[1]),
                static_cast<float>(camera.clearColor[2]),
                static_cast<float>(camera.clearColor[3])
            };
            if(ImGui::ColorEdit4(
                   "Clear Color",
                   clearColor,
                   ImGuiColorEditFlags_AlphaBar
               )){
                for(std::size_t index = 0; index < 4; ++index){
                    camera.clearColor[index] = clearColor[index];
                }
                changed = true;
            }

            if(camera.skyboxMode != SkyboxMode::SolidColor){
                char skybox[512];
                std::snprintf(
                    skybox,
                    sizeof(skybox),
                    "%s",
                    camera.skybox.c_str()
                );
                if(ImGui::InputText("Skybox JSON", skybox, sizeof(skybox))){
                    camera.skybox = skybox;
                    changed = true;
                }
                std::string droppedSkybox;
                if(acceptFilePathDrop(
                       "Assets/Skyboxes/",
                       droppedSkybox
                   )){
                    camera.skybox = droppedSkybox;
                    changed = true;
                }
                ImGui::TextDisabled(
                    "JSON under Assets/Skyboxes. Its format must match the "
                    "selected Skybox mode."
                );
            }

            if(camera.skyboxMode == SkyboxMode::Shader){
                int skyboxTime = static_cast<int>(camera.skyboxTime);
                if(ImGui::InputInt("Skybox Time", &skyboxTime)){
                    camera.skyboxTime =
                        static_cast<std::int32_t>(skyboxTime);
                    changed = true;
                }
                int skyboxVariant = static_cast<int>(camera.skyboxVariant);
                if(ImGui::InputInt(
                       "Skybox Variant",
                       &skyboxVariant
                   )){
                    camera.skyboxVariant =
                        static_cast<std::int32_t>(skyboxVariant);
                    changed = true;
                }
                ImGui::TextDisabled(
                    "Passed unchanged to the skybox shader; units are "
                    "defined by the shader."
                );
            }

            if(!object->props.graphicPipeInput.has_value()){
                ImGui::TextDisabled(
                    "Not shown in Pipeline: Graphic Pipe Input is missing."
                );
                if(ImGui::Button("Add Graphic Pipe Input")){
                    object->props.graphicPipeInput =
                        GraphicPipeInputPropData{};
                    structureChanged = true;
                }
            }
            if(ImGui::Button("Remove Camera")){
                removeProperty = "camera";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.light.has_value()){
        ImGui::PushID("light");
        if(ImGui::CollapsingHeader(
               "Light",
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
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
            if(ImGui::Button("Remove Light")){
                removeProperty = "light";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.graphicPipeInput.has_value()){
        ImGui::PushID("graphicPipeInput");
        if(ImGui::CollapsingHeader(
               "Graphic Pipe Input",
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            GraphicPipeInputPropData& input = *object->props.graphicPipeInput;
            changed |= ImGui::DragInt(
                "Pipe", &input.pipe, 0.1f, 0, 999999
            );
            if(ImGui::Button("Remove Graphic Pipe Input")){
                removeProperty = "graphicPipeInput";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.animator.has_value()){
        ImGui::PushID("animator");
        if(ImGui::CollapsingHeader(
               "Animator",
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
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
            if(ImGui::Button("Remove Animator")){
                removeProperty = "animator";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.rect.has_value()){
        ImGui::PushID("rect");
        if(ImGui::CollapsingHeader(
               "Rect",
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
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
            if(ImGui::Button("Remove Rect")){
                removeProperty = "rect";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.canvas.has_value()){
        ImGui::PushID("canvas");
        if(ImGui::CollapsingHeader(
               "Canvas",
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            CanvasPropData& canvas = *object->props.canvas;
            changed |= ImGui::DragInt(
                "Pipe", &canvas.pipe, 0.1f, 0, 999999
            );
            if(ImGui::Button("Remove Canvas")){
                removeProperty = "canvas";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(!removeProperty.empty()){
        if(removeProperty == "mesh") object->props.mesh.reset();
        else if(removeProperty == "shader") object->props.shader.reset();
        else if(removeProperty == "camera") object->props.camera.reset();
        else if(removeProperty == "light") object->props.light.reset();
        else if(removeProperty == "graphicPipeInput"){
            object->props.graphicPipeInput.reset();
        }else if(removeProperty == "animator"){
            object->props.animator.reset();
        }else if(removeProperty == "rect"){
            object->props.rect.reset();
        }else if(removeProperty == "canvas"){
            object->props.canvas.reset();
        }
        structureChanged = true;
    }

    if(ImGui::Button("Add Property...")){
        ImGui::OpenPopup("##InventoryAddProperty");
    }
    ImGui::SameLine();
    ImGui::TextDisabled("Remove buttons delete a property block.");
    if(ImGui::BeginPopup("##InventoryAddProperty")){
        bool anyAvailable = false;
        const auto addEntry = [&](const char* label, auto&& add){
            anyAvailable = true;
            if(ImGui::MenuItem(label)){
                add();
                structureChanged = true;
                ImGui::CloseCurrentPopup();
            }
        };

        if(object->world == World::ThreeD){
            if(!object->props.mesh.has_value()){
                addEntry("Mesh", [&](){
                    object->props.mesh = MeshPropData{};
                });
            }
            if(!object->props.shader.has_value()){
                addEntry("Shader", [&](){
                    object->props.shader = ShaderPropData{"mesh.json"};
                });
            }
            if(!object->props.camera.has_value()){
                addEntry("Camera", [&](){
                    object->props.camera = CameraPropData{};
                    if(!object->props.graphicPipeInput.has_value()){
                        object->props.graphicPipeInput =
                            GraphicPipeInputPropData{};
                    }
                });
            }
            if(!object->props.light.has_value()){
                addEntry("Light", [&](){
                    object->props.light = LightPropData{};
                });
            }
            if(!object->props.graphicPipeInput.has_value()){
                addEntry("Graphic Pipe Input", [&](){
                    object->props.graphicPipeInput =
                        GraphicPipeInputPropData{};
                });
            }
            if(!object->props.animator.has_value()){
                addEntry("Animator", [&](){
                    object->props.animator = AnimatorPropData{};
                });
            }
        }else{
            if(!object->props.rect.has_value()){
                addEntry("Rect", [&](){
                    object->props.rect = Rect2DPropData{};
                });
            }
            if(!object->props.canvas.has_value()){
                addEntry("Canvas", [&](){
                    object->props.canvas = CanvasPropData{};
                });
            }
        }
        if(!anyAvailable){
            ImGui::TextDisabled("All properties are already present.");
        }
        ImGui::EndPopup();
    }

    const std::vector<ScriptInfo> scripts =
        collectProjectScripts(session_.root());

    const bool behaviorsOpen = ImGui::CollapsingHeader(
        "Behaviors",
        ImGuiTreeNodeFlags_DefaultOpen
    );
    std::string droppedBehaviorPath;
    if(acceptFilePathDrop("", droppedBehaviorPath)){
        const ScriptInfo* matchedScript = nullptr;
        for(const ScriptInfo& script : scripts){
            if(behaviorMatchesScript(droppedBehaviorPath, script)){
                matchedScript = &script;
                break;
            }
        }
        if(matchedScript == nullptr){
            setStatus("Drop a .hpp script from Scripts here.");
        }else if(!matchedScript->worldKnown ||
                 matchedScript->world != object->world){
            setStatus(
                "Script " + matchedScript->className +
                " belongs to a different world."
            );
        }else if(!matchedScript->hasSourceFile){
            setStatus(
                "Script " + matchedScript->className +
                " is missing its .cpp file."
            );
        }else{
            const bool alreadyAttached = std::any_of(
                object->behaviors.begin(),
                object->behaviors.end(),
                [matchedScript](const std::string& behavior){
                    return behaviorMatchesScript(behavior, *matchedScript);
                }
            );
            if(alreadyAttached){
                setStatus("Script is already attached.");
            }else{
                object->behaviors.push_back(matchedScript->relativePath);
                structureChanged = true;
                setStatus("Attached " + matchedScript->className);
            }
        }
    }

    if(behaviorsOpen){
        ImGui::Indent();
        int removeBehaviorIndex = -1;
        int moveBehaviorIndex = -1;
        int moveBehaviorDirection = 0;

        if(object->behaviors.empty()){
            ImGui::TextDisabled("No scripts attached.");
        }else{
            for(std::size_t index = 0; index < object->behaviors.size(); ++index){
                ImGui::PushID(static_cast<int>(index));
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(object->behaviors[index].c_str());
                ImGui::SameLine();
                if(ImGui::SmallButton("Up") && index > 0){
                    moveBehaviorIndex = static_cast<int>(index);
                    moveBehaviorDirection = -1;
                }
                ImGui::SameLine();
                if(ImGui::SmallButton("Down") &&
                   index + 1 < object->behaviors.size()){
                    moveBehaviorIndex = static_cast<int>(index);
                    moveBehaviorDirection = 1;
                }
                ImGui::SameLine();
                if(ImGui::SmallButton("Remove")){
                    removeBehaviorIndex = static_cast<int>(index);
                }
                ImGui::PopID();
            }
        }

        if(ImGui::Button("Attach Script...")){
            ImGui::OpenPopup("##AttachScript");
        }
        if(ImGui::BeginPopup("##AttachScript")){
            bool anyAvailable = false;
            for(const ScriptInfo& script : scripts){
                if(!script.worldKnown || script.world != object->world ||
                   !script.hasSourceFile){
                    continue;
                }
                const bool alreadyAttached = std::any_of(
                    object->behaviors.begin(),
                    object->behaviors.end(),
                    [&script](const std::string& behavior){
                        return behaviorMatchesScript(behavior, script);
                    }
                );
                if(alreadyAttached){
                    continue;
                }
                anyAvailable = true;
                if(ImGui::MenuItem(script.relativePath.c_str())){
                    object->behaviors.push_back(script.relativePath);
                    structureChanged = true;
                    ImGui::CloseCurrentPopup();
                    break;
                }
            }
            if(!anyAvailable){
                ImGui::TextDisabled("No compatible scripts available.");
            }
            ImGui::EndPopup();
        }

        if(moveBehaviorIndex >= 0 && moveBehaviorIndex <
           static_cast<int>(object->behaviors.size())){
            const int targetIndex =
                moveBehaviorIndex + moveBehaviorDirection;
            if(targetIndex >= 0 &&
               targetIndex < static_cast<int>(object->behaviors.size())){
                std::swap(
                    object->behaviors[
                        static_cast<std::size_t>(moveBehaviorIndex)
                    ],
                    object->behaviors[
                        static_cast<std::size_t>(targetIndex)
                    ]
                );
                structureChanged = true;
            }
        }
        if(removeBehaviorIndex >= 0 &&
           removeBehaviorIndex <
               static_cast<int>(object->behaviors.size())){
            object->behaviors.erase(
                object->behaviors.begin() + removeBehaviorIndex
            );
            structureChanged = true;
        }
        ImGui::Unindent();
    }

    if(structureChanged){
        markStructureModified();
    }
    if(changed){
        markObjectModified(object->id);
    }

    ImGui::End();
}

} // namespace editor
