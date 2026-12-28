# EngineG Development Plan

> Language: English (United States) · [简体中文](../../zh-CN/design/plan.md)
> Updated: 2026-12-28
> Current development version: 0.0.1
> Related: [Editor User Manual](../help/use/editor-manual.md) · [Editor Design](details/editor.md) ·
> [Project Structure Design](details/project-structure.md) · [Code Generation Specification](details/codegen-spec.md) ·
> [Script Design](details/script.md) · [Skeletal Animation System Design (Engine Side)](details/skeletal-animation.md) ·
> [Audio System Design](details/audio.md) · [Project Properties and Engine Composition](details/project-properties.md) ·
> [Audio/Video Export Design](details/audio-video-export.md) · [Git Review Panel](details/git-review.md)

## Current stage

The editor now supports the core authoring workflow:

1. Create or open a project.
2. Edit 3D/2D objects, properties, behaviors, scripts, and assets.
3. Connect cameras and canvases through the Pipeline graph.
4. Preview in Scene, Game, and 2D Layout.
5. Save, generate code, build, and run the project as a real EngineG runtime.

The current baseline has completed the following plan features:

- [Project Lifecycle](details/lifecycle.md)
- [Preferences and Shortcuts](details/preferences-shortcuts.md)
- [Object, Property, and Script Editing](details/object-property-script-editing.md)
- [Previews and Runtime](details/preview-runtime.md)
- [Pipeline and Image Tools](details/pipeline-image-tools.md)
- [Build, Code Generation, and Runtime Modules](details/build-codegen-runtime.md)
- [Rendering and Camera Settings](details/rendering-camera.md)
- [Platform and Tooling](details/platform-tooling.md)
- [Documentation](details/documentation.md)

## Release plan

The table lists planned releases from `0.1.0` onward. Each version includes all capabilities of the previous version; the Scope column lists only work added or completed in that version. `0.1.0`, `0.2.0`, `0.3.0`, and `0.4.0` correspond to P1, P2, P3, and P4; `1.0.0` is the stable release, and `1.1.0` is the feature release after stability. Specific release dates are set after the version scope is confirmed.

| Version | Priority | Scope | Release gate |
| --- | --- | --- | --- |
| 0.1.0 | P1 | [Project Properties and Engine Composition](details/project-properties.md) (property model, `EngineProperties`, window defaults, and generation/editor flows; the audio part lands with the audio system in `0.2.0`); [Image Graph Parity](details/image-graph.md) (ray tracing, OIT, and [multi-view rendering](details/rendering-animation.md)); project shader catalog (see [Asset Workflow](details/asset-workflow.md)); multi-object script reuse from [Object, Property, and Script Editing](details/object-property-script-editing.md) (the same script can remain attachable to more objects, including through the Scripts panel) | Old projects migrate; the editor round-trips the `0.1.0` project-property scope; RT/OIT and multi-view image-tool output match the regular paths; project shaders load and reload in the editor; the same script can be attached to multiple objects with independent behavior instances; related tests pass. |
| 0.2.0 | P2 | [Audio System](details/audio.md) and the audio part of project properties (including the audio node graph, engine-side mixing that follows authored paths with explicit Mix nodes, on-demand Empty audio nodes, the EQ curve editor, and runtime/game-test playback with OpenAL used only for output; global settings live in `audioPipeline` inside `Objects/engine.json`); the remaining [Asset Workflow](details/asset-workflow.md) scope (asset selection, in-editor GLSL compilation, model import, reference updates after renames); [Project Distribution](details/project-distribution.md) and [Project Structure](details/project-structure.md) project archive and SDK packaging; [Image Graph Parity](details/image-graph.md) tool-node thumbnails | The audio part of project properties, the Audio v1 scope (including strict path mixing, explicit Mix, and EQ), the `0.2.0` asset-workflow scope, and project distribution are complete; tool-node thumbnails work; related tests and verification pass. |
| 0.3.0 | P3 | [Audio/Video Export](details/audio-video-export.md) (configuration, capability queries, and export jobs); skeleton/animation clip metadata and the animation editor UI from [Asset Workflow](details/asset-workflow.md); `.egm` skeleton/animation and the editor animation timeline from [Rendering and Animation Follow-up](details/rendering-animation.md) and [Skeletal Animation System Design (Engine Side)](details/skeletal-animation.md); [Editing Ergonomics](details/editing-ergonomics.md) | Preview/export configuration and export jobs, skeleton/animation metadata and timeline, `.egm` skeleton/animation support, and undo/redo are complete; related tests and verification pass. |
| 0.4.0 | P4 | [Properties and Items](details/properties.md): collision box, SVG, plain text, LaTeX text, and HTML text properties; extended content properties (2D image, Live2D, Spine, video, 3D/2D particles, and 3D text); video color-curve (Curves) processing nodes and a curve editor from [Pipeline and Image Tools](details/pipeline-image-tools.md) | Collision box, SVG, the three text-property types, extended content properties (Live2D/Spine/video when their optional runtimes are enabled), and video color-curve nodes with the curve editor work; related tests and verification pass. |
| 1.0.0 | Stable | Complete all scope in `0.1.0`–`0.4.0` | All release gates and verification checks pass; documentation is in sync; no release-blocking issues remain. |
| 1.1.0 | P3 | [Git Review Panel](details/git-review.md) (repository status, commits, branches and history, remote synchronization, conflict resolution, plus text/image diffs and item-level diffs) | The Git Review Panel is usable and item-level diffs cover structure, whole-item additions and removals, property additions and removals, and property modifications; related tests and verification pass. |

