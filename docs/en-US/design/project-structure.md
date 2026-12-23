# EngineG Project Structure Design

> Language: English (United States) · [简体中文](../../zh-CN/design/project-structure.md)
> Status: v4 draft (updated 2026-12-23). Supersedes v3.
> Related: [Project Properties and Engine Composition](project-properties.md) ·
> [Editor Design](editor-design.md) · [Code Generation Specification](codegen-spec.md) ·
> [Script Design](script-design.md) ·
> [Skeletal Animation System Design (Engine Side)](skeletal-animation-design.md) ·
> [Audio System Design](audio-design.md) · [Audio/Video Export Design](media-export-design.md)
> Changes in this version: **no scene concept**; objects and engine state live under
> `Objects/`; `Generated/` holds generated code; `Scripts/` holds scripts (separate
> from the runtime `Assets/`); the editor bundles the `engineg.dll` SDK; the
> project ZIP export/import workflow is planned and not yet implemented; the
> implemented skeleton, skinning, and animation system is integrated
> (`AnimatorProp`, `skinVertex`, `onInit`).

## 1. Project directory

The project directory opened by the editor has this fixed layout:

```text
<Project>/
├─ Assets/
│  ├─ Images/                  # image assets (imported/managed)
│  ├─ Models/                  # models (.egm/.obj/.gltf/.fbx…)
│  ├─ Shaders/                 # shader configs *.json and *.spv
│  ├─ Skyboxes/                # skybox JSON, cubemap faces, and skybox shaders *.spv
│  └─ ...                      # runtime asset subdirectories
├─ Scripts/                    # behavior source (.hpp/.cpp; compile-time only, not copied at runtime)
├─ Bin/                        # executables, engineg.dll, runtime DLLs (generated artifacts)
├─ Generated/                  # generated C++ (generated artifacts)
│  ├─ Classes/                 # one class per object
│  ├─ EngineState.hpp/.cpp     # object instances, hierarchy, GraphicPipe bindings
│  ├─ main.cpp
│  └─ .manifest.json
├─ Objects/                    # source of truth: object data + engine state
│  ├─ engine.json
│  └─ <id>.json                # one file per object
├─ data.json                   # project properties (name/target) + engine properties (engine: graphics/audio)
├─ CMakeLists.txt              # build entry point (not exported; generated on import/open)
└─ .gitignore
```

Required: `Assets/Images`, `Assets/Skyboxes`, `Scripts`, `Bin`, `Generated`,
`Objects`, `data.json`, and `.gitignore`. `Assets/Models` and `Assets/Shaders`
are asset directories the engine currently needs; `CMakeLists.txt` is the build
entry point; `Assets/` is the runtime asset root and `Scripts/` holds
compile-time source (not copied at runtime).
**There is no `project.engineg`, no `scenes/`, and no Scene class.**

The editor **opens no project by default**; the directories above exist only
after a project is created, opened, or imported. With no project open, only the
welcome screen is shown, and project actions, building, and previews are
disabled.

Responsibilities:

- `data.json`: project properties (name, target) and engine properties
  (`engine`: `graphics.window` default window properties, `audio` default audio
  configuration);
- `Objects/engine.json`: engine state (3D/2D root ids, pipes);
- `Objects/<id>.json`: object data (hierarchy, props, behavior paths,
  Transform);
- `Scripts/`: behavior source, compiled into the exe; **not under `Assets/`, and
  not read through the asset root**.

Runtime distribution copies only `Bin/` and `Assets/` (preserving the
`<Root>/Bin/<exe>` and `<Root>/Assets/` relative layout); `Scripts/` is compiled
into the exe and does not need to be copied at runtime, but it is still project
source and must be included in exports and version control.

## 2. `Objects/`: objects and engine state (source of truth)

### 2.1 Root `data.json` (project properties, v2 planned)

```json
{
  "format": "engineg.data",
  "version": 2,
  "name": "Demo",
  "target": "Demo",
  "engine": {
    "graphics": {
      "window": {
        "x": null,
        "y": null,
        "width": 1600,
        "height": 900,
        "title": "Demo",
        "resizable": true
      }
    },
    "audio": {
      "pipeline": "Audio/pipeline.json",
      "masterVolume": 0.85,
      "muted": false
    }
  }
}
```

