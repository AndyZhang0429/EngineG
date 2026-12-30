# EngineG Development Plan

> Language: English (United States) · [简体中文](../../zh-CN/design/plan.md)
> Updated: 2026-12-30
> Current development version: 0.1.1
> Related: [Editor User Manual](../help/use/editor-manual.md) · [Editor Design](details/editor.md) ·
> [Project Structure Design](details/project-structure.md) · [Code Generation Specification](details/codegen-spec.md) ·
> [Script Design](details/script.md) · [Skeletal Animation System Design (Engine Side)](details/skeletal-animation.md) ·
> [Audio System Design](details/audio.md) · [Project Properties and Engine Composition](details/project-properties.md) ·
> [Audio/Video Export Design](details/audio-video-export.md) · [Git Review Panel](details/git-review.md) ·
> [Game Project External Packages](details/external-packages.md)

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
- [Audio System](details/audio.md)
- [Platform and Tooling](details/platform-tooling.md)
- [Documentation](details/documentation.md)

## Release plan

The table lists planned releases from `0.1.0` onward. Each version includes all capabilities of the previous version; the Scope column lists only work added or completed in that version. `0.1.0` with its `0.1.x` patches, `0.2.0`, `0.2.1`, and `0.3.0` are pre-stability feature releases; `1.0.0` is the stable release, and `1.1.0` is the feature release after stability. `0.1.0` is the baseline implementation and `0.1.1` is the current repository implementation; the former `0.2.0` property scope is split across `0.1.1` and `0.1.3`–`0.1.5`, game-project external packages are in `0.1.2`, `0.2.1` adds script-side cursor hiding and cursor locking, and the later versions replan the remaining tooling, export, animation, and editing work. Specific release dates are set after the version scope is confirmed.

| Version | Priority | Scope | Release gate |
| --- | --- | --- | --- |
| 0.1.0 | P1 | **Baseline implementation** includes [Project Properties and Engine Composition](details/project-properties.md), [Project Lifecycle](details/lifecycle.md), [Preferences and Shortcuts](details/preferences-shortcuts.md), [Object, Property, and Script Editing](details/object-property-script-editing.md) (including multi-object script reuse), [Previews and Runtime](details/preview-runtime.md), [Pipeline and Image Tools](details/pipeline-image-tools.md), [Image Graph Parity](details/image-graph.md), [Build, Code Generation, and Runtime Modules](details/build-codegen-runtime.md), [Rendering and Camera Settings](details/rendering-camera.md), [Platform and Tooling](details/platform-tooling.md), [Project Structure Design](details/project-structure.md) (current SDK CMake package and game package), [Audio System](details/audio.md) v1, and [Documentation](details/documentation.md), together with the implemented `sprite`, `svg` (static text and filters), `video`, 3D/2D particle, and built-in `hidden` properties from [Properties and Items](details/properties.md). | The current implementation passes its automated tests and verification checks, including existing project migration and the implemented properties. |
| 0.1.1 | P4 | **Current implementation**: plain text property `text` and `text3D` from [Properties and Items](details/properties.md), using the shared font loading, Unicode text layout, missing-glyph fallback, and glyph atlas foundation. | Plain text and `text3D` render with shared layout and fonts; line breaks, wrapping, alignment, size, line spacing, missing-glyph fallback, and billboard behavior work; related tests and verification pass. |
| 0.1.2 | P2 | [Game Project External Packages](details/external-packages.md): the **External Packages** panel, per-project LibraryLoader and package settings, managed `CMakeLists.txt` generation, Git submodule enable/disable, package-name validation, non-interactive package loading, and package-dependent game/runtime builds. | The panel round-trips settings; enabled projects add and reuse the LibraryLoader submodule, generate valid CMakeLists, load and link packages into the game and runtime targets, and deploy package DLLs; disabled projects remove LibraryLoader usage while keeping the working directory; package loading never opens a LibraryLoader picker; related tests and verification pass. |
| 0.1.3 | P4 | Collision box property plus LaTeX text and HTML text properties from [Properties and Items](details/properties.md). | Collision box and LaTeX/HTML text work; related tests and verification pass. |
| 0.1.4 | P4 | Live2D and Spine properties from [Properties and Items](details/properties.md), including their optional external runtimes and adapters. | Live2D and Spine work when their optional runtimes are enabled; missing runtimes are reported without degrading the display; related tests and verification pass. |
| 0.1.5 | P4 | Video/image color-curve (Curves) processing nodes and the reusable curve editor from [Pipeline and Image Tools](details/pipeline-image-tools.md). | Video color-curve nodes and the curve editor work; related tests and verification pass. |
| 0.2.0 | P2 | Remaining [Asset Workflow](details/asset-workflow.md) scope (asset selection, in-editor GLSL compilation, model import, reference updates after renames); [Project Browser Preview and Open](details/project-browser.md) (single-click Inspector preview, double-click open, previewable asset content plus metadata, automatically playing GIF, playable audio/video previews with draggable progress bars, metadata-only fallback, VS Code preference for scripts/JSON); [Project Distribution](details/project-distribution.md) and [Project Structure](details/project-structure.md) project archive and SDK packaging; [Image Graph Parity](details/image-graph.md) tool-node thumbnails | The remaining asset workflow, project archive and SDK packaging, and tool-node thumbnails are complete; single-click shows file detail without launching an application, double-click opens files through the VS Code/default routing, previewable assets show content and metadata in the Inspector while other files show metadata only; GIFs play automatically without a stop control and audio/video previews are playable with seek-by-dragging; related tests and verification pass. |
| 0.3.0 | P3 | [Audio/Video Export](details/audio-video-export.md) (configuration, capability queries, and export jobs); skeleton/animation clip metadata and the animation editor UI from [Asset Workflow](details/asset-workflow.md); `.egm` skeleton/animation and the editor animation timeline from [Rendering and Animation Follow-up](details/rendering-animation.md) and [Skeletal Animation System Design (Engine Side)](details/skeletal-animation.md); [Editing Ergonomics](details/editing-ergonomics.md) | Preview/export configuration and export jobs, skeleton/animation metadata and timeline, `.egm` skeleton/animation support, and undo/redo are complete; related tests and verification pass. |
| 0.2.1 | P3 | Cursor control from [Script Design](details/script.md): scripts can hide/show the cursor and lock/unlock the cursor. Only these two window cursor state controls are provided; screen-to-viewport, world, and ray coordinate conversion are not provided, and scripts perform coordinate handling themselves. | In both the editor Game preview and the standalone runtime, scripts can hide/show and lock/unlock the cursor; while hidden, mouse position, delta, buttons, and wheel remain available; while locked, relative movement, buttons, and wheel remain available; unlocking, stopping, losing window focus, or exiting the runtime restores a visible, unlocked cursor; no coordinate conversion API is added; related tests and verification pass. |
| 1.0.0 | Stable | Complete all scope in `0.1.0`–`0.3.0` and `0.2.1` | All release gates and verification checks pass; documentation is in sync; no release-blocking issues remain. |
| 1.1.0 | P3 | [Git Review Panel](details/git-review.md) (repository status, commits, branches and history, remote synchronization, conflict resolution, plus text/image diffs and item-level diffs) | The Git Review Panel is usable and item-level diffs cover structure, whole-item additions and removals, property additions and removals, and property modifications; related tests and verification pass. |

