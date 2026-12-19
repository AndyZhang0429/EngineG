// Game viewport toolbar and viewport contents.
#include "Editor.hpp"
#include "EditorShared.hpp"

#include <imgui.h>
#include <imgui_internal.h>

namespace editor {
void EditorApp::drawGamePanel(){
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    const bool open = ImGui::Begin(
        uiTitle("engineg.panel.game.title").c_str(),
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
    gamePanelVisible_ = open && selectedTab;

    if(open && selectedTab){
        const ImVec4 startColor(0.15f, 0.48f, 0.24f, 1.0f);
        const ImVec4 startHover(0.19f, 0.60f, 0.30f, 1.0f);
        const ImVec4 stopColor(0.55f, 0.18f, 0.18f, 1.0f);
        const ImVec4 stopHover(0.68f, 0.22f, 0.22f, 1.0f);

        const bool building = buildJob_ != nullptr;
        const bool canStart =
            !building && !gameRunning_ && !runtimeActive_ &&
            !hasValidationErrors();
        const bool canStop = !building && gameRunning_;

        ImGui::BeginDisabled(!canStart);
        if(canStart){
            ImGui::PushStyleColor(ImGuiCol_Button, startColor);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, startHover);
        }
        if(ImGui::Button(
               Strings::getString("engineg.game.start").c_str(),
               ImVec2(66.0f, 0.0f)
           ) && canStart){
            beginBuild(true);
        }
        if(canStart){
            ImGui::PopStyleColor(2);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!canStop);
        if(canStop){
            ImGui::PushStyleColor(ImGuiCol_Button, stopColor);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, stopHover);
        }
        if(ImGui::Button(
               Strings::getString("engineg.game.stop").c_str(),
               ImVec2(66.0f, 0.0f)
           ) && canStop){
            gameRunning_ = false;
            gameStopRequested_ = true;
            gameSignature_ = "<stale>";
        }
        if(canStop){
            ImGui::PopStyleColor(2);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if(building){
            ImGui::TextDisabled(
                "%s",
                buildJob_->stage.load(std::memory_order_relaxed) ==
                    BuildJob::Compiling
                    ? Strings::getString(
                          "engineg.game.status.compiling"
                      ).c_str()
                    : Strings::getString(
                          "engineg.game.status.generating"
                      ).c_str()
            );
        }else{
            ImGui::TextDisabled(
                "%s",
                gameRunning_
                    ? Strings::getString(
                          "engineg.game.status.running"
                      ).c_str()
                    : Strings::getString(
                          "engineg.game.status.stopped"
                      ).c_str()
            );
        }

        const ImVec2 contentPosition = ImGui::GetCursorScreenPos();
        const ImVec2 contentSize = ImGui::GetContentRegionAvail();
        if(contentSize.x <= 1.0f || contentSize.y <= 1.0f){
            ImGui::End();
            return;
        }

        normalizedViewportRect(contentPosition, contentSize, gameViewport_);
        ImGui::InvisibleButton(
            "##gameViewport",
            contentSize,
            ImGuiButtonFlags_MouseButtonLeft |
                ImGuiButtonFlags_MouseButtonRight |
                ImGuiButtonFlags_MouseButtonMiddle
        );

        ImDrawList* drawList = ImGui::GetWindowDrawList();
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
            building
                ? (buildJob_->stage.load(std::memory_order_relaxed) ==
                       BuildJob::Compiling
                       ? Strings::getString(
                             "engineg.game.overlay.compiling"
                         ).c_str()
                       : Strings::getString(
                             "engineg.game.overlay.generating"
                         ).c_str())
                : (gameRunning_
                       ? Strings::getString(
                             "engineg.game.overlay.running"
                         ).c_str()
                       : Strings::getString(
                             "engineg.game.overlay.stopped"
                         ).c_str())
        );
    }

    ImGui::End();
}


} // namespace editor