| Field | Description |
| --- | --- |
| `format` / `version` | `engineg.data` / 2; newer versions are rejected; when read, v1 (top-level `window`) migrates to v2 |
| `name` / `target` | Display name / CMake target name (`[A-Za-z_][A-Za-z0-9_]*`) |
| `engine.graphics.window` | Default window properties: `x`/`y` (null centers the window on the primary monitor), `width`/`height`, `title` (defaults to the project name), `resizable` |
| `engine.audio` | Default audio configuration: `pipeline` (relative to `Assets/`, default `Audio/pipeline.json`), `masterVolume` ([0,1], default 0.85), `muted` (default false) |

`engine` holds the **engine properties**: `Engine` owns them and exposes them
read-only through `engine.properties()`; the generator embeds them in
`Generated/EngineProperties.hpp`. For the full fields, migration rules, and the
two-part structure of `Engine`, see
[Project Properties and Engine Composition](project-properties.md);
`Objects/engine.json` is still the engine state (roots/pipes) and stores none of
these properties.

### 2.2 `Objects/engine.json` (engine state)

```json
{
  "format": "engineg.engine",
  "version": 1,
  "roots": { "world3D": 1, "ui2D": 2 },
  "pipes": [
    { "id": 1 }
  ],
  "propertyPipes": [
    { "id": 2, "sourceObject": 4, "sourcePort": "actualWidth",
      "targetObject": 3, "targetPort": "targetWidth" },
    { "id": 3, "sourceObject": 4, "sourcePort": "actualHeight",
      "targetObject": 3, "targetPort": "targetHeight" }
  ]
}
```

| Field | Description |
| --- | --- |
| `format` / `version` | `engineg.engine` / 1; newer versions are rejected |
| `roots` | 3D root object id and 2D root object id (exactly one of each) |
| `pipes` | Image `GraphicPipe` definitions: id only; image size is determined by ports at runtime, with **no name and no stored binding** |
| `propertyPipes` | Optional; integer property pipes. ids are globally unique and record source object/port to target object/port |
| `pipelineTools` | Optional; image tools / fixed-input nodes (Invert/Blend/Split/Copy/Color/Value/Image) and their parameters |
| `pipelineLinks` | Optional; typed connections involving tool nodes; node ids may be negative (tools) or positive (objects) |

**Binding direction: cameras and Canvases associate with image pipes.**
A `GraphicPipe` describes only the resource; a camera object points to a pipe id
through its `graphicPipeInput.pipe` property, and a Canvas object through its
`canvas.pipe` property. Each camera or Canvas has at most one image pipe; each
pipe has exactly one input and one output, so each pipe is referenced by at most
one camera and one Canvas.

The camera IO `targetWidth`/`targetHeight` inputs and Canvas
`actualWidth`/`actualHeight` property outputs are connected through
`propertyPipes`; the Canvas `image` input and the camera `image` output are
connected through an image pipe. Validation reports required inputs that are
not connected.

There are no scene names, scene lists, or scene switching; a project is simply
a group of objects plus engine state.

### 2.3 `Objects/<id>.json`

```json
{
  "id": 3,
  "name": "Table",
  "class": "Table",
  "world": "3d",
  "parent": 1,
  "children": [],
  "transform": {
    "translate": [0.0, 0.0, 0.0],
    "rotate": [0.0, 0.0, 0.0, 1.0],
    "scale": [1.0, 1.0, 1.0]
  },
  "props": {
    "mesh": { "source": "table_scene/table_scene.egm", "color": [1.0, 1.0, 1.0] },
    "shader": { "config": "mesh.json" }
  },
  "behavior": ["Scripts/Spin"]
}
```

```json
{
  "id": 4,
  "name": "MainCamera",
  "class": "MainCamera",
  "world": "3d",
  "parent": 1,
  "children": [],
  "transform": { "translate": [2.4, 2.1, 3.6], "rotate": [0.0, 0.0, 0.0, 1.0], "scale": [1.0, 1.0, 1.0] },
  "props": {
    "camera": { "fov": 1.0471975511965976, "near": 0.1, "far": 1000.0,
                "rayTracing": false, "rayTracingSupersampling": 1,
                "skyboxMode": "cubemap", "skybox": "studio/studio.json",
                "skyboxTime": 0, "skyboxVariant": 0,
                "clearColor": [0.0, 0.0, 0.0, 1.0] },
    "graphicPipeInput": { "pipe": 1 }
  },
  "behavior": ["Scripts/CameraOrbit"]
}
```

```json
{
  "id": 12,
  "name": "GameCanvas",
  "class": "GameCanvas",
  "world": "2d",
  "parent": 2,
  "children": [],
  "transform2D": { "position": [0.05, 0.05, 0.0], "width": 0.5, "height": 0.5 },
  "props": {
    "canvas": { "pipe": 1 }
  },
  "behavior": []
}
```

