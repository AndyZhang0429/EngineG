# EngineG Development Plan

> Language: English (United States) · [简体中文](../../zh-CN/design/plan.md)
> Updated: 2026-12-23
> Related: [Editor User Manual](../help/use/editor-manual.md) · [Editor Design](editor-design.md) ·
> [Project Structure Design](project-structure.md) · [Code Generation Specification](codegen-spec.md) ·
> [Script Design](script-design.md) · [Skeletal Animation System Design (Engine Side)](skeletal-animation-design.md) ·
> [Audio System Design](audio-design.md) · [Project Properties and Engine Composition](project-properties.md) ·
> [Audio/Video Export Design](media-export-design.md)

## 1. Current stage

The editor now supports the complete authoring workflow:

1. Create or open a project.
2. Edit 3D/2D objects, properties, behaviors, scripts, and assets.
3. Connect cameras and canvases through the Pipeline graph.
4. Preview in Scene, Game, and 2D Layout.
5. Save, generate code, build, and run the project as a real EngineG runtime.

### Completed

#### Project lifecycle

- New Project dialog with name, target, window default title, window default width
  and height, parent folder, and a native folder chooser.
- Open/save/close/exit flows, a recent-project list, and unsaved-change prompts
  with **Save & Continue**, **Discard**, and **Cancel**.
- Standard project folders, root objects, CMake files, `.gitignore`, and SDK
  shader template copying for new projects.
- `Generated/` is treated as generated output; stale generated classes are
  detected and removed during regeneration.

#### Preferences and shortcuts

- **File → Preferences...** (`Ctrl+,`) opens a non-modal Preferences window.
- **Panel Focus Shortcuts** maps each `Ctrl+1`-`Ctrl+0` slot to a panel,
  **Reset Layout**, or **None**. Defaults are Scene, Game, 2D Layout, Pipeline,
  Scripts, Files, Objects, Inspector, Project, and Reset Layout respectively.
- Shortcut changes take effect immediately and are persisted in `editor.json`;
  **Restore Defaults** restores the default mapping.
- Function keys `F1`-`F12` are no longer used for panel focus. `F2` is
  assigned to object/file/folder rename.

#### Object, property, and script editing

- Objects tree with 3D and 2D roots, selection, rename, duplicate, delete,
  drag-to-reparent, and right-click **Add Child** presets.
- Presets: Empty, Mesh, Camera, Light, Rect, Canvas. Camera presets include
  `graphicPipeInput`; Mesh presets include a default shader.
- Inspector with a built-in Transform, add/remove property components, and an
  attached **Behaviors** list with up/down ordering.
- Scripts panel creates 3D/2D `MonoBehavior` scripts, lists existing scripts,
  attaches them to the selected object, and deletes scripts with reference
  cleanup.
- Files panel browses `Assets/` and `Scripts/`; files can be dragged onto Mesh
  Source, Shader Config, Camera Raytracing shader, Image path, or Behaviors.
- `F2` renames the selected object in Objects, or the selected file/folder in
  Files. File and folder renames update known project references (Mesh Source,
  Shader Config, Camera Raytracing shader, Image paths, Behaviors, and matching
  shader-config SPIR-V paths). Script `.hpp`/`.cpp` renames also rename the
  paired file, synchronize the class name, and update Behaviors. Required
  project folders are protected, and target-name collisions are rejected.
- Component fields are validated and serialized to the project data format.

#### Previews and runtime

- **Scene:** 3D editing viewport with the editor camera, object picking, and
  View/Move/Rotate/Scale gizmos.
- **Game:** project camera/canvas preview when stopped; **Start** builds and
  loads the generated project runtime in-process; **Stop** unloads it.
- Scene and Game can be docked side by side, with the editor camera in Scene and
  the project/runtime camera in Game.
- **2D Layout** panel with multiple edit-frame aspect ratios, normalized
  coordinates, drag move, eight resize handles, and shared selection.

#### Pipeline and image tools

- Camera and Canvas nodes with typed `image` and `int` ports.
- Camera `image` output, Canvas `image` input, Canvas `actualWidth`/`actualHeight`
  outputs, and Camera `targetWidth`/`targetHeight` inputs.
- Single-connection-per-port rules, type checking, connection replacement,
  right-click pipe cutting, Delete/Disconnect, and optional integer property
  pipes.
- Hidden-camera detection and **Add Graphic Pipe Input to Cameras**.
- Image tools: Invert, Blend, Split, Copy, Color, Value, and Image.
- Offscreen image graph with topological execution, validation messages, and
  Canvas output.
