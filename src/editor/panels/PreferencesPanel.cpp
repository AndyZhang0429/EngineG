// Preferences window: panel-focus shortcuts and editor-wide settings.
#include "Editor.hpp"
#include "EditorShared.hpp"

#include <imgui.h>

#include <string>

namespace editor {

namespace {

const char* languageNameKey(Strings::Language language){
    return language == Strings::Language::Chinese
        ? "engineg.language.chinese"
        : "engineg.language.english";
}

} // namespace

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
    ImGui::SetNextWindowSize(ImVec2(560.0f, 500.0f), ImGuiCond_FirstUseEver);

    if(!ImGui::Begin(
           uiTitle("engineg.preferences.title").c_str(),
           &preferencesOpen_,
           ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse
       )){
        ImGui::End();
        return;
    }

    ImGui::SeparatorText(
        Strings::getString("engineg.preferences.language.title").c_str()
    );
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(
        Strings::getString("engineg.preferences.language.label").c_str()
    );
    ImGui::SameLine(160.0f);
    ImGui::SetNextItemWidth(240.0f);
    const Strings::Language currentLanguage = Strings::getLanguage();
    const std::string currentLanguageName =
        Strings::getString(languageNameKey(currentLanguage));
    if(ImGui::BeginCombo(
           "##preferences-language",
           currentLanguageName.c_str()
       )){
        for(const Strings::Language language : Strings::languages()){
            const bool selected = language == currentLanguage;
            const std::string name =
                Strings::getString(languageNameKey(language));
            if(ImGui::Selectable(name.c_str(), selected) && !selected){
                Strings::setLanguage(language);
                saveEditorState();
                updateWindowTitle();
            }
            if(selected){
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::TextDisabled(
        "%s",
        Strings::getString("engineg.preferences.language.hint").c_str()
    );

    ImGui::Spacing();
    ImGui::SeparatorText(
        Strings::getString("engineg.preferences.key_bindings.title").c_str()
    );
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextWrapped(
        "%s",
        Strings::getString(
            "engineg.preferences.key_bindings.description"
        ).c_str()
    );
    ImGui::PopTextWrapPos();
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
    if(ImGui::Button(
           Strings::getString(
               "engineg.preferences.key_bindings.restore_defaults"
           ).c_str()
       )){
        resetPanelShortcuts();
        saveEditorState();
    }
    ImGui::SameLine();
    if(ImGui::Button(
           Strings::getString("engineg.common.close").c_str()
       )){
        preferencesOpen_ = false;
    }

    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled(
        "%s",
        Strings::getString(
            "engineg.preferences.key_bindings.footer"
        ).c_str()
    );
    ImGui::PopTextWrapPos();

    ImGui::End();
}

} // namespace editor