- File name = `<id>.json`; `id` is unique within the project and never reused;
  root objects have `parent = 0` and are referenced by `engine.json.roots`;
- `children` stores sibling order and must match each child's `parent`;
- `world`: `3d` / `2d`; determines the object base class, available props, and
  behavior types;
- **No `kind`**: capabilities are determined by the set of `props`; one object
  can have several props, for example `mesh + shader + animator` or
  `camera + graphicPipeInput`;
- `props` is an object whose keys are property names and whose values are
  property data; property names correspond to generated base classes:

| props key | 3D/2D | C++ property | Fields |
| --- | --- | --- | --- |
| `mesh` | 3D | `MeshProp` | `source` (relative to `Assets/Models/`), `color` |
| `shader` | 3D | `ShaderProp` | `config` (relative to `Assets/Shaders/`) |
| `camera` | 3D | `CameraProp` | `fov/near/far/rayTracing/rayTracingSupersampling/raytracingShader/skyboxMode/skybox/skyboxTime/skyboxVariant/clearColor` (supersampling is a **positive integer**: 1=off, 2=2×2; empty `raytracingShader`=built-in `rt.comp`, otherwise it points to a JSON under `Assets/Shaders/` that declares a compute spv via `shader`; see [Skybox and Camera Background Design](skybox-design.md) for the skybox fields) |
| `light` | 3D | `LightProp` | `type/color/intensity/range` |
| `graphicPipeInput` | 3D | `GraphicPipeInputProp` | `pipe` (pipe id) |
| `animator` | 3D | `AnimatorProp` | `clip/speed/loop/autoplay` (defaults `""/1.0/true/true`) |
| `rect` | 2D | `Rect2DProp` | `color` |
| `canvas` | 2D | `CanvasProp` | `pipe` (pipe id) |

- `transform` (3D)/`transform2D` (2D) are built-in object fields
  (corresponding to `TransformProp`/`Transform2DProp`) and are not stored in
  `props`;
- `behavior` is a **script path array**, called in order; paths are
  project-relative header stems (either without an extension or with `.hpp`;
  the editor always stores them without extension), for example
  `Scripts/CameraOrbit`; the generator requires the corresponding `.hpp`/`.cpp`
  to exist, and the class name equals the file name; scripts may live in
  subdirectories of `Scripts/`;
- Pipe binding: `graphicPipeInput.pipe` in a camera's props and `canvas.pipe` in
  a Canvas's props point to `engine.json.pipes[].id`; pipes have no names and
  are identified only by id;
- An empty `clip` in `props.animator` means rest pose (the engine **will not**
  automatically choose the first animation clip); `speed` is a `float` (negative
  plays backward, 0 does not advance); `loop`/`autoplay` are bool;
- `mesh.source` is relative to `Assets/Models/`; `shader.config` and a camera's
  `raytracingShader` are relative to `Assets/Shaders/`; a camera's `skybox` is
  relative to `Assets/Skyboxes/`; rasterization uses the object's own `shader`,
  while ray tracing uses the camera's `raytracingShader` (the built-in
  `rt.comp.spv` when empty);
- The `shader` field of a camera ray-tracing config JSON points to a compute
  spv; that shader uses the same descriptor sets, push constants, and
  `resultImage` output convention as `rt.comp`, and supersampling is read from
  `counts.z` of the push constants.
- **Planned audio/video export**: camera and recorder properties will split into
  `preview` and `export` configuration sets and gain the camera fields
  `tryHardwareRayTracing` / `dlssMode`; the schema in this section remains
  single-set for now. See [Audio/Video Export Design](media-export-design.md) for
  migration and field definitions.

### 2.4 Write rules

- The editor writes atomically: it writes `*.tmp` first and then replaces the
  target; deleting an object also deletes its `<id>.json` (subtrees are deleted
  first);
- `Objects/` is user project data and belongs in version control (do not add it
  to `.gitignore`);
- The generator reads `Objects/` and does not write it.

## 3. `Generated/`: generated code

```text
Generated/
├─ Classes/
│  ├─ Root3D.hpp/.cpp
│  ├─ MainCamera.hpp/.cpp
│  ├─ Sun.hpp/.cpp
│  ├─ Table.hpp/.cpp
│  ├─ UiRoot.hpp/.cpp
│  ├─ GameCanvas.hpp/.cpp
│  └─ Panel.hpp/.cpp
├─ EngineState.hpp/.cpp      # all object instances + hierarchy assembly + GraphicPipe bindings
├─ EngineProperties.hpp      # EngineProperties generated from data.json.engine (window/audio defaults)
├─ main.cpp                  # logic thread / render thread startup
└─ .manifest.json
```