### Release rules

- Version scope follows the corresponding design/plan documents; close the items for this version when they are complete, and continue cross-version items in later versions.
- A version is frozen when its scope work and release gates are complete; this plan sets no fixed release dates.
- Before release, run automated tests and the verification checklist, add checks for the new scope, and update the user manual, design docs, developer docs, and release notes.
- At release, update the project version in `CMakeLists.txt`, the current development version in this plan, and create the version tag.
- Execute version dependencies in table order: the `0.2.0` audio part depends on `0.1.0` project properties and the Engine foundation; `0.3.0` audio/video export depends on the `0.2.0` audio system.
- The properties and items added in `0.4.0` use the project-property, asset, and editing capabilities of the preceding versions.
- The `0.4.0` Live2D, Spine, and video properties depend on external runtimes/decoders that users can supply; the default build may omit these modules, while the other extended content properties do not depend on them.
- Property design covers only capabilities that require engine, renderer, decoder, or runtime support; convenience components that behavior scripts can provide directly (frame animators, billboards, buttons/inventories, and similar high-level logic) are not added to the property plan.
- The `1.1.0` Git Review Panel builds on the stable project persistence formats and property schemas of `1.0.0`; item-level diffs compare persisted JSON generically, so property components and fields added later appear when they use that format.

## Verification checklist

The checks below cover the current baseline; each later release adds checks for its new scope before release.

### Project and editing

- Create a project in a new folder; verify the project files and shader templates
  are created.
- Open an existing project; verify recent projects and validation results.
- Save, close, and reopen a project with unsaved-change prompts.
- Add, rename, duplicate, reparent, and delete objects; confirm root restrictions.
- Add/remove every property component and verify the Inspector round trip.
- Create, attach, reorder, and delete scripts; verify object references are
  cleaned up.
- Attach the same script to multiple objects through both the Inspector and
  the Scripts panel; confirm independent behavior instances and accurate
  Scripts-panel usage counts; delete the script and confirm all references are
  cleaned up.
- Rebind a panel shortcut in Preferences; verify View menu labels and keyboard
  focus behavior, restart the editor to confirm persistence, then restore
  defaults.
- Rename an asset file/folder and a script `.hpp`/`.cpp` pair with `F2`; verify
  project references, Behaviors, and script class names update; verify required
  folders and target-name collisions are rejected.

### Git review

