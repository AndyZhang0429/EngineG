# EditorApp

> Language: English (United States) · [简体中文](../../../../../zh-CN/help/develop/src/editor/EditorApp.md)
> Source: [Editor.hpp](../../../../../../src/editor/Editor.hpp) · [Editor.cpp](../../../../../../src/editor/Editor.cpp)
> File: [Editor.hpp / Editor.cpp](Editor.hpp.md)

## Overview

Main editor application: ImGui frame and docking, project lifecycle, editor state, and shared editor actions.

## Code comments

```cpp
        // ImGui backend.

        // Frame composition and docking.

        // Panels (implementations live under panels/).

        // Panel-focus shortcut configuration.

        // Modal dialogs (implementations live in panels/Modals.cpp).

        // Project lifecycle and editor actions.

        // Background build, incremental codegen and in-process runtime.

        // Native project-folder chooser.

        // Preview worlds, editor camera and Scene/Game dual view.

        // Object operations (implementations live in panels/ObjectsPanel.cpp).

        // Script management (implementations live in panels/ScriptsPanel.cpp).

        // Selection, validation and status.

        // Preview roots, editor-only 2D view, engine and project session.
        // Engine keeps borrowed pointers to the preview roots, so both preview
        // worlds must be declared before engine_ and outlive it.

        // ImGui / Vulkan overlay state.

        // Selection, validation and editor UI state.

        // In-process runtime module.

        // Background build and incremental codegen.

        // Viewports and Scene camera / gizmo state.

        // Handle codes: 0/1/2 = X/Y/Z axis, 3/4/5 = plane with normal X/Y/Z,
        // 6 = uniform-scale center handle.

        // Project, modal and message state.
```

## Examples

```cpp
int main(int argc, char** argv){
    try{
        const std::filesystem::path initialProject =
            argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::path{};
        editor::EditorApp editor(initialProject);
        return editor.run();
    }catch(const std::exception& exception){
        std::fprintf(stderr, "engineg_editor: %s\n", exception.what());
        return 1;
    }
}
```

Source: [src/editor/main.cpp](../../../../../../src/editor/main.cpp)