- Image pipes carry no fixed per-pipe resolution; camera target size comes from
  the camera's integer inputs and Canvas stretches the received image when sizes
  differ.

#### Build, code generation, and runtime modules

- Build and Start run asynchronously on a background worker thread with a modal
  build log; the editor stays responsive.
- **Build** performs full code generation and an incremental CMake build.
- **Rebuild (full)** performs full code generation, removes `Bin/build`, and
  rebuilds the project from scratch.
- **Start** automatically generates/compiles as needed and runs the generated
  runtime module in the editor.
- Before Start, the editor scans `Generated/` against the current object set and
  manifest; missing files, stale classes, or manifest mismatches trigger a full
  regeneration.
- Unchanged generated files are not rewritten, keeping CMake incremental
  compilation effective.
- Build subprocesses use a project-local temporary directory, isolating them
  from inaccessible system temp directories.
- Build errors are reported in the editor with the build log; the full log is
  written to `Bin/build.log`.

#### Rendering and camera settings

- Raster cameras use each mesh's `Shader` property.
- Cameras can independently enable ray tracing with per-camera supersampling.
  Supersampling is passed to the ray-tracing shader through push constants.
- Cameras can specify `raytracingShader` as a JSON config under
  `Assets/Shaders/`; the JSON's `shader` entry names a compute SPIR-V shader.
  An empty setting selects the built-in `rt.comp`.
- Mixed raster and ray-tracing cameras are supported; each camera is rendered
  independently.
- Raster and ray-traced views use the camera's canvas mapping and per-camera
  viewport.

#### Platform and tooling

- Folder selection uses portable-file-dialogs.
- Child process execution and logging use reproc.
- Runtime module loading/unloading uses dylib.
- Platform-specific code is limited to configuration paths, file naming, and
  atomic replacement helpers.
- Editor layout, model, codegen, and project-data tests are automated through
  the existing test targets.

#### Documentation

- The [Editor User Manual](../help/use/editor-manual.md) covers project
  management, panels, build actions, shortcuts, and current limitations.
- Architecture and schemas remain in [Editor Design](editor-design.md),
  [Project Structure Design](project-structure.md), and
  [Code Generation Specification](codegen-spec.md).
- The audio/video export configuration model, Engine capability queries, and
  camera rendering options are described in
  [Audio/Video Export Design](media-export-design.md).

## 2. Known gaps

### Image graph parity

- The image-tool path currently uses the raster offscreen camera path. Ray
  tracing and OIT transparency are not yet available through image tools.
- Camera targets in the image graph do not carry the full per-camera
  raster/ray-tracing feature set.
- Image-tool nodes have no thumbnail previews.

### Asset workflow

- The **Image** fixed input has a text path field and accepts drag-and-drop from
  Files, but there is no filtered asset picker.
- The editor does not compile GLSL; shader sources must be compiled to SPIR-V
  outside the editor.
- Project shader discovery happens at engine startup. In-editor preview/runtime
  does not currently reload the project's `Assets/Shaders/` catalog the way the
  standalone generated executable does; custom shaders must be verified in a
  standalone build until this is unified.
- Project/model import workflows are still manual. Skeleton/clip metadata and
  animation editing are not exposed as an editor UI.
- Rename does not rewrite C++ references to a renamed script class inside other
  script files, nor paths embedded inside model files.

### Project distribution

- Project export/import (zip) and distributable SDK packaging are not exposed
  as editor UI workflows.
- The SDK install/export path is still being designed.

### Editing ergonomics

- There is no undo/redo history.
- Object deletion, script deletion, and property removal are permanent.
- Destructive operations rely on confirmation dialogs rather than an undo stack.

### Rendering and animation follow-up

- Multi-view rendering and transparent-object handling need further work for
  image-tool graphs.
- `.egm` skeleton/animation blocks and editor-side animation timeline/clip
  editing remain future work.

### Audio/video export

- The editor does not support audio/video export yet; export containers,
  encoders, and the export UI are not designed.
- `CameraProp` and `RecorderProp` still have a single configuration set. They are
  planned to split into Preview (Default) and Export (Default) sets, with a
  drop-down at the top-right of each property block.
- `Engine` has no public hardware ray-tracing or DLSS availability queries yet,
  and cameras have no `tryHardwareRayTracing` or `dlssMode` options.
- Audio/video export jobs need explicit sample rate, logic frame rate, render
  frame rate, and simulation frames/time parameters; output size is planned to
  use the project default window size. These are not implemented yet.