### Release rules

- Version scope follows the corresponding design/plan documents; close the items for this version when they are complete, and continue cross-version items in later versions.
- A version is frozen when its scope work and release gates are complete; this plan sets no fixed release dates.
- Before release, run automated tests and the verification checklist, add checks for the new scope, and update the user manual, design docs, developer docs, and release notes.
- At release, update the project version in `CMakeLists.txt`, the current development version in this plan, and create the version tag.
- Execute version dependencies in table order: `0.1.0` is the current implementation and becomes the baseline; `0.1.1` ships plain text and `text3D`; `0.1.2` ships game-project external packages; `0.1.3` ships the collision box and LaTeX/HTML text; `0.1.4` ships Live2D and Spine; `0.1.5` ships video color-curve nodes and the curve editor; `0.2.0` completes the remaining asset, project-browser, distribution, and image-graph tooling; `0.2.1` adds script cursor hiding and cursor locking after `0.2.0`; `0.3.0` completes export, animation, and editing ergonomics on top of the earlier versions and the `0.1.0` audio system.
- The properties added in `0.1.1` and `0.1.3`–`0.1.5` use the project-property, asset, and editing capabilities completed in `0.1.0`.
- The `0.1.4` Live2D and Spine properties depend on external runtimes that users can supply; the default build may omit these modules, while the other property patches do not depend on them.
- The `0.2.1` cursor control contains only the hide-cursor and lock-cursor switches; it does not include viewport, world, or ray coordinate conversion, custom cursor images, input rebinding, text input, or an input action system. Coordinate conversion and other input capabilities are implemented by scripts or planned separately in later releases.
- Property design covers only capabilities that require engine, renderer, decoder, or runtime support; convenience components that behavior scripts can provide directly (frame animators, billboards, buttons/inventories, and similar high-level logic) are not added to the property plan.
- The `1.1.0` Git Review Panel builds on the stable project persistence formats and property schemas of `1.0.0`; item-level diffs compare persisted JSON generically, so property components and fields added later appear when they use that format.
- The `0.1.2` external-packages feature uses the game project's own LibraryLoader submodule and package list; enabling packages in a game does not change EngineG's own dependency set.
- The `0.1.2` panel must run LibraryLoader without interactive pickers; if LibraryLoader cannot suppress a picker or cannot auto-download a selected package, that LibraryLoader limitation blocks the `0.1.2` release gate until it is fixed.

## Verification checklist

The checks below cover the current baseline; each later release adds checks for its new scope before release.

### Project and editing

- Create a project in a new folder; verify the project files and shader templates
  are created.
