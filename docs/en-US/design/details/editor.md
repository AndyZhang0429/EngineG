# EngineG Editor Design

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/editor.md)
> Status: v4 draft (updated 2026-12-28). v4 supersedes v3.
> Code documentation: [src/editor](../../help/develop/src/editor/README.md)
> Related: [Development Plan](../plan.md) · [Editor Functional Design](editor-function.md) · [Editor UI](editor-ui.md) · [Git Review Panel](git-review.md)

## Overview

The editor is the code-generation-based authoring tool for EngineG projects: it edits objects and engine state, manages scripts, connects cameras and canvases through the Pipeline graph, previews the result, and generates a runtime project that can be compiled with the bundled SDK.

## Design Details

- Project source of truth and generated artifacts are separated; the editor maintains the source of truth and the code generator maintains generated artifacts.
- The editor builds projects with the engine library and SDK shipped with the editor.
- Preview, build, and run inside the editor operate on the generated runtime project; builds and runs execute as background tasks.
- The editor uses a docked interface; Scene, Game, and 2D Layout share project objects and selection.
- Implemented systems such as skeletal animation and scripts integrate through the generated contract; project properties, engine composition, and project export/import are adopted in planned stages.

### 1. Summary of decisions

The editor is still **code-generation based**. A project consists of three
parts:

```mermaid
flowchart TB
    objects["Objects/<br/>engine.json (engine state) + &lt;id&gt;.json (objects)"]
    data["data.json<br/>project properties: name / target; engine.graphics.window window defaults, engine.audio audio defaults, engine.logic logic frame rate"]
    scripts["Scripts/<br/>behavior script sources (compile time only; not copied to the runtime)"]
    assets["Assets/<br/>runtime assets: Images / Models / Shaders / …"]
    edit(["Editor editing"])

    objects --> edit
    data --> edit
    scripts --> edit
    edit --> generated["Generated/<br/>Classes/&lt;Class&gt;.cpp + EngineState.cpp + main.cpp"]
    generated -->|"compile with the SDK (engineg.dll)"| bin["Bin/<br/>Demo.exe + engineg.dll + runtime DLLs"]
    assets -.->|"used at runtime"| bin
```

- There is no Scene class, no scene file, and no `Scene_Main`. All objects and
  engine state (roots, pipes) live in `Objects/`; project properties
  (name/target) and engine properties (`engine.graphics.window`, `engine.audio`, `engine.logic`)
  live in the root `data.json`. Engine properties belong to `Engine`; see
  [Project Properties and Engine Composition](project-properties.md).
- Each object generates one class (3D `BasicObject`, 2D `BasicObject2D`), and
  `EngineState` holds all object instances and `GraphicPipe` objects.
- Scripts live in the root `Scripts/` directory (not under `Assets/`, and not
  copied to the runtime); 3D scripts derive from `MonoBehavior`, and 2D scripts
  derive from `MonoBehavior2D`.
- Models support `.egm` and **non-egm** import (glTF/FBX/OBJ/PMX, and so on).
  The engine side already implements Assimp-path skeletons, skinning, and
  animation, `AnimatorProp`, and skinned rendering; editor import and preview
  integration will follow.
- The editor preview does not run scripts; building and running executes
  `Bin/<target>.exe`.
- Projects do not depend on the EngineG source tree and compile with the SDK
  bundled with the editor. ZIP export and import are planned and not yet
  implemented; import is designed to always create a new project in a new folder.
- Both the editor and generated programs use only `Assets/` at runtime.
  `Scripts/` is compiled into the executable and not copied to the runtime. The
  runtime distribution consists of `Bin/` and `Assets/` with their relative
  layout preserved; `Scripts/` remains part of the project sources for saving
  and export.
- The editor **opens no project by default** and shows the Welcome panel at
  startup; build, preview, and run are disabled while no project is open.

### 2. Current engine state (design constraints)