- Open projects at both a repository root and a repository subdirectory; verify repository detection, branch/upstream display, the **Current Project** filter, and the initialization entry point when no repository exists.
- Stage, unstage, discard unstaged changes and untracked files, and commit/amend; discard requires confirmation, and a failed commit preserves the message and staged state.
- Open text, image, binary, and oversized-file diffs; verify renames, whitespace options, and mode changes, and confirm that diff pages are read-only.
- Use a local bare repository to verify `fetch`/`pull`/`push`, upstream setup, and authentication-failure messages; verify branch creation, switching, deletion, and continue/skip/abort after merge conflicts.
- Choose current, incoming, or both in the conflict view and mark conflicts resolved; confirm that builds and runs are disabled and restored before and after all conflicts are resolved.
- Verify that item diffs show item addition/removal, parent/order/root/`world` changes, property-component and property-field additions/removals, property-field modifications, and data changes in `data.json`/`engine.json`.
- Verify key-order, `1` versus `1.0`, missing-field versus null, array-order, unknown-field, and file-rename rules; invalid JSON, conflict markers, and duplicate `id`s must fall back to text diffs with a reason.
- Git writes are blocked while the editor has unsaved content; operations that rewrite the project are blocked during builds, code generation, or game tests; switching branches clears undo/redo history so old edits cannot apply to the new project.
- External Git operations trigger a project reload; when unsaved content exists, prompt first and never overwrite silently.

### Extended properties

- Verify the UV sub-rectangle, tint, filter, and flipping of `sprite`; a missing image or undecodable format reports an error.
- Verify 2D primary-content exclusivity: one object cannot own more than one of `rect`, text/SVG, `sprite`, `live2d`, `spine`, and `video`, while `particleSystem2D` may coexist with primary content.
- In a build with the Cubism runtime enabled, Live2D motions, expressions, automatic blinking/breathing, look-at, and physics work; a missing runtime, motion group, or expression reports an error without degrading the display.
- In a build with the Spine runtime enabled, skins, animations, attachments, `addTrack`, and overall opacity work; a missing runtime or incompatible version reports an error without degrading the display.
- Video frames support `fit`, looping, pause, stop, and seeking; a missing decoder reports an error, and the video property neither creates an audio source nor plays an audio track.
- 3D/2D particles with the same seed and fixed update sequence produce consistent results; emission cycles, particle caps, remaining lifetimes after emission stops, and overlay drawing are correct, and particles do not collide.
- `text3D` shares fonts and layout with 2D text: line breaks, automatic wrapping, alignment anchors, size, line spacing, and missing-glyph fallback work; mesh rebuilds after text changes, and `text3D` can coexist with `mesh`.

### Audio

- The 2D audio graph mixes strictly in graph order: Source2D nodes, processing-node order, Copy branches, and Left/Right outputs all match the authored links; 2D sources without a path to a channel output are silent.
- Source2D always provides two mono outputs, `outL` and `outR` (mono clips also get both); Recorder is a single-point recorder with one output; Copy, Mix, and effect nodes are mono ports, so stereo needs two independent processing chains. Existing Source2D `out` links must be reconnected.
- Each audio graph input and output port accepts at most one connection; branching uses Copy, and combining signals must use an explicit Mix node. Whenever the audio graph has content, every input (including Recorder and the Left/Right outputs) must be connected; use the right-click **Add Fixed Input** submenu to add an Empty audio node for an empty input.
- Equalizer nodes apply their control-point curve (a single point shifts the whole line) to the output; in-graph nodes are processed by the engine-side mixer, and OpenAL only plays the final PCM.
- Scene preview and static Game preview are silent; audio plays only while a game test is running.
- 3D emitters stay outside the audio graph and keep the OpenAL 3D spatialization path; out-of-graph features such as acoustic tracing remain functional.
- Global audio settings are saved under `audioPipeline` in `Objects/engine.json`, with matching code generation and runtime application; no `pipeline.json` exists under `Assets`.
- After editing the audio graph or EQ curve, regenerate and rebuild the project; the game test reflects the changes.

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
