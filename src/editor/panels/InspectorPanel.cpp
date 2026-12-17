// Inspector for the selected object's transform, properties and behaviors.
#include "Editor.hpp"
#include "EditorShared.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <string>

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


} // namespace editor