- **No `Scene`, `Scene3D_*`, `Scene2D_*`, or `Scene_Main` classes**; the former
  scene assembly step is now `EngineState`;
- `EngineState` holds all objects (3D DFS order + 2D DFS order) and the
  `GraphicPipe` members, and exposes `root3D()` / `root2D()`;
- `EngineProperties.hpp` is generated from `data.json.engine` and provides
  `projectEngineProperties()`, which `main.cpp` passes to the `Engine`
  constructor; project properties do not enter object classes;
- One class per object (3D: derived from `BasicObject`; 2D: derived from
  `BasicObject2D`; the 2D root uses `Root2D`); the class name equals the file
  name;
- For a 3D camera or 2D Canvas whose `props.graphicPipeInput.pipe` /
  `props.canvas.pipe` is non-empty, the generator emits
  `GraphicPipeInputProp`/`CanvasProp` and binds it to the corresponding pipe; a
  2D Canvas always has a `CanvasProp`;
- `Generated/` is fully rebuilt by the generator (`.manifest.json` records
  ownership); do not edit it by hand;
- Generated code does not depend on the editor; it depends only on the EngineG
  SDK headers and `engineg.dll`.

## 4. `Assets/`

| Directory | Contents | Description |
| --- | --- | --- |
| `Images/` | Images | Editor-managed asset directory only; **no engine-side Image property/API is designed** |
| `Models/` | Models | `.egm` and Assimp non-egm formats (glTF/GLB, FBX, OBJ, PMX/PMD…); **skeletons, skinning, and animation are currently supported through the Assimp path**; `.egm` skeleton/animation blocks are future work |
| `Shaders/` | Shader configs and spv | Configs may contain `vertex/fragment`, optional `skinVertex/skinFragment`, and a `shader` (compute spv) for camera ray tracing; new projects copy SDK templates (including `mesh_skin.vert.spv`) and may modify them |
| Other | Audio, data, ... | User-defined |

- `Scripts/` lives at the project root (not under `Assets/`); the runtime uses
  only `Assets/`, and `Scripts/` is not copied to `Bin/` or the runtime asset
  directories;
- Generated classes include behavior headers as
  `#include "Scripts/<Name>.hpp"`; the build adds the project root to the
  include path and also keeps the `Scripts` include root;
- The runtime asset root is `<Project>/Assets`; model paths are relative to
  `Models/`, and shader configs are relative to `Shaders/`;
- The Scene preview uses the SDK default shaders; the Game preview and generated
  projects use `Assets/Shaders`; when a shader source changes, the editor calls
  the local `glslc` to produce `.spv` (glslc is not bundled with the SDK); the
  default `mesh.json` includes `skinVertex`, backed by `mesh_skin.vert.spv`;
- **The repository-root `scripts/` directory holds Python tools**,
  `src/test/scripts/` holds pre-editor sample scripts, and project scripts
  always live in the root `Scripts/` directory; the three do not conflict.

### 4.1 Asset root

The engine adds and uses an asset root (`engineg` provides the setter; the
generated main sets it before constructing objects):

```cpp
engineg::setAssetRoot(projectRoot / "Assets");
EngineState state;
Engine engine(state.root3D(), state.root2D(), projectEngineProperties());
```

- The window position, size, title, resizable flag, and default audio
  configuration come from `projectEngineProperties()` (that is,
  `data.json.engine`) and are consumed separately by the graphics and audio
  parts of `Engine`;
- Model, shader config, and texture lookups start at the asset root and no
  longer depend on the process cwd;
- Without an asset root, the old behavior is kept (searching upward from the
  cwd for `assets/...`), for compatibility with `src/test`;
- When the editor opens a project for preview, it switches the asset root and
  reloads textures and meshes as well;
- The editor's **Scene preview always uses the SDK default shaders** (custom
  edits in the project's `Assets/Shaders` are not loaded); the **Game preview**
  and generated projects use the project's `Assets/Shaders` normally.

### 4.2 Model import, skeletons, and animation

