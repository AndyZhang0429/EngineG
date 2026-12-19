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
    ImGui::Begin(
        uiTitle("engineg.panel.inspector.title").c_str(),
        nullptr,
        ImGuiWindowFlags_NoCollapse
    );

    ObjectData* object = selectedObject();
    if(object == nullptr){
        ImGui::TextDisabled(
            "%s",
            Strings::getString("engineg.inspector.no_selection").c_str()
        );
        ImGui::End();
        return;
    }

    ImGui::Text(
        Strings::getString("engineg.inspector.id_world").c_str(),
        object->id,
        worldName(object->world)
    );
    ImGui::TextWrapped(
        Strings::getString("engineg.inspector.class").c_str(),
        object->className.c_str()
    );

    bool changed = false;
    bool structureChanged = false;
    std::string removeProperty;

    if(ImGui::CollapsingHeader(
           Strings::getString("engineg.inspector.transform.title").c_str(),
           ImGuiTreeNodeFlags_DefaultOpen
       )){
        ImGui::Indent();
        if(object->transform.has_value()){
            TransformData& transform = *object->transform;
            changed |= ImGui::DragScalarN(
                Strings::getString(
                    "engineg.inspector.transform.translate"
                ).c_str(),
                ImGuiDataType_Double,
                transform.translate.data(),
                3,
                0.01f,
                nullptr,
                nullptr,
                "%.3f"
            );
            changed |= ImGui::DragScalarN(
                Strings::getString(
                    "engineg.inspector.transform.rotate"
                ).c_str(),
                ImGuiDataType_Double,
                transform.rotate.data(),
                4,
                0.01f,
                nullptr,
                nullptr,
                "%.3f"
            );
            changed |= ImGui::DragScalarN(
                Strings::getString(
                    "engineg.inspector.transform.scale"
                ).c_str(),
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
                Strings::getString(
                    "engineg.inspector.transform.position"
                ).c_str(),
                ImGuiDataType_Double,
                transform.position.data(),
                3,
                0.01f,
                nullptr,
                nullptr,
                "%.3f"
            );
            changed |= ImGui::DragScalar(
                Strings::getString(
                    "engineg.inspector.transform.width"
                ).c_str(),
                ImGuiDataType_Double,
                &transform.width,
                0.01f,
                nullptr,
                nullptr,
                "%.3f"
            );
            changed |= ImGui::DragScalar(
                Strings::getString(
                    "engineg.inspector.transform.height"
                ).c_str(),
                ImGuiDataType_Double,
                &transform.height,
                0.01f,
                nullptr,
                nullptr,
                "%.3f"
            );
        }
        if(!object->transform.has_value() && !object->transform2D.has_value()){
            ImGui::TextDisabled(
                "%s",
                Strings::getString(
                    "engineg.inspector.transform.missing"
                ).c_str()
            );
        }
        ImGui::TextDisabled(
            "%s",
            Strings::getString(
                "engineg.inspector.transform.built_in"
            ).c_str()
        );
        ImGui::Unindent();
    }

    if(object->props.mesh.has_value()){
        ImGui::PushID("mesh");
        if(ImGui::CollapsingHeader(
               Strings::getString("engineg.property.mesh").c_str(),
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            MeshPropData& mesh = *object->props.mesh;
            char source[1024];
            std::snprintf(source, sizeof(source), "%s", mesh.source.c_str());
            if(ImGui::InputText(
                   Strings::getString("engineg.inspector.mesh.source").c_str(),
                   source,
                   sizeof(source)
               )){
                mesh.source = source;
                changed = true;
            }
            std::string dropped;
            if(acceptFilePathDrop("Assets/Models/", dropped)){
                mesh.source = dropped;
                changed = true;
            }
            changed |= ImGui::DragScalarN(
                Strings::getString("engineg.common.color").c_str(),
                ImGuiDataType_Double,
                mesh.color.data(),
                3,
                0.01f,
                nullptr,
                nullptr,
                "%.3f"
            );
            if(ImGui::Button(
                   Strings::getString(
                       "engineg.inspector.mesh.remove"
                   ).c_str()
               )){
                removeProperty = "mesh";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.shader.has_value()){
        ImGui::PushID("shader");
        if(ImGui::CollapsingHeader(
               Strings::getString("engineg.property.shader").c_str(),
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            ShaderPropData& shader = *object->props.shader;
            char config[512];
            std::snprintf(config, sizeof(config), "%s", shader.config.c_str());
            if(ImGui::InputText(
                   Strings::getString(
                       "engineg.inspector.shader.config"
                   ).c_str(),
                   config,
                   sizeof(config)
               )){
                shader.config = config;
                changed = true;
            }
            std::string dropped;
            if(acceptFilePathDrop("Assets/Shaders/", dropped)){
                shader.config = dropped;
                changed = true;
            }
            if(ImGui::Button(
                   Strings::getString(
                       "engineg.inspector.shader.remove"
                   ).c_str()
               )){
                removeProperty = "shader";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.camera.has_value()){
        ImGui::PushID("camera");
        if(ImGui::CollapsingHeader(
               Strings::getString("engineg.property.camera").c_str(),
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            CameraPropData& camera = *object->props.camera;
            changed |= ImGui::DragScalar(
                Strings::getString("engineg.inspector.camera.fov").c_str(),
                ImGuiDataType_Double,
                &camera.fov,
                0.01f,
                nullptr, nullptr, "%.4f"
            );
            changed |= ImGui::DragScalar(
                Strings::getString("engineg.inspector.camera.near").c_str(),
                ImGuiDataType_Double,
                &camera.nearPlane,
                0.01f,
                nullptr, nullptr, "%.4f"
            );
            changed |= ImGui::DragScalar(
                Strings::getString("engineg.inspector.camera.far").c_str(),
                ImGuiDataType_Double,
                &camera.farPlane,
                1.0f,
                nullptr, nullptr, "%.4f"
            );
            changed |= ImGui::Checkbox(
                Strings::getString(
                    "engineg.inspector.camera.ray_tracing"
                ).c_str(),
                &camera.rayTracing
            );
            changed |= ImGui::DragInt(
                Strings::getString(
                    "engineg.inspector.camera.supersampling"
                ).c_str(),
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
                   Strings::getString(
                       "engineg.inspector.camera.rt_shader"
                   ).c_str(),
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
                "%s",
                Strings::getString(
                    "engineg.inspector.camera.rt_shader_hint"
                ).c_str()
            );

            ImGui::Separator();
            ImGui::SeparatorText(
                Strings::getString("engineg.inspector.camera.skybox").c_str()
            );
            const std::string skyboxModeLabels[] = {
                Strings::getString(
                    "engineg.inspector.camera.skybox_mode.solid"
                ),
                Strings::getString(
                    "engineg.inspector.camera.skybox_mode.cubemap"
                ),
                Strings::getString(
                    "engineg.inspector.camera.skybox_mode.shader"
                )
            };
            const int skyboxModeIndex =
                static_cast<int>(camera.skyboxMode);
            if(ImGui::BeginCombo(
                   Strings::getString(
                       "engineg.inspector.camera.skybox"
                   ).c_str(),
                   skyboxModeLabels[std::clamp(
                       skyboxModeIndex,
                       0,
                       2
                   )].c_str()
               )){
                for(int mode = 0; mode < 3; ++mode){
                    const bool selected = mode == skyboxModeIndex;
                    if(ImGui::Selectable(
                           skyboxModeLabels[mode].c_str(),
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
                   Strings::getString(
                       "engineg.inspector.camera.clear_color"
                   ).c_str(),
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
                if(ImGui::InputText(
                       Strings::getString(
                           "engineg.inspector.camera.skybox_json"
                       ).c_str(),
                       skybox,
                       sizeof(skybox)
                   )){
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
                    "%s",
                    Strings::getString(
                        "engineg.inspector.camera.skybox_json_hint"
                    ).c_str()
                );
            }

            if(camera.skyboxMode == SkyboxMode::Shader){
                int skyboxTime = static_cast<int>(camera.skyboxTime);
                if(ImGui::InputInt(
                       Strings::getString(
                           "engineg.inspector.camera.skybox_time"
                       ).c_str(),
                       &skyboxTime
                   )){
                    camera.skyboxTime =
                        static_cast<std::int32_t>(skyboxTime);
                    changed = true;
                }
                int skyboxVariant = static_cast<int>(camera.skyboxVariant);
                if(ImGui::InputInt(
                       Strings::getString(
                           "engineg.inspector.camera.skybox_variant"
                       ).c_str(),
                       &skyboxVariant
                   )){
                    camera.skyboxVariant =
                        static_cast<std::int32_t>(skyboxVariant);
                    changed = true;
                }
                ImGui::TextDisabled(
                    "%s",
                    Strings::getString(
                        "engineg.inspector.camera.skybox_params_hint"
                    ).c_str()
                );
            }

            if(!object->props.graphicPipeInput.has_value()){
                ImGui::TextDisabled(
                    "%s",
                    Strings::getString(
                        "engineg.inspector.camera.missing_pipe_input"
                    ).c_str()
                );
                if(ImGui::Button(
                       Strings::getString(
                           "engineg.inspector.camera.add_pipe_input"
                       ).c_str()
                   )){
                    object->props.graphicPipeInput =
                        GraphicPipeInputPropData{};
                    structureChanged = true;
                }
            }
            if(ImGui::Button(
                   Strings::getString(
                       "engineg.inspector.camera.remove"
                   ).c_str()
               )){
                removeProperty = "camera";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.light.has_value()){
        ImGui::PushID("light");
        if(ImGui::CollapsingHeader(
               Strings::getString("engineg.property.light").c_str(),
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            LightPropData& light = *object->props.light;
            const char* const typeValues[] = {"directional", "point"};
            const std::string directionalLabel = Strings::getString(
                "engineg.inspector.light.type.directional"
            );
            const std::string pointLabel = Strings::getString(
                "engineg.inspector.light.type.point"
            );
            const char* const typeLabels[] = {
                directionalLabel.c_str(),
                pointLabel.c_str()
            };
            int typeIndex = light.type == "point" ? 1 : 0;
            if(ImGui::Combo(
                   Strings::getString(
                       "engineg.inspector.light.type"
                   ).c_str(),
                   &typeIndex,
                   typeLabels,
                   2
               )){
                light.type = typeValues[typeIndex];
                changed = true;
            }
            changed |= ImGui::DragScalarN(
                Strings::getString("engineg.common.color").c_str(),
                ImGuiDataType_Double,
                light.color.data(),
                3,
                0.01f,
                nullptr,
                nullptr,
                "%.3f"
            );
            changed |= ImGui::DragScalar(
                Strings::getString(
                    "engineg.inspector.light.intensity"
                ).c_str(),
                ImGuiDataType_Double,
                &light.intensity,
                0.05f,
                nullptr,
                nullptr,
                "%.3f"
            );
            changed |= ImGui::DragScalar(
                Strings::getString("engineg.inspector.light.range").c_str(),
                ImGuiDataType_Double,
                &light.range,
                0.1f,
                nullptr, nullptr, "%.3f"
            );
            if(ImGui::Button(
                   Strings::getString(
                       "engineg.inspector.light.remove"
                   ).c_str()
               )){
                removeProperty = "light";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.graphicPipeInput.has_value()){
        ImGui::PushID("graphicPipeInput");
        if(ImGui::CollapsingHeader(
               Strings::getString(
                   "engineg.property.graphic_pipe_input"
               ).c_str(),
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            GraphicPipeInputPropData& input = *object->props.graphicPipeInput;
            changed |= ImGui::DragInt(
                Strings::getString("engineg.common.pipe").c_str(),
                &input.pipe,
                0.1f,
                0,
                999999
            );
            if(ImGui::Button(
                   Strings::getString(
                       "engineg.inspector.graphic_pipe_input.remove"
                   ).c_str()
               )){
                removeProperty = "graphicPipeInput";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.animator.has_value()){
        ImGui::PushID("animator");
        if(ImGui::CollapsingHeader(
               Strings::getString("engineg.property.animator").c_str(),
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            AnimatorPropData& animator = *object->props.animator;
            char clip[256];
            std::snprintf(clip, sizeof(clip), "%s", animator.clip.c_str());
            if(ImGui::InputText(
                   Strings::getString(
                       "engineg.inspector.animator.clip"
                   ).c_str(),
                   clip,
                   sizeof(clip)
               )){
                animator.clip = clip;
                changed = true;
            }
            changed |= ImGui::DragFloat(
                Strings::getString(
                    "engineg.inspector.animator.speed"
                ).c_str(),
                &animator.speed,
                0.01f
            );
            changed |= ImGui::Checkbox(
                Strings::getString(
                    "engineg.inspector.animator.loop"
                ).c_str(),
                &animator.loop
            );
            changed |= ImGui::Checkbox(
                Strings::getString(
                    "engineg.inspector.animator.autoplay"
                ).c_str(),
                &animator.autoplay
            );
            if(ImGui::Button(
                   Strings::getString(
                       "engineg.inspector.animator.remove"
                   ).c_str()
               )){
                removeProperty = "animator";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.rect.has_value()){
        ImGui::PushID("rect");
        if(ImGui::CollapsingHeader(
               Strings::getString("engineg.property.rect").c_str(),
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            Rect2DPropData& rect = *object->props.rect;
            changed |= ImGui::DragScalarN(
                Strings::getString("engineg.common.color").c_str(),
                ImGuiDataType_Double,
                rect.color.data(),
                4,
                0.01f,
                nullptr,
                nullptr,
                "%.3f"
            );
            if(ImGui::Button(
                   Strings::getString(
                       "engineg.inspector.rect.remove"
                   ).c_str()
               )){
                removeProperty = "rect";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.canvas.has_value()){
        ImGui::PushID("canvas");
        if(ImGui::CollapsingHeader(
               Strings::getString("engineg.property.canvas").c_str(),
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            CanvasPropData& canvas = *object->props.canvas;
            changed |= ImGui::DragInt(
                Strings::getString("engineg.common.pipe").c_str(),
                &canvas.pipe,
                0.1f,
                0,
                999999
            );
            if(ImGui::Button(
                   Strings::getString(
                       "engineg.inspector.canvas.remove"
                   ).c_str()
               )){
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

    if(ImGui::Button(
           Strings::getString(
               "engineg.inspector.add_property"
           ).c_str()
       )){
        ImGui::OpenPopup("##InventoryAddProperty");
    }
    ImGui::SameLine();
    ImGui::TextDisabled(
        "%s",
        Strings::getString("engineg.inspector.remove_hint").c_str()
    );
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
                addEntry(
                    Strings::getString("engineg.property.mesh").c_str(),
                    [&](){
                    object->props.mesh = MeshPropData{};
                    }
                );
            }
            if(!object->props.shader.has_value()){
                addEntry(
                    Strings::getString("engineg.property.shader").c_str(),
                    [&](){
                    object->props.shader = ShaderPropData{"mesh.json"};
                    }
                );
            }
            if(!object->props.camera.has_value()){
                addEntry(
                    Strings::getString("engineg.property.camera").c_str(),
                    [&](){
                    object->props.camera = CameraPropData{};
                    if(!object->props.graphicPipeInput.has_value()){
                        object->props.graphicPipeInput =
                            GraphicPipeInputPropData{};
                    }
                    }
                );
            }
            if(!object->props.light.has_value()){
                addEntry(
                    Strings::getString("engineg.property.light").c_str(),
                    [&](){
                    object->props.light = LightPropData{};
                    }
                );
            }
            if(!object->props.graphicPipeInput.has_value()){
                addEntry(
                    Strings::getString(
                        "engineg.property.graphic_pipe_input"
                    ).c_str(),
                    [&](){
                    object->props.graphicPipeInput =
                        GraphicPipeInputPropData{};
                    }
                );
            }
            if(!object->props.animator.has_value()){
                addEntry(
                    Strings::getString("engineg.property.animator").c_str(),
                    [&](){
                    object->props.animator = AnimatorPropData{};
                    }
                );
            }
        }else{
            if(!object->props.rect.has_value()){
                addEntry(
                    Strings::getString("engineg.property.rect").c_str(),
                    [&](){
                    object->props.rect = Rect2DPropData{};
                    }
                );
            }
            if(!object->props.canvas.has_value()){
                addEntry(
                    Strings::getString("engineg.property.canvas").c_str(),
                    [&](){
                    object->props.canvas = CanvasPropData{};
                    }
                );
            }
        }
        if(!anyAvailable){
            ImGui::TextDisabled(
                "%s",
                Strings::getString(
                    "engineg.inspector.all_properties_present"
                ).c_str()
            );
        }
        ImGui::EndPopup();
    }

    const std::vector<ScriptInfo> scripts =
        collectProjectScripts(session_.root());

    const bool behaviorsOpen = ImGui::CollapsingHeader(
        Strings::getString("engineg.inspector.behaviors.title").c_str(),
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
            setStatus(Strings::getString(
                "engineg.inspector.status.drop_script"
            ));
        }else if(!matchedScript->worldKnown ||
                 matchedScript->world != object->world){
            setStatus(Strings::format(
                "engineg.inspector.status.different_world",
                matchedScript->className
            ));
        }else if(!matchedScript->hasSourceFile){
            setStatus(Strings::format(
                "engineg.inspector.status.missing_cpp",
                matchedScript->className
            ));
        }else{
            const bool alreadyAttached = std::any_of(
                object->behaviors.begin(),
                object->behaviors.end(),
                [matchedScript](const std::string& behavior){
                    return behaviorMatchesScript(behavior, *matchedScript);
                }
            );
            if(alreadyAttached){
                setStatus(Strings::getString(
                    "engineg.inspector.status.already_attached"
                ));
            }else{
                object->behaviors.push_back(matchedScript->relativePath);
                structureChanged = true;
                setStatus(Strings::format(
                    "engineg.status.attached",
                    matchedScript->className
                ));
            }
        }
    }

    if(behaviorsOpen){
        ImGui::Indent();
        int removeBehaviorIndex = -1;
        int moveBehaviorIndex = -1;
        int moveBehaviorDirection = 0;

        if(object->behaviors.empty()){
            ImGui::TextDisabled(
                "%s",
                Strings::getString(
                    "engineg.inspector.behaviors.empty"
                ).c_str()
            );
        }else{
            for(std::size_t index = 0; index < object->behaviors.size(); ++index){
                ImGui::PushID(static_cast<int>(index));
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(object->behaviors[index].c_str());
                ImGui::SameLine();
                if(ImGui::SmallButton(
                       Strings::getString(
                           "engineg.inspector.behaviors.up"
                       ).c_str()
                   ) && index > 0){
                    moveBehaviorIndex = static_cast<int>(index);
                    moveBehaviorDirection = -1;
                }
                ImGui::SameLine();
                if(ImGui::SmallButton(
                       Strings::getString(
                           "engineg.inspector.behaviors.down"
                       ).c_str()
                   ) &&
                   index + 1 < object->behaviors.size()){
                    moveBehaviorIndex = static_cast<int>(index);
                    moveBehaviorDirection = 1;
                }
                ImGui::SameLine();
                if(ImGui::SmallButton(
                       Strings::getString(
                           "engineg.inspector.behaviors.remove"
                       ).c_str()
                   )){
                    removeBehaviorIndex = static_cast<int>(index);
                }
                ImGui::PopID();
            }
        }

        if(ImGui::Button(
               Strings::getString(
                   "engineg.inspector.behaviors.attach"
               ).c_str()
           )){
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
                ImGui::TextDisabled(
                    "%s",
                    Strings::getString(
                        "engineg.inspector.behaviors.no_compatible"
                    ).c_str()
                );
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