- Open an existing project; verify recent projects and validation results.
- Save, close, and reopen a project with unsaved-change prompts.
- Add, rename, duplicate, reparent, and delete objects; confirm root restrictions.
- Add/remove every property component and verify the Inspector round trip.
- Toggle the built-in `hidden` field on 3D and 2D objects; verify it cannot be removed, persists in project data, and the engine skips updates and rendering for ordinary hidden objects and their subtrees; a hidden camera no longer falls back to the default camera and outputs a fully transparent image to the image/post-processing pipeline.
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

### Project browser

- Single-click a file in the project browser and confirm the Inspector shows file detail mode without launching an application; single-click a folder and confirm folder metadata.
- Double-click a file and confirm scripts and JSON prefer VS Code while other files use the platform default open action; with VS Code unavailable or its launch failing, confirm scripts and JSON fall back to the default action.
- Confirm previewable images, SVG, audio clips, and videos show content plus metadata in the Inspector, while models, fonts, shaders, scripts, JSON, text, archives, and unknown files show metadata only.
- Confirm GIF previews animate and loop automatically with no stop or pause control, audio/video previews play, pause, stop, and seek by dragging the progress bar while playing or paused, only one dynamic preview plays at a time, and changing selection stops the previous playback.
- Select a broken preview file and confirm an error is shown with metadata and no other file's cached preview; loading a slow preview keeps selection, open, and drag/drop usable.
- Select an object after a file and confirm the Inspector returns to object mode; rename or delete the selected file and confirm file detail follows or clears.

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

### Cursor control (0.2.1)

- In both the editor Game preview and the standalone runtime, scripts can hide and show the cursor; while hidden, the cursor graphic is invisible but mouse position, delta, buttons, and wheel remain queryable.
- After a script locks the cursor, the cursor is hidden and confined to the window, mouse input continues as relative movement, and buttons and wheel remain available; absolute cursor coordinates are not relied on while locked.
- After the script unlocks the cursor, stops the runtime, the window loses focus, or the runtime exits, the cursor becomes visible and unlocked; the editor's Scene, 2D Layout, and stopped preview are unaffected.
- Confirm the scope adds only cursor hiding and locking, with no screen/viewport/world/ray coordinate conversion API; scripts handle coordinate processing themselves.

### External packages

- With LibraryLoader disabled, the panel list, package-name input, Add, and Delete are disabled; the game `CMakeLists.txt` has no LibraryLoader include, package load/link, or package DLL copy statements.
- Enabling LibraryLoader adds the LibraryLoader Git submodule at `external/libraryloader`; for a project that is not a Git repository or a failing Git command, the checkbox stays off and the error is shown.
- Adding a valid package name adds one row and regenerates the managed CMakeLists blocks; adding an empty, invalid, duplicate, or unknown package name fails without changing the list or CMakeLists.txt.
- Deleting a package updates both the settings and CMakeLists.txt; deleting the last package keeps LibraryLoader enabled with an empty package list.
- Building a configured project loads the selected packages and links them to both the game and runtime targets; a game and its runtime module can use the package's headers and libraries, and package DLLs are available next to both outputs.
- Loading packages and configuring/building the game never opens a LibraryLoader directory picker; failures appear in the panel and build log instead.
- Disabling LibraryLoader removes LibraryLoader usage from CMakeLists.txt and detaches the submodule registration while keeping the `external/libraryloader` working directory and Git metadata; re-enabling reuses it without requiring a new clone.
- Existing projects without `externalPackages` open with LibraryLoader disabled and no package list; enabling and disabling does not affect unrelated CMake commands or other submodules.

### Text properties

- Add `text` to a 2D object, edit text, font, size (pt), color, alignment, line spacing, and maximum width, and verify the text wraps automatically to the `Transform2D` width, the font size does not scale with the window or preview, and the Inspector round trip and 2D preview update; 2D primary-content exclusivity still reports a validation error.
- Add `text3D` to a 3D object and verify line breaks, automatic wrapping, alignment, font fallback, and billboard rendering in the Scene preview; style edits rebuild the mesh.
- Missing font paths, paths outside `Assets/Fonts/`, non-`.ttf`/`.otf` extensions, and non-positive font sizes fail validation; an empty font uses the shared default font.
- Generate code for a project containing text properties and confirm generated classes use `TextProp` / `Text3DProp` fields; run `text_tests` and `editor_data_tests`.

## Release notes

### 0.1.1

- Added the 2D plain text property `text` and the 3D text property `text3D`, sharing font loading, Unicode layout, missing-glyph fallback, and the glyph atlas.
- Editor Inspector, project JSON, validation, code generation, and 2D/3D previews now support text properties.
- Added the `text_tests` text unit tests and extended editor data and code-generation tests; documentation is updated.
- A hidden camera no longer falls back to the default camera and outputs a fully transparent image to the image/post-processing pipeline; raster, ray-tracing, and image-graph paths behave consistently.

## Working notes

- Build and runtime artifacts are disposable: `Generated/` is owned by the code
  generator and `Bin/` is owned by the build.
- A new Start/Build cycle should not require manually deleting old generated
  class files; stale-file scanning and manifest checks are part of the expected
  workflow.
- Keep UI labels and manual instructions in sync with the implementation. The
  bilingual [Editor User Manual](../help/use/editor-manual.md) is the primary
  end-user reference for editor workflows.
