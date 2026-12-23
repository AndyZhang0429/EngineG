# EngineG Development Plan

> Language: English (United States) · [简体中文](../../zh-CN/design/plan.md)
> Updated: 2026-12-23
> Related: [Editor User Manual](../help/use/editor-manual.md) · [Editor Design](details/editor-design.md) ·
> [Project Structure Design](details/project-structure.md) · [Code Generation Specification](details/codegen-spec.md) ·
> [Script Design](details/script-design.md) · [Skeletal Animation System Design (Engine Side)](details/skeletal-animation-design.md) ·
> [Audio System Design](details/audio-design.md) · [Project Properties and Engine Composition](details/project-properties.md) ·
> [Audio/Video Export Design](details/media-export-design.md)

## Current stage

The editor now supports the complete authoring workflow:

1. Create or open a project.
2. Edit 3D/2D objects, properties, behaviors, scripts, and assets.
3. Connect cameras and canvases through the Pipeline graph.
4. Preview in Scene, Game, and 2D Layout.
5. Save, generate code, build, and run the project as a real EngineG runtime.

## Specific content

### Project lifecycle

See [lifecycle.md](details/lifecycle.md).

### Preferences and shortcuts

See [preferences-shortcuts.md](details/preferences-shortcuts.md).

### Object, property, and script editing

See [object-property-script-editing.md](details/object-property-script-editing.md).

### Previews and runtime

See [preview-runtime.md](details/preview-runtime.md).

### Pipeline and image tools

See [pipeline-image-tools.md](details/pipeline-image-tools.md).

### Build, code generation, and runtime modules

See [build-codegen-runtime.md](details/build-codegen-runtime.md).

### Rendering and camera settings

See [rendering-camera.md](details/rendering-camera.md).

### Platform and tooling

See [platform-tooling.md](details/platform-tooling.md).

### Documentation

See [documentation.md](details/documentation.md).

### Image graph parity

See [image-graph-parity.md](details/image-graph-parity.md).

### Asset workflow

See [asset-workflow.md](details/asset-workflow.md).

### Project distribution

See [project-distribution.md](details/project-distribution.md).

### Editing ergonomics

See [editing-ergonomics.md](details/editing-ergonomics.md).

### Rendering and animation follow-up

See [rendering-animation-follow-up.md](details/rendering-animation-follow-up.md).

### Audio/video export

See [audio-video-export.md](details/audio-video-export.md).

## Next priorities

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

## Verification checklist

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

## Working notes

- Build and runtime artifacts are disposable: `Generated/` is owned by the code
  generator and `Bin/` is owned by the build.
- A new Start/Build cycle should not require manually deleting old generated
  class files; stale-file scanning and manifest checks are part of the expected
  workflow.
- Keep UI labels and manual instructions in sync with the implementation. The
  bilingual [Editor User Manual](../help/use/editor-manual.md) is the primary
  end-user reference for editor workflows.
