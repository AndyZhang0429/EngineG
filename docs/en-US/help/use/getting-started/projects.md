# 1. Projects

> Language: English (United States) · [简体中文](../../../../zh-CN/help/use/getting-started/projects.md)
> Updated: 2026-12-25
> Manual: [Editor User Manual](../editor-manual.md)

## 1.1 Creating a project

Use **File → New Project...**, `Ctrl+N`, or **New Project...** on the welcome
screen. The New Project dialog contains:

| Field | Purpose |
| --- | --- |
| **Name** | Project name and the name of the project folder under the parent folder. |
| **Target** | Generated executable and CMake target name. It must be a valid identifier such as `MyGame`. |
| **Window default title** | Default initial title of the generated game window. It matches the project name by default. |
| **Window default width**, **Window default height** | Default initial size of the generated game window. The window can be resized. |
| **Parent folder** | Folder where the project folder will be created. **Browse...** opens a folder chooser. |

The dialog shows the resulting **Project folder** below the fields. The folder
must be new or empty; creating a project in a non-empty folder is refused.

A new project starts with the two root objects `Root3D` and `UiRoot`, copies the
shader templates into `Assets/Shaders/`, and creates the standard project
folders and CMake files. It does not start with a camera or canvas.

## 1.2 Opening a project

Use **File → Open Project...**, `Ctrl+O`, or **Open Project...** on the welcome
screen. Choose a project folder containing `data.json` and
`Objects/engine.json`, or type its path. **Browse...** opens the folder chooser.

The welcome screen also lists recently opened projects; click a path to open it.

## 1.3 Saving, closing, and unsaved changes

- **File → Save**, `Ctrl+S`, or the **Save** button in the Project panel writes
  the current project data to `Objects/` and `data.json`.
- The Project panel shows **Saved** or **Unsaved changes**.
- New Project, Open Project, Close Project, and Exit ask what to do when there
  are unsaved changes:
  - **Save & Continue** saves first and then performs the action.
  - **Discard** performs the action without saving.
  - **Cancel** leaves the current project open.
- The editor does not auto-save. Builds and runtime starts do not replace the
  separate Save action.

## 1.4 Project folder layout

| Path | Contents |
| --- | --- |
| `data.json` | Project name, target, and default window settings. |
| `Objects/` | One JSON file per object, plus `engine.json` for roots, pipes, and the pipeline graph. |
| `Assets/Models/` | Model files referenced by Mesh properties. |
| `Assets/Shaders/` | Shader JSON configs and compiled SPIR-V files. |
| `Assets/Skyboxes/` | Cubemap and skybox-shader JSON configs, face images, and skybox SPIR-V files. |
| `Assets/Images/` | Image files used by image tools. |
| `Scripts/` | C++ behavior source files. |
| `Generated/` | Auto-generated C++ classes, `EngineState`, and `main.cpp`. |
| `Bin/` | Build outputs, including the game executable, runtime module, and build logs. |
| `CMakeLists.txt`, `.gitignore` | Generated project build files. |

`Generated/` and `Bin/` are build-side directories. Do not hand-edit files in
`Generated/`; the code generator owns them and removes stale generated files.
