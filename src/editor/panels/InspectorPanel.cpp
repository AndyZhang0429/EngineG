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

    if(ImGui::CollapsingHeader(
           Strings::getString("engineg.inspector.hidden").c_str(),
           ImGuiTreeNodeFlags_DefaultOpen
        )){
        ImGui::Indent();
        ImGui::PushID("hidden-value");
        changed |= ImGui::Checkbox(
            Strings::getString("engineg.inspector.hidden").c_str(),
            &object->hidden
        );
        ImGui::PopID();
        ImGui::TextDisabled(
            "%s",
            Strings::getString("engineg.inspector.hidden.built_in").c_str()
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

    const auto drawParticleFields = [&](
        auto& particles,
        int gravityCount,
        int shapeSizeCount,
        bool twoDimensional,
        const char* removeLabel,
        const char* removeKey
    ){
        char texture[1024];
        std::snprintf(texture, sizeof(texture), "%s", particles.texture.c_str());
        if(ImGui::InputText(
               Strings::getString("engineg.inspector.particles.texture").c_str(),
               texture,
               sizeof(texture)
           )){
            particles.texture = texture;
            changed = true;
        }
        changed |= ImGui::DragInt(
            Strings::getString("engineg.inspector.particles.max_particles").c_str(),
            &particles.maxParticles,
            1.0f,
            1,
            16384
        );
        changed |= ImGui::DragScalar(
            Strings::getString("engineg.inspector.particles.duration").c_str(),
            ImGuiDataType_Double,
            &particles.duration,
            0.01f,
            nullptr,
            nullptr,
            "%.3f"
        );
        changed |= ImGui::Checkbox(
            Strings::getString("engineg.inspector.particles.loop").c_str(),
            &particles.loop
        );
        changed |= ImGui::Checkbox(
            Strings::getString("engineg.inspector.particles.autoplay").c_str(),
            &particles.autoplay
        );
        changed |= ImGui::DragScalar(
            Strings::getString("engineg.inspector.particles.emission_rate").c_str(),
            ImGuiDataType_Double,
            &particles.emissionRate,
            0.1f,
            nullptr,
            nullptr,
            "%.3f"
        );
        changed |= ImGui::DragInt(
            Strings::getString("engineg.inspector.particles.burst_count").c_str(),
            &particles.burstCount,
            1.0f,
            0,
            16384
        );
        changed |= ImGui::DragScalarN(
            Strings::getString("engineg.inspector.particles.lifetime").c_str(),
            ImGuiDataType_Double,
            particles.lifetime.data(),
            2,
            0.01f,
            nullptr,
            nullptr,
            "%.3f"
        );
        changed |= ImGui::DragScalarN(
            Strings::getString("engineg.inspector.particles.start_speed").c_str(),
            ImGuiDataType_Double,
            particles.startSpeed.data(),
            2,
            0.01f,
            nullptr,
            nullptr,
            "%.3f"
        );
        changed |= ImGui::DragScalarN(
            Strings::getString("engineg.inspector.particles.start_size").c_str(),
            ImGuiDataType_Double,
            particles.startSize.data(),
            2,
            0.005f,
            nullptr,
            nullptr,
            "%.4f"
        );
        changed |= ImGui::DragScalarN(
            Strings::getString("engineg.inspector.particles.start_color").c_str(),
            ImGuiDataType_Double,
            particles.startColor.data(),
            4,
            0.01f,
            nullptr,
            nullptr,
            "%.3f"
        );
        changed |= ImGui::DragScalarN(
            Strings::getString("engineg.inspector.particles.end_color").c_str(),
            ImGuiDataType_Double,
            particles.endColor.data(),
            4,
            0.01f,
            nullptr,
            nullptr,
            "%.3f"
        );
        changed |= ImGui::DragScalarN(
            Strings::getString("engineg.inspector.particles.gravity").c_str(),
            ImGuiDataType_Double,
            particles.gravity.data(),
            gravityCount,
            0.05f,
            nullptr,
            nullptr,
            "%.3f"
        );
        int shapeIndex = 0;
        if(twoDimensional){
            shapeIndex = particles.shape == "circle" ? 1
                : (particles.shape == "rect" ? 2 : 0);
        }else{
            shapeIndex = particles.shape == "sphere" ? 1
                : (particles.shape == "box" ? 2 : 0);
        }
        const char* shapeItems =
            twoDimensional ? "point\0circle\0rect\0" : "point\0sphere\0box\0";
        if(ImGui::Combo(
               Strings::getString("engineg.inspector.particles.shape").c_str(),
               &shapeIndex,
               shapeItems
           )){
            changed = true;
            if(twoDimensional){
                particles.shape = shapeIndex == 1 ? "circle"
                    : (shapeIndex == 2 ? "rect" : "point");
            }else{
                particles.shape = shapeIndex == 1 ? "sphere"
                    : (shapeIndex == 2 ? "box" : "point");
            }
        }
        changed |= ImGui::DragScalarN(
            Strings::getString("engineg.inspector.particles.shape_size").c_str(),
            ImGuiDataType_Double,
            particles.shapeSize.data(),
            shapeSizeCount,
            0.01f,
            nullptr,
            nullptr,
            "%.3f"
        );
        changed |= ImGui::Checkbox(
            Strings::getString("engineg.inspector.particles.simulate_world").c_str(),
            &particles.simulateInWorldSpace
        );
        int blendIndex = particles.blendMode == "additive" ? 1 : 0;
        if(ImGui::Combo(
               Strings::getString("engineg.inspector.particles.blend_mode").c_str(),
               &blendIndex,
               "alpha\0additive\0"
           )){
            changed = true;
            particles.blendMode = blendIndex == 1 ? "additive" : "alpha";
        }
        changed |= ImGui::DragInt(
            Strings::getString("engineg.inspector.particles.seed").c_str(),
            &particles.seed
        );
        if(ImGui::Button(removeLabel)){
            removeProperty = removeKey;
        }
    };

    const auto drawTextFields = [&](auto& value, bool* billboard){
        char textBuffer[2048];
        std::snprintf(textBuffer, sizeof(textBuffer), "%s", value.text.c_str());
        if(ImGui::InputTextMultiline(
               Strings::getString("engineg.inspector.text.content").c_str(),
               textBuffer,
               sizeof(textBuffer),
               ImVec2(-1.0f, ImGui::GetTextLineHeight() * 4.0f)
           )){
            value.text = textBuffer;
            changed = true;
        }
        char fontBuffer[1024];
        std::snprintf(fontBuffer, sizeof(fontBuffer), "%s", value.font.c_str());
        if(ImGui::InputText(
               Strings::getString("engineg.inspector.text.font").c_str(),
               fontBuffer,
               sizeof(fontBuffer)
           )){
            value.font = fontBuffer;
            changed = true;
        }
        std::string droppedFont;
        if(acceptFilePathDrop("Assets/Fonts/", droppedFont)){
            const std::string extension = lowerAscii(
                std::filesystem::u8path(droppedFont).extension().u8string()
            );
            if(extension == ".ttf" || extension == ".otf"){
                value.font = "Assets/Fonts/" + droppedFont;
                changed = true;
            }
        }
        changed |= ImGui::DragScalar(
            Strings::getString("engineg.inspector.text.font_size_pt").c_str(),
            ImGuiDataType_Double,
            &value.fontSize,
            0.5f,
            nullptr,
            nullptr,
            "%.3f"
        );
        changed |= ImGui::DragScalarN(
            Strings::getString("engineg.common.color").c_str(),
            ImGuiDataType_Double,
            value.color.data(),
            4,
            0.01f,
            nullptr,
            nullptr,
            "%.3f"
        );
        int hAlignIndex = value.hAlign == "center" ? 1
            : (value.hAlign == "right" ? 2 : 0);
        if(ImGui::Combo(
               Strings::getString("engineg.inspector.text.h_align").c_str(),
               &hAlignIndex,
               "left\0center\0right\0"
           )){
            value.hAlign = hAlignIndex == 1 ? "center"
                : (hAlignIndex == 2 ? "right" : "left");
            changed = true;
        }
        int vAlignIndex = value.vAlign == "middle" ? 1
            : (value.vAlign == "bottom" ? 2 : 0);
        if(ImGui::Combo(
               Strings::getString("engineg.inspector.text.v_align").c_str(),
               &vAlignIndex,
               "top\0middle\0bottom\0"
           )){
            value.vAlign = vAlignIndex == 1 ? "middle"
                : (vAlignIndex == 2 ? "bottom" : "top");
            changed = true;
        }
        changed |= ImGui::DragScalar(
            Strings::getString("engineg.inspector.text.line_spacing").c_str(),
            ImGuiDataType_Double,
            &value.lineSpacing,
            0.01f,
            nullptr,
            nullptr,
            "%.3f"
        );
        changed |= ImGui::DragScalar(
            Strings::getString("engineg.inspector.text.max_width").c_str(),
            ImGuiDataType_Double,
            &value.maxWidth,
            0.01f,
            nullptr,
            nullptr,
            "%.3f"
        );
        if(billboard != nullptr){
            changed |= ImGui::Checkbox(
                Strings::getString("engineg.inspector.text.billboard").c_str(),
                billboard
            );
        }
    };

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

    if(object->props.text.has_value()){
        ImGui::PushID("text");
        if(ImGui::CollapsingHeader(
               Strings::getString("engineg.property.text").c_str(),
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            drawTextFields(*object->props.text, nullptr);
            if(ImGui::Button(
                   Strings::getString("engineg.inspector.text.remove").c_str()
               )){
                removeProperty = "text";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.text3D.has_value()){
        ImGui::PushID("text3D");
        if(ImGui::CollapsingHeader(
               Strings::getString("engineg.property.text3d").c_str(),
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            drawTextFields(*object->props.text3D, &object->props.text3D->billboard);
            if(ImGui::Button(
                   Strings::getString("engineg.inspector.text.remove").c_str()
               )){
                removeProperty = "text3D";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.sprite.has_value()){
        ImGui::PushID("sprite");
        if(ImGui::CollapsingHeader(
               Strings::getString("engineg.property.sprite").c_str(),
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            SpritePropData& sprite = *object->props.sprite;
            char source[1024];
            std::snprintf(source, sizeof(source), "%s", sprite.source.c_str());
            if(ImGui::InputText(
                   Strings::getString("engineg.inspector.sprite.source").c_str(),
                   source,
                   sizeof(source)
               )){
                sprite.source = source;
                changed = true;
            }
            changed |= ImGui::DragScalarN(
                Strings::getString("engineg.common.color").c_str(),
                ImGuiDataType_Double,
                sprite.color.data(),
                4,
                0.01f,
                nullptr,
                nullptr,
                "%.3f"
            );
            changed |= ImGui::DragScalarN(
                Strings::getString("engineg.inspector.sprite.uv").c_str(),
                ImGuiDataType_Double,
                sprite.uv.data(),
                4,
                0.005f,
                nullptr,
                nullptr,
                "%.3f"
            );
            int filterIndex = sprite.filter == "nearest" ? 1 : 0;
            if(ImGui::Combo(
                   Strings::getString("engineg.inspector.sprite.filter").c_str(),
                   &filterIndex,
                   "linear\0nearest\0"
               )){
                sprite.filter = filterIndex == 1 ? "nearest" : "linear";
                changed = true;
            }
            changed |= ImGui::Checkbox(
                Strings::getString("engineg.inspector.sprite.flip_x").c_str(),
                &sprite.flipX
            );
            changed |= ImGui::Checkbox(
                Strings::getString("engineg.inspector.sprite.flip_y").c_str(),
                &sprite.flipY
            );
            if(ImGui::Button(
                   Strings::getString("engineg.inspector.sprite.remove").c_str()
               )){
                removeProperty = "sprite";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.svg.has_value()){
        ImGui::PushID("svg");
        if(ImGui::CollapsingHeader(
               Strings::getString("engineg.property.svg").c_str(),
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            SvgPropData& svg = *object->props.svg;
            char source[1024];
            std::snprintf(source, sizeof(source), "%s", svg.source.c_str());
            if(ImGui::InputText(
                   Strings::getString("engineg.inspector.svg.source").c_str(),
                   source,
                   sizeof(source)
               )){
                svg.source = source;
                changed = true;
            }
            changed |= ImGui::DragScalarN(
                Strings::getString("engineg.common.color").c_str(),
                ImGuiDataType_Double,
                svg.color.data(),
                4,
                0.01f,
                nullptr,
                nullptr,
                "%.3f"
            );
            if(ImGui::Button(
                   Strings::getString("engineg.inspector.svg.remove").c_str()
               )){
                removeProperty = "svg";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.video.has_value()){
        ImGui::PushID("video");
        if(ImGui::CollapsingHeader(
               Strings::getString("engineg.property.video").c_str(),
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            VideoPropData& video = *object->props.video;
            char source[1024];
            std::snprintf(source, sizeof(source), "%s", video.source.c_str());
            if(ImGui::InputText(
                   Strings::getString("engineg.inspector.video.source").c_str(),
                   source,
                   sizeof(source)
               )){
                video.source = source;
                changed = true;
            }
            changed |= ImGui::Checkbox(
                Strings::getString("engineg.inspector.video.loop").c_str(),
                &video.loop
            );
            changed |= ImGui::Checkbox(
                Strings::getString("engineg.inspector.video.autoplay").c_str(),
                &video.autoplay
            );
            changed |= ImGui::DragScalar(
                Strings::getString("engineg.inspector.video.speed").c_str(),
                ImGuiDataType_Double,
                &video.speed,
                0.01f,
                nullptr,
                nullptr,
                "%.3f"
            );
            changed |= ImGui::DragScalar(
                Strings::getString("engineg.inspector.video.opacity").c_str(),
                ImGuiDataType_Double,
                &video.opacity,
                0.01f,
                nullptr,
                nullptr,
                "%.3f"
            );
            int fitIndex = video.fit == "stretch" ? 0 : (video.fit == "cover" ? 2 : 1);
            if(ImGui::Combo(
                   Strings::getString("engineg.inspector.video.fit").c_str(),
                   &fitIndex,
                   "stretch\0contain\0cover\0"
               )){
                video.fit = fitIndex == 0 ? "stretch" : (fitIndex == 2 ? "cover" : "contain");
                changed = true;
            }
            ImGui::TextDisabled(
                "%s",
                Strings::getString("engineg.inspector.video.no_audio").c_str()
            );
            if(ImGui::Button(
                   Strings::getString("engineg.inspector.video.remove").c_str()
               )){
                removeProperty = "video";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.particleSystem.has_value()){
        ImGui::PushID("particleSystem");
        if(ImGui::CollapsingHeader(
               Strings::getString("engineg.property.particle_system").c_str(),
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            drawParticleFields(
                *object->props.particleSystem,
                3,
                3,
                false,
                Strings::getString("engineg.inspector.particles.remove").c_str(),
                "particleSystem"
            );
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.particleSystem2D.has_value()){
        ImGui::PushID("particleSystem2D");
        if(ImGui::CollapsingHeader(
               Strings::getString("engineg.property.particle_system_2d").c_str(),
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            drawParticleFields(
                *object->props.particleSystem2D,
                2,
                2,
                true,
                Strings::getString("engineg.inspector.particles.remove").c_str(),
                "particleSystem2D"
            );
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

    if(object->props.audioEmitter.has_value()){
        ImGui::PushID("audioEmitter");
        if(ImGui::CollapsingHeader(
               Strings::getString("engineg.property.audio_emitter").c_str(),
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            AudioEmitterPropData& emitter = *object->props.audioEmitter;
            char clip[256];
            std::snprintf(clip, sizeof(clip), "%s", emitter.clip.c_str());
            if(ImGui::InputText(
                   Strings::getString("engineg.inspector.audio.clip").c_str(),
                   clip,
                   sizeof(clip)
               )){
                emitter.clip = clip;
                changed = true;
            }
            std::string droppedClip;
            if(acceptAudioClipDrop(droppedClip)){
                emitter.clip = droppedClip;
                changed = true;
            }
            changed |= ImGui::Checkbox(
                Strings::getString("engineg.inspector.audio.autoplay").c_str(),
                &emitter.autoplay
            );
            changed |= ImGui::Checkbox(
                Strings::getString("engineg.inspector.audio.loop").c_str(),
                &emitter.loop
            );
            changed |= ImGui::DragFloat(
                Strings::getString("engineg.inspector.audio.volume").c_str(),
                &emitter.volume, 0.01f, 0.0f, 16.0f
            );
            changed |= ImGui::DragFloat(
                Strings::getString("engineg.inspector.audio.pitch").c_str(),
                &emitter.pitch, 0.01f, 0.01f, 16.0f
            );
            const std::string attenuationInverse =
                Strings::getString("engineg.inspector.audio.attenuation.inverse");
            const std::string attenuationLinear =
                Strings::getString("engineg.inspector.audio.attenuation.linear");
            const std::string attenuationExponential =
                Strings::getString("engineg.inspector.audio.attenuation.exponential");
            const char* attenuationItems[] = {
                attenuationInverse.c_str(),
                attenuationLinear.c_str(),
                attenuationExponential.c_str()
            };
            int attenuationIndex = emitter.attenuationModel == "linear"
                ? 1 : (emitter.attenuationModel == "exponential" ? 2 : 0);
            if(ImGui::Combo(
                   Strings::getString("engineg.inspector.audio.attenuation").c_str(),
                   &attenuationIndex,
                   attenuationItems,
                   3
               )){
                emitter.attenuationModel = attenuationIndex == 1
                    ? "linear" : (attenuationIndex == 2 ? "exponential" : "inverse");
                changed = true;
            }
            changed |= ImGui::DragFloat(
                Strings::getString("engineg.inspector.audio.min_distance").c_str(),
                &emitter.minDistance, 0.05f, 0.001f, 100000.0f
            );
            changed |= ImGui::DragFloat(
                Strings::getString("engineg.inspector.audio.max_distance").c_str(),
                &emitter.maxDistance, 0.1f, 0.001f, 100000.0f
            );
            changed |= ImGui::DragFloat(
                Strings::getString("engineg.inspector.audio.rolloff").c_str(),
                &emitter.rolloff, 0.01f, 0.0f, 100.0f
            );
            changed |= ImGui::DragFloat(
                Strings::getString("engineg.inspector.audio.inner_angle").c_str(),
                &emitter.innerAngle, 0.5f, 0.0f, 360.0f
            );
            changed |= ImGui::DragFloat(
                Strings::getString("engineg.inspector.audio.outer_angle").c_str(),
                &emitter.outerAngle, 0.5f, 0.0f, 360.0f
            );
            changed |= ImGui::DragFloat(
                Strings::getString("engineg.inspector.audio.outer_gain").c_str(),
                &emitter.outerGain, 0.01f, 0.0f, 1.0f
            );
            changed |= ImGui::DragFloat(
                Strings::getString("engineg.inspector.audio.doppler").c_str(),
                &emitter.doppler, 0.01f, 0.0f, 2.0f
            );
            changed |= ImGui::Checkbox(
                Strings::getString("engineg.inspector.audio.occlusion").c_str(),
                &emitter.occlusion
            );
            changed |= ImGui::Checkbox(
                Strings::getString("engineg.inspector.audio.reflections").c_str(),
                &emitter.reflections
            );
            if(ImGui::Button(
                   Strings::getString("engineg.inspector.audio.emitter.remove").c_str()
               )){
                removeProperty = "audioEmitter";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.audioSource2D.has_value()){
        ImGui::PushID("audioSource2D");
        if(ImGui::CollapsingHeader(
               Strings::getString("engineg.property.audio_source_2d").c_str(),
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            AudioSource2DPropData& source = *object->props.audioSource2D;
            char clip[256];
            std::snprintf(clip, sizeof(clip), "%s", source.clip.c_str());
            if(ImGui::InputText(
                   Strings::getString("engineg.inspector.audio.clip").c_str(),
                   clip,
                   sizeof(clip)
               )){
                source.clip = clip;
                changed = true;
            }
            std::string droppedClip;
            if(acceptAudioClipDrop(droppedClip)){
                source.clip = droppedClip;
                changed = true;
            }
            changed |= ImGui::Checkbox(
                Strings::getString("engineg.inspector.audio.autoplay").c_str(),
                &source.autoplay
            );
            changed |= ImGui::Checkbox(
                Strings::getString("engineg.inspector.audio.loop").c_str(),
                &source.loop
            );
            changed |= ImGui::DragFloat(
                Strings::getString("engineg.inspector.audio.volume").c_str(),
                &source.volume, 0.01f, 0.0f, 16.0f
            );
            changed |= ImGui::DragFloat(
                Strings::getString("engineg.inspector.audio.pitch").c_str(),
                &source.pitch, 0.01f, 0.01f, 16.0f
            );
            changed |= ImGui::DragFloat(
                Strings::getString("engineg.inspector.audio.pan").c_str(),
                &source.pan, 0.01f, -1.0f, 1.0f
            );
            if(ImGui::Button(
                   Strings::getString("engineg.inspector.audio.source2d.remove").c_str()
               )){
                removeProperty = "audioSource2D";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.acoustic.has_value()){
        ImGui::PushID("acoustic");
        if(ImGui::CollapsingHeader(
               Strings::getString("engineg.property.acoustic").c_str(),
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            AcousticPropData& acoustic = *object->props.acoustic;
            changed |= ImGui::Checkbox(
                Strings::getString("engineg.inspector.audio.enabled").c_str(),
                &acoustic.enabled
            );
            const std::string geometryAuto =
                Strings::getString("engineg.inspector.audio.geometry.auto");
            const std::string geometryMesh =
                Strings::getString("engineg.inspector.audio.geometry.mesh");
            const std::string geometryBox =
                Strings::getString("engineg.inspector.audio.geometry.box");
            const char* geometryItems[] = {
                geometryAuto.c_str(),
                geometryMesh.c_str(),
                geometryBox.c_str()
            };
            int geometryIndex = acoustic.geometry == "mesh"
                ? 1 : (acoustic.geometry == "box" ? 2 : 0);
            if(ImGui::Combo(
                   Strings::getString("engineg.inspector.audio.geometry").c_str(),
                   &geometryIndex,
                   geometryItems,
                   3
               )){
                acoustic.geometry = geometryIndex == 1
                    ? "mesh" : (geometryIndex == 2 ? "box" : "auto");
                changed = true;
            }
            const double minimum = 0.0;
            const double maximum = 1.0;
            changed |= ImGui::DragScalarN(
                Strings::getString("engineg.inspector.audio.absorption").c_str(),
                ImGuiDataType_Double,
                acoustic.absorption.data(),
                3,
                0.005f,
                &minimum,
                &maximum,
                "%.3f"
            );
            changed |= ImGui::DragScalarN(
                Strings::getString("engineg.inspector.audio.transmission").c_str(),
                ImGuiDataType_Double,
                acoustic.transmission.data(),
                3,
                0.005f,
                &minimum,
                &maximum,
                "%.3f"
            );
            changed |= ImGui::DragScalar(
                Strings::getString("engineg.inspector.audio.scattering").c_str(),
                ImGuiDataType_Double,
                &acoustic.scattering,
                0.005f,
                &minimum,
                &maximum,
                "%.3f"
            );
            if(ImGui::Button(
                   Strings::getString("engineg.inspector.audio.acoustic.remove").c_str()
               )){
                removeProperty = "acoustic";
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    if(object->props.recorder.has_value()){
        ImGui::PushID("recorder");
        if(ImGui::CollapsingHeader(
               Strings::getString("engineg.property.recorder").c_str(),
               ImGuiTreeNodeFlags_DefaultOpen
           )){
            ImGui::Indent();
            ImGui::TextWrapped(
                "%s",
                Strings::getString("engineg.inspector.audio.recorder_hint").c_str()
            );
            if(ImGui::Button(
                   Strings::getString("engineg.inspector.audio.recorder.remove").c_str()
               )){
                removeProperty = "recorder";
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
        }else if(removeProperty == "text"){
            object->props.text.reset();
        }else if(removeProperty == "text3D"){
            object->props.text3D.reset();
        }else if(removeProperty == "sprite"){
            object->props.sprite.reset();
        }else if(removeProperty == "svg"){
            object->props.svg.reset();
        }else if(removeProperty == "video"){
            object->props.video.reset();
        }else if(removeProperty == "particleSystem"){
            object->props.particleSystem.reset();
        }else if(removeProperty == "particleSystem2D"){
            object->props.particleSystem2D.reset();
        }else if(removeProperty == "canvas"){
            object->props.canvas.reset();
        }else if(removeProperty == "audioEmitter"){
            object->props.audioEmitter.reset();
        }else if(removeProperty == "audioSource2D"){
            object->props.audioSource2D.reset();
        }else if(removeProperty == "acoustic"){
            object->props.acoustic.reset();
        }else if(removeProperty == "recorder"){
            object->props.recorder.reset();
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
            if(!object->props.particleSystem.has_value()){
                addEntry(
                    Strings::getString("engineg.property.particle_system").c_str(),
                    [&](){
                    object->props.particleSystem = ParticleSystemPropData{};
                    }
                );
            }
            if(!object->props.audioEmitter.has_value()){
                addEntry(
                    Strings::getString("engineg.property.audio_emitter").c_str(),
                    [&](){
                    object->props.audioEmitter = AudioEmitterPropData{};
                    }
                );
            }
            if(!object->props.acoustic.has_value()){
                addEntry(
                    Strings::getString("engineg.property.acoustic").c_str(),
                    [&](){
                    object->props.acoustic = AcousticPropData{};
                    }
                );
            }
            if(!object->props.recorder.has_value()){
                addEntry(
                    Strings::getString("engineg.property.recorder").c_str(),
                    [&](){
                    object->props.recorder = RecorderPropData{};
                    }
                );
            }
            if(!object->props.text3D.has_value()){
                addEntry(
                    Strings::getString("engineg.property.text3d").c_str(),
                    [&](){
                    object->props.text3D = Text3DPropData{};
                    }
                );
            }
        }else{
            if(!object->props.rect.has_value() &&
               !object->props.text.has_value() &&
               !object->props.sprite.has_value() &&
               !object->props.svg.has_value() &&
               !object->props.video.has_value()){
                addEntry(
                    Strings::getString("engineg.property.rect").c_str(),
                    [&](){
                    object->props.rect = Rect2DPropData{};
                    }
                );
            }
            if(!object->props.sprite.has_value() &&
               !object->props.rect.has_value() &&
               !object->props.text.has_value() &&
               !object->props.svg.has_value() &&
               !object->props.video.has_value()){
                addEntry(
                    Strings::getString("engineg.property.sprite").c_str(),
                    [&](){
                    object->props.sprite = SpritePropData{};
                    }
                );
            }
            if(!object->props.svg.has_value() &&
               !object->props.rect.has_value() &&
               !object->props.text.has_value() &&
               !object->props.sprite.has_value() &&
               !object->props.video.has_value()){
                addEntry(
                    Strings::getString("engineg.property.svg").c_str(),
                    [&](){
                    object->props.svg = SvgPropData{};
                    }
                );
            }
            if(!object->props.video.has_value() &&
               !object->props.rect.has_value() &&
               !object->props.text.has_value() &&
               !object->props.sprite.has_value() &&
               !object->props.svg.has_value()){
                addEntry(
                    Strings::getString("engineg.property.video").c_str(),
                    [&](){
                    object->props.video = VideoPropData{};
                    }
                );
            }
            if(!object->props.text.has_value() &&
               !object->props.rect.has_value() &&
               !object->props.sprite.has_value() &&
               !object->props.svg.has_value() &&
               !object->props.video.has_value()){
                addEntry(
                    Strings::getString("engineg.property.text").c_str(),
                    [&](){
                    object->props.text = TextPropData{};
                    }
                );
            }
            if(!object->props.particleSystem2D.has_value()){
                addEntry(
                    Strings::getString("engineg.property.particle_system_2d").c_str(),
                    [&](){
                    object->props.particleSystem2D = ParticleSystem2DPropData{};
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
            if(!object->props.audioSource2D.has_value()){
                addEntry(
                    Strings::getString("engineg.property.audio_source_2d").c_str(),
                    [&](){
                    object->props.audioSource2D = AudioSource2DPropData{};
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