| Current state | Effect on the editor |
| --- | --- |
| `Engine` accepts a 3D root and a 2D root; `BasicObject`/`BasicObject2D` are the two object base classes | A project needs one 3D root and one 2D root; objects are generated in two groups by world |
| 2D: `Transform2D`, `Rect2DProp`, `CanvasProp`; `GraphicPipe` binds a 3D camera and a 2D canvas | `Objects/` records objects; `EngineState` generates pipe members and bindings; the editor edits them in the Pipeline panel |
| Image pipes have one input and one output and no fixed resolution; a canvas exposes `actualWidth/Height` (two integers), and camera IO receives `targetWidth/Height`, connected through `propertyPipes` | Validate port types, single connections, and required inputs, and topologically sort by dynamic image edges |
| A single mapping logic graph (`PipelineMappingGraph`) is handed to the renderer; nodes only reference existing cameras and canvases | The editor preview and the generated runtime both pass in the same graph; cameras are not created dynamically |
| The camera's `rayTracing`/`rayTracingSupersampling`/`raytracingShader` fields are per camera (supersampling is a **positive integer**: 1 = off, 2 = 2×2); the engine renders per camera and can mix rasterization and ray tracing; supersampling is passed to the shader as a push constant on that camera's ray-tracing dispatch; ray tracing can use the `shader` compute SPIR-V named in a JSON config instead of the built-in `rt.comp.spv`, while rasterization still uses the object's own shader | Supersampling must be an integer >= 1; an empty `raytracingShader` uses the built-in shader, and a non-empty value must be a JSON under `Assets/Shaders/` that declares a `shader` compute file |
| Cameras have per-camera `skyboxMode`/`skybox`/`skyboxTime`/`skyboxVariant`/`clearColor` fields; `Assets/Skyboxes/` stores cubemaps and custom skybox definitions; the engine draws the background per camera, and the image-tool path preserves the camera image's alpha | The Inspector provides a Skybox group, Clear Color, the JSON path, and two int32 shader parameters; validation, code generation, and F2 reference updates are wired in; see [Skybox and Camera Background Design](skybox.md) |
| `MonoBehavior`/`MonoBehavior2D` implement `onInit/onStart/onUpdate/onReversedUpdate/onRender/onReversedRender/onDestroy`; `Engine` owns attach → init → start → destroy → detach; `onInit` is called before the window and Vulkan are created | Generated classes only register behaviors; scripts prepare meshes/clips in `onInit` (do not call `Engine` methods that depend on `Impl`), handle pre-first-frame work in `onStart`, and clean up inside the engine destructor in `onDestroy` |
| `Engine::update(dt)` locks `sceneMutex_` and drives 3D+2D; `render()` runs `onRender` and collects draws inside the lock, then releases it | The editor is single-threaded; generated projects keep the two-thread model of `src/test/main.cpp` |
| `engineg` has been changed to SHARED (`engineg.dll`), but `ENGINEG_API` exports and SDK install/export are still missing; resource lookup searches upward from cwd for `assets/...` | Interface exports and SDK packaging are still needed, along with an asset root setting (`Assets/`) |
| The Assimp path already loads skeletons, skinning, and embedded clips; `Mesh` contains `skeleton/clips/influenceOffsets/influences/revision`; `AnimatorProp`, `AnimationRuntime`, raster GPU skinning (including OIT), ray-tracing CPU skinning, and the default `mesh_skin.vert.spv` are implemented; `.egm` skeleton/animation blocks and editor/SDK integration are not | The editor needs to read model clips, preview `AnimatorProp`, and validate `skinVertex`; `.egm` animation comes later |
| `AnimatorProp` fields: `clip` (empty = rest pose), `speed` (float), `loop`, `autoplay`; read-only `time()/duration()/playing()/finished()`; controls `play()/pause()/stop()/seek()`, which take effect at the next animation step | The Inspector and preview integrate accordingly; generated code writes only the control fields, never runtime state |
| For each 3D object, `Engine::update` advances animation after that object's `onUpdate` and before its children; changes made in `onReversedUpdate`/`onRender` take effect on the next step; animators bind lazily by `Mesh` revision | The single-threaded editor preview can rely on automatic engine advancement; do not sample animation yourself |
| `Engine` already has `window()`/`root2D()`/`renderContext()`/`setUiOverlay()`/`reloadSceneAssets()`/`setSceneRoots()`/`setPreviewCamera()`/`setPaused()` and `setImageAssetRoot()` for project image lookup; the SDK-level `engineg::setAssetRoot` and exports are still missing | The editor already hosts the ImGui overlay and uses the preview/resource integration points above; the SDK and its asset-root entry point remain |
| `Engine` has no public `updateScene` or locking interface | Scripts cannot modify the object tree from side threads; the editor is single-threaded with no concurrency |
| The repository root `scripts/` is Python; `src/test/scripts/` holds pre-editor scripts | Project scripts are fixed at the root `Scripts/`, not in the runtime `Assets/` |

### 3. Project model (source of truth)

- A folder is a project root when both `data.json` and `Objects/engine.json`
  exist.
- **No scene concept**: there are no scene files, no Scene class, and no scene
  switching; a project is a set of objects plus engine state.
- Root `data.json`: `format/version/name/target` plus engine properties `engine`
  (`graphics.window`: default window position, size, title, and resizability;
  `audio`: startup master volume and mute), format version 2 (the
  v1 top-level `window` is migrated automatically on read).
- `Objects/engine.json`: `format/version/roots{world3D,ui2D}/pipes[]`, format
  version 1; `pipes` defines only pipe resources (id, size, **no name**) and
  **stores no bindings**.
- `Objects/<id>.json`:
  `id/name/class/world/parent/children/transform/transform2D/props/behavior`.
- `roots` points to one 3D root and one 2D root; `children` determines order; a
  root object has `parent=0`.
- **No `kind`**: `props` is a property collection
  (`mesh/shader/camera/light/graphicPipeInput/animator/rect/canvas` and other
  keys), and an object's capabilities are determined by its props; `behavior` is
  an array of script paths (for example `Scripts/CameraOrbit`); `class` is the
  required object class name.
- Models can contain skeletons, skinning, and animation clips; the Assimp path
  supports them today (non-egm), while `.egm` skeleton/animation blocks come
  later. The importer copies files to `Assets/Models/` and does not force
  conversion to `.egm`.
- **Binding direction: cameras and canvases reference pipes**:
  `graphicPipeInput.pipe` on camera props and `canvas.pipe` on canvas props
  point to pipe ids; each camera/canvas has at most one pipe, and each pipe is
  referenced by at most one camera and one canvas.