- Models support `.egm` and **non-egm** import: glTF/GLB, FBX, OBJ, PMX/PMD,
  and so on (exact coverage depends on the engine's Assimp build); conversion
  to `.egm` is not required;
- On import, the editor copies the model file and its referenced textures and
  dependencies to `Assets/Models/<asset>/` (preserving relative paths); the
  `mesh.source` in `Objects/<id>.json` is relative to `Assets/Models/`;
- Imported models may contain **skeletons**, **skinning weights**, and
  **embedded animation clips**; these are currently supported through the
  Assimp path (glTF/GLB, FBX, PMX/PMD, and so on); **`.egm` skeleton/animation
  data blocks are not implemented yet**, so `.egm` currently imports as static
  models only;
- An object with a `mesh` property may add `animator` to its `props`:

```json
"props": {
  "mesh": { "source": "character/character.glb", "color": [1.0, 1.0, 1.0] },
  "shader": { "config": "mesh.json" },
  "animator": { "clip": "Walk", "speed": 1.0, "loop": true, "autoplay": true }
},
"behavior": ["Scripts/Spin"]
```

- Fields in `props.animator` may be omitted; defaults are `clip=""`,
  `speed=1.0`, `loop=true`, and `autoplay=true`; an empty `clip` means rest
  pose, and the engine **does not automatically choose the first animation
  clip**;
- Objects with `props.animator` get an `AnimatorProp` member in their generated
  class; without it, the property is not generated. When a model has a skeleton
  and its shader supports skinning, the engine renders meshes without
  `AnimatorProp` using the rest-pose palette;
- Animation parameter semantics (implemented):
  - Writable fields: `clip` (string), `speed` (float; negative plays backward,
    0 does not advance), `loop`, `autoplay`;
  - Read-only runtime state: `time()`, `duration()`, `playing()`, `finished()`;
  - Control methods: `play(name)`, `pause()`, `stop()`, `seek(seconds)`,
    consumed by the next animation step; multiple commands in the same frame
    override or merge according to engine semantics;
  - Switching animation clips resets time directly with no crossfade; root
    motion is not extracted;
  - A missing skeleton, a missing clip, or a clip that does not exist produces a
    warning and falls back or holds the rest pose without crashing;
- Update timing (implemented): `Engine::update` runs `behavior.onUpdate` →
  `stepAnimator(object)` → child updates → `onReversedUpdate` for each 3D
  object, so changes to `AnimatorProp` in `onUpdate` take effect in the same
  frame, changes in `onReversedUpdate`/`onRender` take effect at the next step,
  and changes in `onInit`/`onStart` or the constructor take effect at the first
  animation step;
- Animators and meshes are lazily bound (`Mesh*` + `revision`): after a script
  calls `mesh.loadModel(...)` in `onInit` or adds clips to `mesh.clips`, the
  first animation step resolves the binding again; an `AnimatorProp` without a
  `MeshProp` warns once and is skipped;
- Rendering (implemented): rasterization uses GPU skinning (including the OIT
  transparency path), ray tracing uses CPU skinning, and both share the same
  palette; there is no fixed cap on the number of bones or influences per
  vertex;
- Shader convention: configs gain optional `skinVertex` and `skinFragment`; a
  non-empty `skinVertex` declares skinning support; the default `mesh.json`
  contains `"skinVertex": "mesh_skin.vert.spv"`; a shader without `skinVertex`
  warns on skinned meshes and falls back to the bind pose;
- Engine-side status: loading through the Assimp path,
  `AnimatorProp`/`AnimationRuntime`, raster/ray-tracing skinning, and the
  default shader variants are implemented; `.egm` skeleton/animation blocks and
  editor/SDK integration are not implemented yet; for details, see
  [Skeletal Animation System Design (Engine Side)](skeletal-animation-design.md);
- On import, the editor reads the model's skeleton/animation clip list for
  Inspector selection; at runtime the engine loads the model itself and does
  not depend on the editor; non-egm imported models require copying their
  referenced textures and dependencies;
- Editor previews: the Scene preview uses the SDK default skinning shaders,
  while the Game preview uses the project's `Assets/Shaders`; previews do not
  run scripts, but objects with `AnimatorProp` still play embedded model clips
  through `Engine::update` (clips injected by scripts do not appear in
  previews);
- `AnimatorProp` is an engine property, not a script; scripts can control
  playback with `dynamic_cast<AnimatorProp*>(owner())`;
- Out of scope: animation state machines, blend trees, crossfades, IK, morph
  targets, retargeting, external animation files, root motion, 2D skeletons,
  and non-skinned nodes following bones.

## 5. Editor distribution and SDK (engineg.dll)

The editor must be able to compile projects independently; the distribution
ships a prebuilt engine library and headers, and project builds do not depend
on the EngineG source tree. **The SDK packages only `engineg.dll`, not an
import library** (MinGW can link the DLL directly):

```text
EngineGEditor/                      # editor installation directory (illustrative)
├─ engineg_editor.exe
├─ engineg.dll                      # used by the editor itself
├─ libstdc++-6.dll / libgcc_s_seh-1.dll / libwinpthread-1.dll / vulkan-1.dll ...
├─ sdk/
│  ├─ include/engine/...            # engine public headers (including templates)
│  ├─ bin/engineg.dll + runtime dependencies  # packages only the DLL, not an import library
│  ├─ share/EngineG/EngineGConfig.cmake
│  ├─ assets/                       # default template assets (Shaders, etc.)
│  └─ templates/project/            # CMakeLists, .gitignore, Assets skeleton, empty Scripts/
└─ tools/                           # CMake/gcc/glslc are not packaged yet; use system installs / configured paths
```

The SDK **does not package CMake, MinGW(gcc), or glslc**; they must be installed
locally and selected in the editor settings. Whether these tools are downloaded
automatically in the release phase is deferred; the current version does not
attempt downloads.

### 5.1 Engine library as a shared library

- `engineg` is already SHARED (artifact `engineg.dll`, target `PREFIX ""`); the
  export macro `ENGINEG_API` (`__declspec(dllexport/dllimport)`) still needs to
  be added, exporting all public classes and free functions: `Engine`,
  `BasicObject`/`BasicObject2D`, `MonoBehavior`/`MonoBehavior2D`, property types
  (including `AnimatorProp`/`Skeleton`, etc.), `Canvas`/`GraphicPipe`/`Root2D`,
  `setAssetRoot`, and so on;
- Generated classes inherit engine classes across the DLL and use
  `dynamic_cast`/RTTI, so **the compiler and runtime libraries must match
  engineg.dll**; the SDK records `toolchain.json` (MinGW-w64 version, C++17,
  runtime library policy), and the editor verifies and selects the same
  toolchain; a mismatch rejects the build with a message;
- Runtime libraries are unified (dynamic libstdc++/libgcc with DLLs shipped with
  the SDK, or fully static and built with the same toolchain); the engine DLL
  and a project may not mix different runtime libraries;
- The SDK's `EngineGConfig.cmake` provides `EngineG::engineg` and the helper
  function `engineg_add_project(target)`; `EngineG::engineg` is an interface
  target with include paths and **directly links `sdk/bin/engineg.dll` as a
  MinGW input** (no import library); this configuration is fixed to MinGW; if
  MSVC support is added later, a separate `.lib` import library will be
  provided;
- The editor itself uses the same `engineg.dll`; repository targets such as
  `src/test` already link the shared library. The optional sample target
  `engineg_samples` (built with `-DENGINEG_BUILD_SAMPLES=ON`;
  `animation <model> [clip]` is the animation demo mode) and the test target
  `animation_tests` (built with `-DENGINEG_BUILD_TESTS=ON`, off by default) are
  used for engine-side animation verification;

### 5.2 SDK CMake package

```cmake
find_package(EngineG CONFIG REQUIRED)   # the editor passes -DEngineG_DIR=<sdk>/share/EngineG
engineg_add_project(Demo)
```

`engineg_add_project(target)` is equivalent to:

```cmake
set(_sources)
file(GLOB_RECURSE _sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Generated/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Scripts/*.cpp")
add_executable(${target} ${_sources})
target_include_directories(${target} PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"              # behavior path #include "Scripts/X.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Generated"
    "${CMAKE_CURRENT_SOURCE_DIR}/Scripts")
target_link_libraries(${target} PRIVATE EngineG::engineg Threads::Threads)
target_compile_features(${target} PRIVATE cxx_std_17)
set_target_properties(${target} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/Bin")
engineg_copy_runtime(${target})   # copies engineg.dll and runtime dependencies to Bin/
```

The project-root `CMakeLists.txt` (generated when a project is created or
imported; may be committed; not included in export archives):

```cmake
cmake_minimum_required(VERSION 3.20)
project(Demo LANGUAGES CXX)
find_package(EngineG CONFIG REQUIRED)
engineg_add_project(Demo)
```

### 5.3 Compiler and CMake

- The editor distribution includes the SDK (engineg.dll, headers, CMake config,
  default assets; no import library); **CMake, MinGW(gcc), and glslc are not
  packaged** and use system installations with paths configured in the
  settings (automatic acquisition and packaging are deferred to the release
  phase; the current version does not download them);
- The editor runs the build commands:
  `cmake -S <Project> -B <Project>/Bin/build -G "MinGW Makefiles" -DEngineG_DIR=<sdk>/share/EngineG`
  → `cmake --build <Project>/Bin/build`;
- Build intermediates go in `Bin/build/`; the final exe and DLLs go in `Bin/`;
  `Bin/` is ignored as a whole;
- If the compiler or CMake is missing, or does not match the SDK toolchain, the
  editor reports an error before building; **the current version does not
  download anything automatically**.

### 5.4 Release phase: automatic tool acquisition (future)

A release build may acquire CMake, MinGW(gcc), and glslc automatically when
they are missing locally; the current development build does not. Sources are
chosen with regional fallback:

```mermaid
flowchart LR
    mirror["Regional mirror"] --> proxy["fastgit.cc-style proxy"]
    proxy --> github["Official GitHub"]
```

- Each tool maintains a version manifest (version number, checksum/signature,
  supported regions, and candidate URLs);
- The preferred mirror is chosen by system language/region; if the mirror fails,
  fallback proceeds to the proxy and then GitHub;
- Tools are downloaded to the editor tool cache (for example
  `%APPDATA%/EngineG/tools/<component>/<version>/`) and enabled after
  verification;
- Versions must match the `engineg.dll` toolchain record in the SDK; acquisition
  failures offer a fallback that allows a manual path;
- The development-time behavior of §5.3 is unchanged: no network access and no
  downloads.

## 6. `.gitignore`

```gitignore
/Bin/
/Generated/
*.tmp
```

- `Assets/`, `Scripts/`, `Objects/`, `data.json`, `CMakeLists.txt`, and
  `.gitignore` are committed;
- `Generated/` is reproducible; `Bin/` is machine-specific output; export
  archives include `Assets/`, `Scripts/`, `Objects/`, and `data.json` (see §7);
  `Scripts/` is packaged only as project source and is not copied at runtime.

## 7. Export and import a zip archive

> Status: the project archive export/import workflows in §7.1 and §7.2 are planned and not yet implemented; the game package workflow in §7.3 is implemented.

### 7.1 Export

- The **File → Export Project...** menu generates `<ProjectName>.engineg.zip`;
- The export includes only `Objects/`, `data.json`, `Assets/`, and `Scripts/`
  (no generated artifacts);
- Archive contents (paths relative to the project directory):
  ```text
  Assets/**
  Scripts/**
  Objects/**
  data.json
  ```
- **Not included**: `Bin/`, `Generated/`, `CMakeLists.txt`, `.gitignore`, and
  the SDK; the recipient needs the editor to regenerate code and the build
  entry point;
- The archive uses standard ZIP (deflate; zlib is already a local dependency, so
  no third-party library needs to be downloaded);
- A temporary archive is written first, then the target file is atomically
  replaced on success; a failure leaves no partial archive.

### 7.2 Import

1. Select a zip and extract it to a temporary directory;
2. Validation: no absolute paths, `..`, or symlinks; entry size and count
   limits; `data.json` must exist (`format=engineg.data`, `version <= 2`; v1
   migrates to v2 automatically), as must `Objects/engine.json`
   (`format=engineg.engine`, `version <= 1`); `Scripts/` may be empty, and the
   editor creates an empty directory if it is missing;
3. **Import = new project**: choose a **new, empty folder** as the target;
   existing projects are never overwritten or merged; the editor creates the
   project in that folder and migrates the contents;
4. Move the contents into the target directory atomically;
5. Open the project: load `data.json` and `Objects/`, validate objects and
   pipes, and regenerate `Generated/`, `CMakeLists.txt`, and `.gitignore`;
6. The user can then click **Build** or **Start**; importing itself executes no
   scripts or executables.

Export and import never include the SDK; the recipient needs the same editor
version or the corresponding SDK to compile.

### 7.3 Game package (current platform)

- The **Project → Package Game (To...)** menu requires a target that is an
  existing empty folder outside the project folder;
- Packaging first runs full code generation and a project build, then copies:
  - `<target>.exe` (the executable for the current platform);
  - runtime shared libraries from the project's `Bin/` (`engineg.dll` and its
    dependencies; excluding the `<target>Runtime` module used only by the
    editor);
  - the project's `Assets/**`;