## 3. Next priorities

| Priority | Work | Completion signal |
| --- | --- | --- |
| P1 | Project properties and engine composition (planning): `data.json` v2 `engine.graphics.window` / `engine.audio`, `EngineProperties` owned by `Engine`, `Engine` split into Graphics and Audio parts, generated `EngineProperties.hpp` | v1 projects migrate on load/save; generated programs create the window and audio from project properties; the editor round-trips window position, size, title, resizable state, and audio defaults. |
| P1 | Image graph parity: route per-camera ray tracing and OIT through image tools | Image-tool graphs produce the same camera output as the normal raster/RT path and pass validation. |
| P1 | Project shader catalog: load and reload `Assets/Shaders/` for in-editor preview/runtime | Adding or changing a project shader config affects the in-editor Game runtime without a standalone build. |
| P2 | Asset workflow: filtered image/model picker, shader compilation/validation UI, tool thumbnails | Users can select assets without typing paths; tool nodes show a preview. |
| P2 | Project distribution: zip import/export and SDK packaging UI | A project can be exported, imported into a new folder, regenerated, and built. |
| P3 | Audio/video export and capability queries: Preview (Default) / Export (Default) sets for cameras and recorders, preview/export isolation, Engine hardware ray-tracing and DLSS availability queries, camera `tryHardwareRayTracing` / `dlssMode`, and export-job parameters for sample rate, logic/render frame rate, simulation frames/time, and default-window-size output | Preview uses only preview configuration and export uses only export configuration; capability queries drive the UI and validation; export jobs produce audio/video files with the specified parameters and output size equal to the default window size. |
| P3 | Animation/editor tooling: skeleton/clip inspection, animation timeline, `.egm` skeleton/animation support | Skinned models can be inspected and animated in the editor. |
| P3 | Editor history: undo/redo for object, property, and pipeline edits | Common edit/delete operations can be undone safely. |

## 4. Verification checklist

### Project and editing

- Create a project in a new folder; verify the project files and shader templates
  are created.
- Open an existing project; verify recent projects and validation results.
- Save, close, and reopen a project with unsaved-change prompts.
- Add, rename, duplicate, reparent, and delete objects; confirm root restrictions.
- Add/remove every property component and verify the Inspector round trip.
- Create, attach, reorder, and delete scripts; verify object references are
  cleaned up.
- Rebind a panel shortcut in Preferences; verify View menu labels and keyboard
  focus behavior, restart the editor to confirm persistence, then restore
  defaults.
- Rename an asset file/folder and a script `.hpp`/`.cpp` pair with `F2`; verify
  project references, Behaviors, and script class names update; verify required
  folders and target-name collisions are rejected.

### Preview and rendering

- Confirm Scene camera navigation, selection, and gizmos.
- Confirm Game preview uses project cameras/canvases and Start/Stop runs the
  generated runtime.
- Verify 2D Layout drag/resize, aspect-ratio switching, and shared selection.
- Verify mixed raster/ray-tracing cameras and per-camera supersampling.
- Verify a custom camera `raytracingShader` config replaces the built-in shader
  in a standalone build.
- Verify image tools execute in graph order and their output maps to the Canvas.

### Pipeline and validation

- Connect `image` to `image` and `int` to `int`; verify mismatched connections are
  rejected.
- Verify required camera target sizes and Canvas image input are enforced.
- Verify tool/fixed-input creation, chaining, parameter editing, tool deletion,
  and pipe cutting.
- Verify cycle detection and missing-node/port errors block Build/Start.
- Confirm cameras without `graphicPipeInput` are reported and can be repaired from
  the Pipeline panel.

### Build and runtime

- Build a project, Start it, Stop it, and confirm the Game view returns to the
  stopped preview.
- Rebuild a project and confirm `Bin/build` is recreated and all outputs compile.
- Delete an object, then Start; confirm stale generated classes are removed and
  the runtime reflects the current object set.
- Confirm Build/Start failures show the build log and preserve editor state.
- Run the automated editor data and animation tests.

## 5. Working notes

- Build and runtime artifacts are disposable: `Generated/` is owned by the code
  generator and `Bin/` is owned by the build.
- A new Start/Build cycle should not require manually deleting old generated
  class files; stale-file scanning and manifest checks are part of the expected
  workflow.
- Keep UI labels and manual instructions in sync with the implementation. The
  bilingual [Editor User Manual](../help/use/editor-manual.md) is the primary
  end-user reference for editor workflows.