- See
  [Project Structure Design](project-structure.md#2-objects-objects-and-engine-state-source-of-truth)
  §2 for the detailed schema.

#### 3.1 Sources of truth and generated artifacts

| Path | Owner | Editable by hand | Committed |
| --- | --- | --- | --- |
| `data.json`, `Objects/engine.json`, `Objects/<id>.json` | Editor | Not recommended | Yes |
| `Assets/**` (Images/Models/Shaders/…) | User | **Yes** | Yes |
| `Scripts/**` | User | **Yes** | Yes |
| `Generated/**` | Generator | **No** | Ignored per `.gitignore`; excluded from the export (regenerated on import) |
| `CMakeLists.txt`, `.gitignore` | Generated once by the editor | Editable | Yes |
| `Bin/**` | Build | — | No (not exported) |

Local editor state such as the layout and recent projects is stored in
`%APPDATA%/EngineG/editor.json` so it does not pollute the project structure;
the interface language is also stored in that file's `uiLanguage` field. See
[Editor Localization (Strings)](editor-localization.md) for the JSON layout of interface
strings, the `Strings` interface, and the process for adding a language.

### 4. Editor architecture

#### 4.1 Modules

```mermaid
flowchart TB
    editor["engineg_editor (ImGui)"]
    editor --> core["Editor.cpp / Editor.hpp / EditorShared.hpp<br/>main loop, project lifecycle, shared utilities"]
    editor --> panels["panels/<br/>Objects / Inspector / Project / Scene / Game / 2D Layout / Modals"]
    editor --> build["build/<br/>BuildJob (shared async state), EditorBuild (background build, CMake, build modal)"]
    editor --> runtime["runtime/<br/>EditorRuntime (runtime module lifecycle)"]
    editor --> preview["preview/<br/>PreviewWorld, GamePreviewWorld, EditorPreview (view switching and editor camera)"]
    editor --> project["project/<br/>Objects/ read, write, and validation"]
    editor --> codegen["codegen/<br/>CodeGenerator + EditorCodegen (editor incremental generation service)"]
```

The repository's `src/` tree is the source of truth for the full source layout.

#### 4.2 Code generation and SDK

- The editor invokes the built-in `engineg_codegen` (statically linked) to read
  `Objects/` and write `Generated/`.
- The editor process itself links `engineg.dll` from the distribution; projects
  compile against the same SDK (see
  [Project Structure Design](project-structure.md#5-editor-distribution-and-sdk-enginegdll)
  §5).
- The editor does not read the EngineG source tree; the SDK path is derived from
  the editor's own installation directory and can be overridden in settings.

#### 4.3 Threads

- **Editor UI / render main thread**:

  UI edits to preview objects happen between `update` and `render`; there is no
  concurrency.
- **Background build thread**: **Build** and **Start** move code generation
  (from a project snapshot) and CMake onto a background thread, synchronizing
  with the main thread through atomic stage and completion flags; the main
  thread only polls results, shows the build modal, and switches engine roots.
- **Runtime module loading**: the editor loads the generated runtime module on
  the main thread, creates the `EngineState`, and completes the behavior
  lifecycle and root switch, so the render thread never concurrently accesses
  the object tree used by the runtime.
- **Generated projects: two threads by default** (aligned with
  `src/test/main.cpp`): the logic thread steps at a fixed `1 / frameRate`
  interval from `engine.logic.frameRate` and pumps window events on every pass,
  and the render thread calls `render()`; `Engine` protects
  internal state with `sceneMutex_`.
- The editor no longer issues `updateScene`: the engine exposes no public
  locking entry; scripts may modify objects and properties only on engine
  callback threads; if background computation is needed, queue the results for
  application in `onUpdate`.
- A script's `onInit` is called early in `Engine` construction, before the
  window and Vulkan are created (prepare meshes/clips there, but do not call
  `Engine` methods that depend on `Impl`); `onStart` and `onDestroy` run on the
  `Engine` construction and destruction threads; `onUpdate`/`onReversedUpdate`
  run on the logic thread; `onRender`/`onReversedRender` run on the render
  thread.

#### 4.4 Engine composition and project properties

- `Engine` consists of a **graphics part** (window, Vulkan, rendering, graphics
  resources) and an **audio part** (OpenAL Soft, decoding, sources, acoustics,
  EFX); both share the `EngineState` object tree and behavior lifecycle.
- Engine properties `EngineProperties` are held by `Engine` at construction
  (`engine.properties()` is read-only) and split into `graphics` (default window
  position, size, title, resizability) and `audio` (startup master volume,
  mute); global audio settings and the node graph live in `Objects/engine.json`
  under `audioPipeline` / `audioTools` / `audioLinks`.
- The generator turns `data.json.engine` into `Generated/EngineProperties.hpp`,
  and the generated `main.cpp` passes it to `Engine`; nothing reads `data.json`
  at runtime.
- The embedded Scene/static Game preview `Engine` does not use the project's
  default window position and size; it uses editor preview properties and does
  not play audio. Sound is produced only while a game test is running. Only the
  built program uses project properties.
- See [Project Properties and Engine Composition](project-properties.md) for the
  data schema, v1→v2 migration, and the interfaces and lifecycle of the two
  `Engine` parts.

### 5. Editor interface

#### 5.1 Panels

| Panel | Responsibilities |
| --- | --- |
| `ObjectsPanel` | Two trees, 3D and 2D; the context menu adds valid children to the current object (3D: Empty/Mesh/Camera/Light; 2D: Empty/Rect/Canvas; the Camera preset carries both `camera` and `graphicPipeInput`); rename, duplicate, delete, and drag to reparent; **no scene and no kind nodes**; the add-preset drop-down at the top is gone. |
| `InspectorPanel` | Name, class name, world, Transform, or Transform2D; **Unity-style collapsible component blocks with fields indented under each component**; **Transform is built in and cannot be removed**; **Add Property...** adds or removes mesh/shader/camera/light/graphicPipeInput/animator/rect/canvas for the world; every property block has a **Remove** button; accepts Mesh Source and Shader Config drops from the Files panel; the model's skeleton/clip list; Animator (clip may be empty; speed/loop/autoplay); **behavior path list** (Attach Script... / Remove / Up / Down; accepts dropped .hpp); script fields are not shown. |
| `ScenePanel` / `GamePanel` | Scene editing and game view in the central area; when both are visible, both render at once; **Start**/**Stop** in the Game panel run the real generated code and scripts. |
| `Layout2DPanel` | Separate 2D Layout view; **Edit frame** defaults to square (1:1) and its aspect can be switched; drag or resize 2D objects directly; the runtime window aspect is independent of the edit frame. |
| `PipelineGraphPanel` | Visual pipeline graph: camera, canvas, and **Invert**/**Blend**/**Split**/**Copy**/**Color**/**Value**/**Image** tool nodes; Properties and IO are two rounded rectangles with inputs on the left and outputs on the right; ports have image/int types and are single-input/single-output; image pipes have no fixed size; right-click a pipe to cut it, and right-click empty space to open a menu for creating nodes and editing parameters; the top bar reports cameras that are hidden because they lack `graphicPipeInput` and offers a one-click fix; the mapping graph is handed to the renderer in preview and at runtime. |
| `FileBrowserPanel` | Browses the project's `Assets/` and `Scripts/` file trees; drag files onto Mesh/Shader/Image path fields, or onto the Inspector's Behaviors section to attach a `.hpp` script; single-click to select, `F2` renames a file or folder (project references are updated, script `.hpp`/`.cpp` class names and behaviors stay in sync, required directories are protected, and duplicate names are rejected); **View → Files** / `Ctrl+6`. |
| `AssetsPanel` | Browses `Assets/`: Images, Models, Shaders, and so on (runtime assets); imports non-egm models (copies the model and its dependencies to `Assets/Models/` and reads the skeleton/animation list); image import copies into Images. |
| `ScriptsPanel` | Recursively lists `Scripts/**/*.hpp` (3D, 2D, and unknown classification; missing-.cpp hints; reference count); creates 3D/2D script templates, deletes scripts (removing object references), and attaches scripts to the current selection; not stored under `Assets/`. |
| `ProjectPanel` | `data.json` name/target and engine properties (`engine.graphics.window` default window position, size, title, and resizability; `engine.audio` `masterVolume/muted`; `engine.logic.frameRate`), plus a summary of `engine.json` roots/pipes; validation and status; the **Build** entry point; Build and code generation run in asynchronous modals, with no Build log panel. |
| `ConsolePanel` | Code generator, CMake, and runtime output. |
| `CodePanel` | Read-only preview of the selected object's `Generated/Classes/<Class>.cpp` or `EngineState`. |
| `WelcomePanel` | New Project, Open Project, Import archive, Recent Projects. |
| `StatsPanel` | 3D/2D object count, camera/canvas/pipe count, frame time. |

The Git Review Panel planned for `1.1.0` provides repository status, changes, commit, and history entry points in the panel area, and read-only text/image diffs, item-level diffs, and a conflict merge view in the central dock; see [Git Review Panel](git-review.md) for its coordination rules with editor state.

The planned audio/video export adds a **Preview (Default) / Export (Default)** drop-down at the top-right of each Camera and Recorder property block to switch the configuration set being edited; the drop-down does not affect which set preview or export uses. See [Audio/Video Export Design](audio-video-export.md).

**No project open by default**: the editor shows only the Welcome panel at
startup (new, open, import, recent); while no project is open, the Objects,
Inspector, Preview, Project, Console, and Code panels are disabled, as are
build, run, and export. The project directory is not created before a new
project is created; import creates a new project in a new folder as described in
§9.

#### 5.2 Editing and undo

Commands are snapshot-based, write `Objects/`, and update the preview:

| Operation | Command |
| --- | --- |
| Edit the transform, `Transform2D`, or properties | `SetTransformCommand` / `SetPropertyCommand` |
| Add or remove props | `AddPropCommand` / `RemovePropCommand` |
| Create or delete objects (including subtrees and child order) | `CreateObjectCommand` / `DestroyObjectCommand` |
| Reparent, reorder among siblings, rename, or change the class name | `ReparentCommand` / `ReorderCommand` / `RenameCommand` / `SetClassCommand` |
| Attach, remove, or reorder scripts (behavior path array) | `AttachBehaviorCommand` / `DetachBehaviorCommand` / `ReorderBehaviorsCommand` |
| Create, delete, or edit pipe definitions | `CreatePipeCommand` / `DeletePipeCommand` / `SetPipeCommand` |
| Bind a camera or canvas to a pipe (writes `props.graphicPipeInput.pipe` / `props.canvas.pipe`) | `SetObjectPipeCommand` |
| Change project and engine properties (`data.json` `name/target/engine.graphics.window/engine.audio/engine.logic`) | `SetProjectCommand` |
| Change engine state (pipes and so on outside roots) | `SetEngineStateCommand` |

- Root objects cannot be deleted, and their parent cannot be changed; before
  deleting a pipe, clear `props.graphicPipeInput.pipe` / `props.canvas.pipe` on
  the cameras/canvases that reference it.
- Dragged numeric values commit once in `IsItemDeactivatedAfterEdit`.
- The save point is determined by comparing the current `CommandStack` cursor
  with the cursor at save time.
- Undo and redo do not trigger code generation or a build.

#### 5.3 Saving and validation

- Saving writes `data.json`, `Objects/engine.json`, and each object's
  `<id>.json`: write `.tmp`, then replace; deleting an object also deletes its
  file.
- Editor validation (the same rules as the generator): roots and parent-child
  consistency, id matching the file name, unique class names, world matching
  props, valid prop keys, existing behavior scripts with matching base classes,
  binding direction and pipe uniqueness (references live on camera/canvas
  props), and valid pipe references.
- Animation validation: warn when the object with `animator` has no `mesh`; an
  empty `clip` is valid (rest pose); warn when a non-empty `clip` is not in the
  model's clip list (a script may inject clips in `onInit`); warn when the model
  has no skeleton or animation; warn when the shader used by a skinned mesh
  lacks a usable `skinVertex`.
- Validation failures block the build; errors and locations are listed in the
  Project panel.
- Warnings cover duplicate z in the same 2D group, unbound pipes, cameras
  without a bound canvas, `mesh` without `shader`, `graphicPipeInput` without
  `camera`, and missing `raytracingShader` configs or compute files.

### 6. Code generation (summary)

See [Code Generation Specification](codegen-spec.md) for the full contract.

- Each object generates `Generated/Classes/<Class>.hpp/.cpp`; the class name
  equals the file name and is unique within the project.
- 3D classes derive from `BasicObject`; 2D non-root classes derive from
  `BasicObject2D`, and the 2D root derives from `Root2D`.
- An object class's base classes are determined by `props`: `mesh`→`MeshProp`,
  `shader`→`ShaderProp`, `camera`→`CameraProp`, `light`→`LightProp`,
  `graphicPipeInput`→`GraphicPipeInputProp`, `animator`→`AnimatorProp`,
  `rect`→`Rect2DProp`, `canvas`→`CanvasProp`; there is no `kind`.
- The `behavior` path list is mixed in via `MonoBehavior`/`MonoBehavior2D`; when
  any behavior is present, generate four `using` declarations and the
  `destroyBehaviors()` destructor; the constructor only calls `setOwner` and
  `registerBehavior`; `onInit` is not generated—scripts override it themselves
  and `Engine` calls it during construction.
- `props.animator` generates an `AnimatorProp` member; the generator writes only
  `clip/speed/loop/autoplay` (defaults `""/1.0/true/true`) and never
  `time/duration/playing/finished`, and it does not choose a clip automatically;
  the engine advances animation.
- `Generated/EngineState` holds all object and pipe members, assembles
  `const_children`, and binds `camera.pipe` / `canvas.canvas.pipe` from the pipe
  ids in camera/canvas props; it exposes `root3D()` and `root2D()`; there is
  **no Scene class**.
- **Planned project-properties generation**: `Generated/EngineProperties.hpp`
  (from `data.json.engine`) and the matching `Generated/main.cpp` changes. The
  target `main.cpp` locates the exe's `Bin/` → project root → `Assets`, calls
  `engineg::setAssetRoot`, then constructs `EngineState` and an `Engine` carrying
  `projectEngineProperties()` (initializing the graphics and audio parts), and
  starts the logic/render threads.
- Generated files can be rebuilt as a whole; `.manifest.json` records ownership.

### 7. Preview

#### 7.1 Modes

| Mode | Content | Camera |
| --- | --- | --- |
| **Scene preview** | 3D objects from `Objects/` (by props, excluding project cameras) plus the editor's free camera; no 2D; always uses the SDK default shaders (the default `mesh.json` includes `skinVertex`) | Editor camera |
| **Runtime preview** | Project 3D (including cameras), project 2D (rect/canvas), and pipes; uses the project's `Assets/Shaders` | Project camera |

- Scene, Game, and 2D Layout are splittable, dockable panels in the central Dock
  area; they dock as tabs by default, and dragging them into separate panes lets
  Scene and Game appear at the same time.
- Scene alone uses the scene preview world and the editor camera; when Scene and
  Game are both visible they share the Game preview/runtime world: Scene keeps
  the editor camera while Game uses the project or runtime camera, without
  overwriting each other.
- Preview does not run scripts; **Start** in the Game panel asynchronously
  builds and loads the generated project's runtime module, actually running the
  generated classes and the scripts in `Scripts/`; **Stop** destroys the runtime
  and returns to preview. Build progress appears in a separate modal.
- While the game is stopped, the preview does not execute project scripts;
  `AnimatorProp` is still advanced by the engine update and can be inspected and
  controlled in the Inspector.
- Scene preview alone uses the SDK default shaders; running and the shared Game
  world use the project's `Assets/Shaders`; skinning requires a shader config
  with a usable `skinVertex` (the default template includes it).
- In a running Game, 2D and canvases are mapped to the Game panel through
  `Engine::setContentViewport`; Scene and 2D Layout do not show runtime 2D UI.
- Split dual views currently rely on multiple cameras in the same scene;
  multi-camera ray tracing and transparent OIT remain the existing single-camera
  paths and can be enhanced separately later.

#### 7.2 Preview world and assets

- At startup, create stable preview roots `root3D` and `root2D` plus a
  persistent `EditorCamera`; `Engine` is constructed once and the root pointers
  never change.
- Open project: set the asset root to `<Project>/Assets`; clear and rebuild the
  preview roots' children and pipes; call `Engine::reloadSceneAssets()` (clear
  the mesh cache, reload textures and descriptor sets).
- Preview objects use generic editor-side prototypes
  (`PreviewGroup3D`/`PreviewMesh3D`/`PreviewCamera3D`/`PreviewLight3D`;
  `PreviewGroup2D`/`PreviewRect2D`/`PreviewCanvas2D`), with no generated classes
  and no scripts; a `PreviewMesh3D` with `animator` carries an `AnimatorProp`
  and can play clips embedded in the model.
- In a stopped Game/Scene preview, all project cameras are forced to
  rasterization and **Ray tracing** is not enabled; only after **Start** loads
  the generated runtime do runtime cameras ray trace according to the project's
  **Ray tracing** setting.
- Preview objects, pipes, and the editor camera must outlive `Engine`.
- Preview does not modify `Objects/` and does not save automatically.
- Scene preview and runtime preview use different shader sets: the engine must
  support resolving both the "SDK default shader set" and the "project
  `Assets/Shaders`" set (switching or rebuilding resources when the mode
  changes); v4 has no shader hot reload, so shader changes in runtime preview
  require reopening the project or waiting for asset reload support.

#### 7.3 Input

- The Scene window toolbar offers **View**, **Move**, **Rotate**, and **Scale**
  (the top Tools menu has been removed); Move and Rotate use world axes, Scale
  uses the object's local axes, and the three axes keep Unity's red/green/blue
  style; Move has three axis arrows and three perspective plane handles, Scale
  has three axis boxes, three perspective plane scale handles, and a center
  uniform-scale box, and Rotate has three rotation rings; tool dragging is
  computed from camera rays and screen projection.
- Right-drag to look, WASD/QE to move, middle-drag to pan, and the wheel to zoom
  (scene preview); left-drag outside a gizmo orbits the camera (whether or not
  an object is selected); clicking a mesh object (or a light/camera icon) in the
  scene selects it, clicking empty space deselects, and Esc also deselects; mesh
  picking intersects the camera ray with model triangles and selects the nearest
  hit.
- A selected 3D object draws a thin, semi-transparent orange world-space
  bounding-box highlight (if the selected object is a Group, merge the bounds of
  all meshes in its subtree); a selected light or camera draws a highlight ring
  around its scene icon.
- The camera does not move while ImGui captures input; runtime preview offers no
  free camera.
- Input is maintained by engine callbacks; the ImGui backend callback chain is
  installed after Engine.

#### 7.4 Animation preview

- After a model is imported, the editor reads skeleton and clip names from
  `Mesh::skeleton` / `Mesh::clips` for the Inspector's clip drop-down; `.egm`
  has no skeleton/animation data yet (a hint is shown).
- An added `animator` prop defaults to `clip=""`, `speed=1.0`, `loop=true`, and
  `autoplay=true`; an empty clip shows the rest pose, and the editor does not
  select the first clip automatically.
- Preview objects are advanced by the engine's `Engine::update`, which drives
  their `AnimatorProp`; the Inspector edits clip/speed/loop/autoplay and offers
  playback controls (play/pause/stop/seek) plus read-only
  `time()/duration()/playing()/finished()`; there is no timeline or keyframe
  editing.
- Preview does not execute scripts, so models loaded dynamically or clips
  generated dynamically in `onInit` do not appear; they appear only when the
  project is built and run.
- The SDK default shaders used by scene preview include skinning variants;
  runtime preview uses the project's `Assets/Shaders`, and if the config lacks a
  usable `skinVertex`, skinned meshes fall back to the bind pose with a warning
  (see
  [Skeletal Animation System Design (Engine Side)](skeletal-animation.md)).

### 8. Build, run, and SDK

- The editor distribution provides an SDK: `engineg.dll` (DLL only, no import
  library), headers, `EngineGConfig.cmake`, and default assets; **CMake, gcc,
  and glslc are not bundled**.
- A project's `CMakeLists.txt` uses `find_package(EngineG CONFIG REQUIRED)` and
  `engineg_add_project(<target>)`, with no EngineG source tree.
- Build flow:

- Build intermediates live in `Bin/build`; the final exe and
  `engineg.dll`/dependencies live in `Bin/`; `Bin/` is not exported; the build
  target recursively compiles `Generated/**/*.cpp` and `Scripts/**/*.cpp`, and
  `Scripts/` serves only as a source and include root and is not copied to
  `Bin/`.
- Run `Bin/<target>.exe`; the generated program locates `Assets` from the exe
  path (same directory first, otherwise the parent directory, to support both
  the `Bin/` layout and a runtime package layout) and does not depend on the
  editor's current working directory.
- Built-in ray tracing uses a compute shader: when the device supports Vulkan
  1.2 and `VK_KHR_acceleration_structure`/`VK_KHR_ray_query`, use BLAS/TLAS +
  ray query hardware traversal (`rt_hw.comp.spv`); otherwise fall back to
  software triangle intersection in `rt.comp.spv`. The current hardware path
  rebuilds acceleration structures every frame; custom RT compute shaders still
  run through their own pipelines.
- Game packaging: **Project → Package Game (To...)** asks for an existing empty
  folder outside the project; it runs full code generation and a build, then
  copies `<target>.exe`, the runtime DLLs from `Bin/` (excluding
  `<target>Runtime`), and `Assets/` into the destination; the destination folder
  is directly runnable and contains no editor, CMake, compiler, `Generated/`,
  `Scripts/`, or `Objects/`; there is no single-file packaging.
- The target toolchain must match the SDK's `engineg.dll` (C++17, the same MinGW
  version and runtime library); the editor validates this before building and
  reports an error.
- CMake, gcc, and glslc come from local installations and their paths are set in
  editor settings; they are currently neither bundled nor downloaded
  automatically.
- Release-phase automatic acquisition (to be implemented; see
  [Project Structure Design](project-structure.md#54-release-phase-automatic-tool-acquisition-future)
  §5.4): choose a local mirror by region/language, fall back to a
  fastgit.cc-like proxy on failure, then to GitHub; pin a version for each tool
  and verify checksums or signatures, installing into the editor tool cache.
- Default shaders are copied into `Assets/Shaders` when a project is created
  (including `mesh.json`'s `skinVertex` and `mesh_skin.vert.spv`); if the user
  edits shader sources, the build regenerates `.spv` with the system glslc; the
  default skinning variant is compiled with `-DSKINNING=1` per the engine
  convention.
- ImGui is provided through LibraryLoader's `imgui` package (docking branch;
  backend sources are installed with the package under `imgui/backends`); the
  editor build switch `ENGINEG_BUILD_EDITOR` defaults to ON.

### 9. Export and import archives

> Status: planned target design (not yet implemented). The current editor supports **Project → Package Game (To...)** but not project archive export/import.

- The menu items are **File → Export Project...** / **Import Project...**; the
  export file name is `<ProjectName>.engineg.zip`.
- Before export, save `data.json`, `Objects/`, `Assets/`, and `Scripts/`.
- Export contents: `Assets/**`, `Scripts/**`, `Objects/**`, and `data.json`;
  **not included** are `Bin/`, `Generated/`, `CMakeLists.txt`, `.gitignore`, and
  the SDK; `Scripts/**` is project source, so it goes into the archive but not
  into the runtime copy.
- Import: extract to a temporary directory → validate (no absolute paths, `..`,
  or symlinks; validate the format/version of `data.json` and
  `Objects/engine.json`) → **choose a new empty folder for the new project** (do
  not overwrite or merge into an existing project) → move files in → open the
  project (load the Objects data, validate, regenerate `Generated/`,
  `CMakeLists.txt`, and `.gitignore`; `Scripts/` may be empty and is created
  empty if missing).
- Import does not execute scripts or executables; the user confirms before
  building or running.
- ZIP uses zlib; the temporary archive is written and then atomically replaced;
  the SDK is not included.

### 10. Scripts (summary)

- Project scripts are fixed at the root `Scripts/` directory (compile-time
  sources, not placed under `Assets/` and not copied to the runtime); pre-editor
  samples live in `src/test/scripts/`; the repository root `scripts/` holds only
  Python tools.
- 3D scripts derive from `MonoBehavior` and 2D scripts from `MonoBehavior2D`;
  generated classes mix in scripts by `behavior` path through
  `registerProperty`.
- `onInit` runs early in `Engine` construction, before the window and Vulkan are
  created (prepare meshes/clips there, but do not call `Engine` methods that
  depend on `Impl`); `onStart` runs before the first frame; `onDestroy` runs
  inside the `Engine` destructor; `onUpdate/onRender` and the post-order
  `onReversedUpdate/onReversedRender` follow tree traversal; the lifecycle is
  owned by `Engine`.
- Scripts do not run in the editor preview; generated projects use two threads
  by default.
- See [Script Design](script.md) for the full rules.

### 11. ImGui integration

- ImGui is downloaded and compiled through LibraryLoader's `imgui` package
  (`IMGUI_DOCKING=ON` selects the docking branch); the app compiles only the
  GLFW/Vulkan backend sources it needs, and `ENGINEG_BUILD_EDITOR` defaults to
  ON.
- Initialization order: preview roots and `Engine` (window, Vulkan) → ImGui
  context → GLFW backend → descriptor pool → Vulkan backend (RenderPass = engine
  composite pass).
- The overlay is drawn after the composite pass's `drawUiRects`; it covers both
  the raster and ray-tracing paths.
- Use `DockSpaceOverViewport(..., PassthruCentralNode)`.
- Fonts: first `src/editor/resources/fonts/`, then the system `msyh.ttc`, then
  the default font.
- Shutdown order: ImGui backend Shutdown → descriptor pool → `Engine`
  destruction → preview world destruction.
- Multi-viewport is disabled; IME and composition-string limitations are
  accepted.

### 12. Engine-side changes (prerequisites for the editor)

| Change | Details |
| --- | --- |
| Shared library | `engineg` is already SHARED; remaining work: export `ENGINEG_API`, SDK install/export, and `EngineGConfig.cmake` (make `EngineG::engineg` point directly at the DLL so MinGW links directly without an import library); the editor distribution ships `engineg.dll` and headers |
| Asset root | `engineg::setAssetRoot(path)` (an SDK free function); wire in model and texture lookup; keep the old cwd behavior when unset; resolve two shader sets (the SDK default and the project's) for scene preview and runtime preview |
| Project properties and engine composition (planned) | Public header `<engine/EngineProperties.hpp>`; `Engine` holds `EngineProperties`, composed of the graphics part `GraphicsSystem` and the audio part `AudioSystem`; generate `Generated/EngineProperties.hpp`; `data.json` v2 (v1 migration) — see [Project Properties and Engine Composition](project-properties.md) |
| Editor integration points | `window()`, `EngineRenderContext` + `renderContext()`, `setUiOverlay()`, `root2D()`, `reloadSceneAssets()`, `setSceneRoots()`, `setPreviewCamera()`, `setPaused()` (all implemented; the first four serve the ImGui overlay, the middle three serve Scene/Game preview switching, and `setPaused()` handles Start/Stop in the Game preview) |
| Toolchain consistency | The SDK records the MinGW/C++17/runtime library identity; the editor validates it before building |
| Animation integration (remaining editor work) | Read model skeleton/clip lists; use `AnimatorProp` on preview objects; Inspector controls and read-only runtime state display; validate `skinVertex`; package `Skeleton.hpp`/`AnimatorProp.hpp` in the SDK headers; `.egm` skeleton/animation blocks come later |
| Logging (optional) | Engine error/warning callbacks for `ConsolePanel` display |

Already present: dual-root construction, the behavior lifecycle (including
`onInit` and post-order callbacks), `update(dt)`, 2D drawing, the ray-tracing
switch, `sceneMutex_`, Assimp-path skeleton/skinning/animation with
`AnimatorProp`/`AnimationRuntime`, GPU/CPU skinning, and the default shader
skinning variant.

### 13. Milestones

| Milestone | Content | Acceptance |
| --- | --- | --- |
| P0 Data layer | `Objects/` schema, read/write and validation, Objects panel | A new project creates the required directories and files; it can be saved and reopened |
| P1 Shared library and SDK | engineg.dll, export macros, CMake config, asset root | An external project builds and runs using only the SDK |
| P2 Code generator | Objects → Generated/Classes + EngineState + main | The generated project compiles; 3D, 2D, and pipes behave correctly |
| P3 Editor shell | ImGui, preview, asset root switching | An empty project can be previewed and edited |
| P4 Editing loop | Panels, undo, pipeline, scripts, generation, build, and run | Start from an empty project, build it, and run it |
| P5 Export and import (planned) | ZIP export/import, new project | Imported on another machine into a new folder, it can be regenerated and built |
| P6 Models and animation | Non-egm import in the editor (dependency copying, skeleton/clip lists), Inspector/preview for `AnimatorProp`, `skinVertex` validation | A model with skeletal animation can be imported, generated, and run |
| P7 Polish | Model/animation Inspector, 2D handles, acceptance | See each section |
| P8 Pipeline graph (basic version complete) | Camera → GraphicPipe → Canvas node graph; image/int typed ports, two rounded areas, single input/output, arrows, right-click cut, property pipes and the mapping graph passed to the renderer | The graph matches data and validation; edits can be saved and reopened, and code is generated correctly |
| P9 Image tools (implemented) | Invert / Blend / Split / Copy and fixed-input Color / Value / Image nodes in the context menu; pipeline persistence and topological sorting; offscreen image render graph; remaining limitations: raster-only path, no thumbnails, no filtered asset picker | Tool nodes can be connected, validated, and saved; preview and runtime display processed images according to the graph |
| P10 Project properties and engine composition (planned) | `EngineProperties` public types, splitting `Engine` into graphics/audio parts, `data.json` v2 and v1 migration, `EngineProperties.hpp` generation | The generated program creates its window and audio from project properties; the two `Engine` parts work end to end; editor round-trip and migration tests pass |
| P11 Audio/video export and capability queries (planned) | Preview (Default) / Export (Default) configuration for cameras and recorders with the top-right property-block drop-down; Engine `hardwareRayTracingAvailable()` / `dlssAvailable()` queries; camera `tryHardwareRayTracing` and `dlssMode`; export-job parameters (sample rate, logic frame rate, render frame rate, simulation frames/time) and default-window-size output (see [Audio/Video Export Design](audio-video-export.md)) | Preview uses only preview configuration and export uses only export configuration; capability queries drive the UI and validation; export jobs produce audio/video files with the specified parameters and output size equal to the default window size |
| P12 Git Review Panel (planned for `1.1.0`) | Repository status, changes, commit, and history entry points; read-only text/image diffs, item-level diffs, and a conflict merge view; coordination between local Git and editor save/reload (see [Git Review Panel](git-review.md)) | Panel flows, item-level diffs (structure, whole items, property additions/removals, and property modifications), and the conflict-safe state pass acceptance |

### 14. Risks and open questions

- **Skeleton/animation scope**: the engine implements Assimp-path embedded
  clips, `AnimatorProp`, and LBS skinning; `.egm` skeleton/animation blocks and
  editor/SDK integration come later; blend trees, IK, morph targets, external
  animation files, and root motion are out of scope for now.
- **SDK toolchain**: CMake, gcc, and glslc are not bundled; release-phase
  acquisition goes regional mirror → proxy → GitHub automatically, with specific
  versions and verification still to be decided.
- **Scene preview uses default shaders while runtime preview uses project
  shaders**: the engine must support resolving two shader sets; v4 has no
  runtime-preview hot reload; the compile rules for `skinVertex` variants in
  custom shaders are still open.
- **Model import**: the coverage list for non-egm formats and the copy rules for
  dependency files (textures, and so on) must be settled before implementation;
  `.egm` skeletal animation comes after the first editor release.

## Features

- [Editor Functional Design: project management, object/property/script editing, pipeline, preview, build, and runtime integration.](editor-function.md)
- [Editor UI: docked interface, panels, menus, preferences, localization, and editing views.](editor-ui.md)