- The game package is a folder package, not a single-file executable; the
  target directory layout is:
  ```text
  <target>.exe
  engineg.dll + runtime dependencies (equivalent shared libraries on other platforms)
  Assets/
  ```
- `Generated/`, `Scripts/`, `Objects/`, `data.json`, `CMakeLists.txt`,
  `Bin/build/`, the editor, CMake/MinGW/glslc, and `<target>Runtime` are not
  copied;
- The generated program locates `Assets` relative to the exe path: if the exe's
  directory contains `Assets/`, it uses that directory (package layout);
  otherwise it uses the parent directory (project `Bin/` layout);
- Only binaries for the current platform are produced; switching platforms
  requires a rebuild on the target platform.

## 8. Current repository and migration

- Project properties (`data.json` v2) and the split of `Engine` into graphics
  and audio parts are not yet implemented in C++ (see
  [Project Properties and Engine Composition](project-properties.md)); the
  current code still uses `data.json` v1 and the old `Engine` construction
  pattern;
- Project ZIP export/import (**File → Export Project...** / **Import Project...**)
  is not yet implemented; the implemented distribution workflow is
  **Project → Package Game (To...)** (see §7.3);
- The engine library is already `add_library(engineg SHARED ...)`
  (`engineg.dll`); `ENGINEG_API`, install/export, and SDK packaging are still
  needed;
