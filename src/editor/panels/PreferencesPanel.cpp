// Preferences window: panel-focus shortcuts and editor-wide settings.
#include "Editor.hpp"

#include <imgui.h>

#include <string>

namespace editor {

void EditorApp::drawPreferencesWindow(){
    if(!preferencesOpen_){
        return;
    }

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(
        ImVec2(
            viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
            viewport->WorkPos.y + viewport->WorkSize.y * 0.5f
        ),
        ImGuiCond_FirstUseEver,
        ImVec2(0.5f, 0.5f)
    );
    ImGui::SetNextWindowSize(ImVec2(560.0f, 430.0f), ImGuiCond_FirstUseEver);

    if(!ImGui::Begin(
           "Preferences",
           &preferencesOpen_,
           ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse
       )){
        ImGui::End();
        return;
    }

    ImGui::SeparatorText("Panel Focus Shortcuts");
    ImGui::TextWrapped(
        "Assign an action to each Ctrl+number key. Choose None to clear a "
        "key. Shortcuts apply while a project is open."
    );
    ImGui::Spacing();

    for(std::size_t slot = 0; slot < panelShortcuts_.size(); ++slot){
        const int digit = slot == 9 ? 0 : static_cast<int>(slot + 1);
        ImGui::PushID(static_cast<int>(slot));
        ImGui::AlignTextToFramePadding();
        ImGui::Text("Ctrl+%d", digit);
        ImGui::SameLine(90.0f);
        ImGui::SetNextItemWidth(240.0f);

        const std::string currentLabel =
            panelShortcutLabel(panelShortcuts_[slot]);
        if(ImGui::BeginCombo("##panel-shortcut", currentLabel.c_str())){
            for(int value = static_cast<int>(PanelShortcut::None);
                value < static_cast<int>(PanelShortcut::Count);
                ++value){
                const PanelShortcut action =
                    static_cast<PanelShortcut>(value);
                const bool selected = action == panelShortcuts_[slot];
                const std::string label = panelShortcutLabel(action);

                if(ImGui::Selectable(label.c_str(), selected)){
                    if(action != panelShortcuts_[slot]){
                        if(action != PanelShortcut::None){
                            for(std::size_t other = 0;
                                other < panelShortcuts_.size();
                                ++other){
                                if(other != slot &&
                                   panelShortcuts_[other] == action){
                                    panelShortcuts_[other] =
                                        PanelShortcut::None;
                                }
                            }
                        }
                        panelShortcuts_[slot] = action;
                        saveEditorState();
                    }
                }
                if(selected){
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }
        ImGui::PopID();
    }

    ImGui::Spacing();
    ImGui::Separator();
    if(ImGui::Button("Restore Defaults")){
        resetPanelShortcuts();
        saveEditorState();
    }
    ImGui::SameLine();
    if(ImGui::Button("Close")){
        preferencesOpen_ = false;
    }

    ImGui::TextDisabled(
        "Function keys F1-F12 are not assigned to panel focus. "
        "Changes are saved immediately."
    );

    ImGui::End();
}

} // namespace editor
