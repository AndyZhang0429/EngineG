# EngineG Editor UI Design

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/editor-ui.md)
> Status: v4 draft (updated 2026-12-28). v4 supersedes v3.
> Code documentation: [src/editor](../../help/develop/src/editor/README.md)
> Related: [Editor Design](editor.md) · [Editor Functional Design](editor-function.md) · [Git Review Panel](git-review.md) · [Game Project External Packages](external-packages.md) · [Project Browser Preview and Open](project-browser.md)

## Overview

The editor UI uses ImGui docking to organize project, object/property, pipeline, file, script, preview, and build operations into dockable panels.

## Design Details

- Window titles use stable keys as docking identifiers; switching interface language preserves docking state.
- Panels are grouped by role into editing panels, view panels, and specialized panels; Files, Scripts, Pipeline, Project, Console, and Code each have their own entry points.
- Objects, Inspector, Scene, and 2D Layout share selection.
- The Pipeline graph editor uses nodes, typed ports, and connections; invalid connections or parameters show validation messages.
- Menus, preferences, and shortcuts manage editor commands; shortcut changes take effect immediately and persist.
- Interface text comes from language files; CJK fonts are merged at startup; errors and logs appear in their panels or build logs.
- Local layout and language are loaded at startup, and preferences are saved at shutdown.
- The planned Git Review Panel provides repository actions and switches between text diffs and item-level diffs in read-only views in the central dock.
- The planned **External Packages** panel controls a game project's LibraryLoader submodule, package list, and generated CMakeLists.txt.
- The planned project-browser interaction previews a single-clicked file in the Inspector and opens a double-clicked file with VS Code (scripts/JSON) or the platform default application.

## Features

- [Docking layout and main panels: Objects, Inspector, Scripts, Files, Pipeline, Scene, Game, 2D Layout, Project, Console, Code, Welcome, and Stats.](../../help/develop/src/editor/panels/README.md)
- [Selection, transform gizmos, camera navigation, and preview controls in Scene and 2D views.](preview-runtime.md)
- [Pipeline graph editor: nodes, typed ports, connect/cut, tool and fixed-input menus, and validation messages.](pipeline-image-tools.md)
- [Inspector collapsible property blocks, behavior-script list, and asset drag-and-drop.](object-property-script-editing.md)
- [Git Review Panel: repository status, commits, branches, and item-level diffs (planned).](git-review.md)
- [External Packages panel: LibraryLoader checkbox, package list, add/delete by package name, and managed CMakeLists.txt output (planned).](external-packages.md)
- [Project browser: single-click Inspector preview, double-click open, previewable asset content and metadata, and VS Code/default open routing (planned).](project-browser.md)
- [Menus, preferences, shortcuts, panel focus, and layout reset.](preferences-shortcuts.md)
- [Startup/shutdown flow, localization, CJK fonts, and error/log display.](../../help/develop/src/editor/EditorApp.md)