- Skeletal animation has been added:
  `src/engine/objects/properties/Skeleton.hpp`, `AnimatorProp.hpp/.cpp`,
  `src/engine/animation/AnimationRuntime.hpp/.cpp`; `Mesh` gains skeletons,
  influences, animation clips, and revision;
  `engineg_samples animation`/`animation_tests` serve only as engine-side
  samples and tests;
- The engine has implemented
  `window()/root2D()/renderContext()/setUiOverlay()` and integrated the editor's
  ImGui overlay; `reloadSceneAssets()/setSceneRoots()/setPreviewCamera()/setPaused()`
  are used for Scene/Game previews; `setAssetRoot` will be added in the SDK
  phase;
- The repository adds `src/codegen` (reads `Objects/`, writes `Generated/`) and
  `src/editor`;
- `src/test` remains the pre-editor sample, with scripts in the same location
  (`src/test/scripts`); `ArmSwingBehavior` demonstrates generating an animation
  clip in the behavior `onInit` and handing it to `AnimatorProp`;
- The repository-root `scripts/` directory continues to hold Python tools;
- The old `build/projects.cmake` and top-level
  `add_subdirectory(<Project>)` scheme is dropped: each project builds
  independently with `find_package(EngineG)`.

## 9. Dependencies and offline use

- Building the engine or editor still needs the existing LibraryLoader cache
  (Vulkan, GLFW, GLM, assimp, stb, zlib, and so on);
- ZIP export/import uses zlib and introduces no new dependency;
- Editor distribution packaging must include the runtime DLLs (engineg.dll,
  standard runtime libraries, the Vulkan loader, and so on); nothing is
  downloaded;
- Automatic acquisition of CMake/MinGW/glslc in the release phase is described
  in §5.4 (the current development build does not implement it and does not
  download over the network);
- ImGui is downloaded through LibraryLoader's `imgui` package (docking branch);
  the editor entry point is controlled by `ENGINEG_BUILD_EDITOR` and defaults to
  ON.

## 10. Open questions

Decided: `Objects/` is the data directory, with one `<id>.json` per object
(`props` plus a `behavior` path, no `kind`; pipes have no names, and cameras and
Canvases associate with pipes through their props); the SDK packages only
engineg.dll (no CMake/gcc/glslc; release-phase acquisition uses regional
mirrors/proxies/GitHub); default shaders are copied into the project (including
the `mesh.json` `skinVertex` and `mesh_skin.vert.spv`); the Scene preview uses
default shaders and the Game preview uses the project's shaders; `Scripts/` is
separate at the project root (behavior paths such as `Scripts/CameraOrbit`), is
not placed in the runtime `Assets/`, and is not copied to the runtime; exports
include `Assets/`, `Scripts/`, `Objects/`, and `data.json` with the
`.engineg.zip` extension; imports create a new project and choose a new folder;
every project has exactly one 3D root and one 2D root; `Assets/Images` is
editor-managed only and no engine-side Image property is designed; engine-side
skeletal animation (Assimp path, `AnimatorProp`/`AnimationRuntime`, GPU/CPU
skinning, default shader skinning variants) is implemented, and `onInit` is
part of the lifecycle.

Open questions:

1. When `.egm` skeleton/animation data blocks will be implemented, and when the
   editor will allow `animator` on `.egm` models;
2. Editor-side shader compilation rules: how the default `mesh_skin.vert.spv`
   `-DSKINNING=1` convention extends to `skinVertex` variants of user-defined
   shaders;
3. Format coverage list for non-egm imports and texture dependency copy rules
   (whether to preserve the original directory structure or normalize
   everything into Models);
4. Version and checksum source details for the release-phase tool manifest.
