# EngineG Code Generation Specification

> Language: English (United States) · [简体中文](../../zh-CN/design/codegen-spec.md)
> Status: v4 draft (updated 2026-12-23). v4 supersedes v3.
> Related: [Project Properties and Engine Composition](project-properties.md) ·
> [Project Structure Design](project-structure.md) ·
> [Editor Design](editor-design.md) · [Script Design](script-design.md) ·
> [Skeletal Animation System Design (Engine Side)](skeletal-animation-design.md) ·
> [Audio/Video Export Design](media-export-design.md)
> Scope: This version has no scene concept: input is `data.json` + `Objects/`
> (objects + engine state) and output is `Generated/` (Classes + EngineState +
> main); `AnimatorProp` and the `onInit` lifecycle are already integrated.

## 1. Input and output

Inputs:

```text
<Project>/data.json                 # Project properties: name / target / engine (graphics.window + audio)
<Project>/Objects/engine.json      # Engine state: roots / pipes
<Project>/Objects/<id>.json        # One file per object
<Project>/Scripts/**/*.hpp         # Scripts (class name = file stem; compile-time source, not part of the runtime)
```

Outputs:

```text
<Project>/Generated/
├─ Classes/<Class>.hpp|.cpp        # One class per object (3D + 2D)
├─ EngineState.hpp|.cpp            # All object instances, hierarchy assembly, pipe binding
├─ EngineProperties.hpp            # data.json.engine → EngineProperties
├─ main.cpp
└─ .manifest.json
```

Not generated: `CMakeLists.txt`, `.gitignore`, scripts, or assets.

## 2. Input format

### 2.1 Root `data.json`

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

- `version` is currently 2. When reading v1, the top-level `window` is migrated
  to `engine.graphics.window` (`x`/`y` null, `resizable` true) and
  `engine.audio` takes its defaults; saves and generation always write v2.
- `engine.graphics.window`: `x`/`y` are null or integers (null centers the
  window in the primary display's work area), `width`/`height` > 0, `title` is a
  string, and `resizable` is a boolean.
- `engine.audio`: `pipeline` is a path relative to `Assets/` (default
  `"Audio/pipeline.json"`), `masterVolume` is in `[0,1]`, and `muted` is a
  boolean. `pipeline.json` describes the mixing graph; the initial master output
  volume lives in the project properties.
- The generator does not scatter project properties into constructor arguments
  in `main.cpp`; it generates `EngineProperties.hpp` instead. See
  [Project Properties and Engine Composition](project-properties.md) for
  details.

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

- `data.json` accepts `version` 1 (migrated automatically) and 2, and rejects
  versions above 2; `Objects/engine.json` accepts version 1 and rejects versions
  above 1.
- `roots.world3D` / `roots.ui2D` must point to the root object of the
  corresponding world.
- `pipes` defines only image `GraphicPipe` entries (id). An image pipe has no
  fixed size, **has no name, and stores no camera or canvas binding**.
- `propertyPipes` defines integer property pipes (id, source object/port, target
  object/port). They are currently used to feed the canvas's actual width and
  height to the camera's target width and height.
- `pipelineTools` / `pipelineLinks` are optional and define image tools, fixed
  input source nodes, and their typed links. Tool nodes use negative ids; links
  may reference object ids or tool ids.
- Bindings live on object props: the 3D camera's `props.graphicPipeInput.pipe`
  and the 2D canvas's `props.canvas.pipe` point to `pipes[].id`.
- Each camera/canvas has at most one pipe, and each pipe is referenced by at
  most one camera and one canvas (`GraphicPipe` has a single input and output).

### 2.3 `Objects/<id>.json`

Common fields: `id` (matches the file name and is unique within the project),
`name`, `class` (object class name; must be preserved), `world` (`3d`/`2d`),
`parent`, `children` (ordered), `props` (property object), and `behavior`
(ordered array of script paths).

```json
{
  "id": 3,
  "name": "Table",
  "class": "Table",
  "world": "3d",
  "parent": 1,
  "children": [],
  "transform": { "translate": [0, 0, 0], "rotate": [0, 0, 0, 1], "scale": [1, 1, 1] },
  "props": {
    "mesh": { "source": "table_scene/table_scene.egm", "color": [1, 1, 1] },
    "shader": { "config": "mesh.json" }
  },
  "behavior": ["Scripts/Spin"]
}
```

**There is no `kind`.** An object's capabilities come entirely from its `props`,
and it may have several at once:

| props key | World | C++ property | Fields |
| --- | --- | --- | --- |
| `mesh` | 3D | `MeshProp` | `source` (relative to `Assets/Models/`), `color:[r,g,b]` |
| `shader` | 3D | `ShaderProp` | `config` (relative to `Assets/Shaders/`) |
| `camera` | 3D | `CameraProp` | `fov, near, far, rayTracing, rayTracingSupersampling, raytracingShader, skyboxMode, skybox, skyboxTime, skyboxVariant, clearColor` (supersampling is a positive integer: 1 = off, 2 = 2×2; `raytracingShader` may be omitted, in which case the built-in `rt.comp` is used, or it is a JSON file under `Assets/Shaders/` with a `shader` field pointing to the compute SPIR-V; `skyboxMode` is `solidColor`/`cubemap`/`shader`, `skybox` is relative to `Assets/Skyboxes/`, `skyboxTime`/`skyboxVariant` are signed 32-bit integers, and `clearColor` is RGBA) |
| `light` | 3D | `LightProp` | `type, color, intensity, range` |
| `graphicPipeInput` | 3D | `GraphicPipeInputProp` | `pipe` (pipe id) |
| `animator` | 3D | `AnimatorProp` | `clip, speed, loop, autoplay` (defaults `""/1.0f/true/true`) |
| `rect` | 2D | `Rect2DProp` | `color:[r,g,b,a]` |
| `canvas` | 2D | `CanvasProp` | `pipe` (pipe id) |

- `transform` (3D) / `transform2D` (2D) are not props but intrinsic object
  fields, provided by the Transform base classes of
  `BasicObject`/`BasicObject2D`.
- Any combination of props and behaviors is allowed (base classes are composed
  in a fixed order at generation time); combinations such as `graphicPipeInput`
  without `camera`, `animator` without `mesh`, or `mesh` without `shader` are
  generally invalid, and the generator warns.
- `behavior` is an array of project-relative script paths. Each entry is a
  header stem under `Scripts/` at the project root (without an extension or with
  `.hpp`; the editor stores it without an extension), for example
  `"Scripts/CameraOrbit"`. The corresponding `<path>.hpp` and `<path>.cpp` must
  exist, and the class name equals the file name.
- `props.mesh.source` supports `.egm` and non-`.egm` formats (glTF/GLB, FBX,
  OBJ, PMX/PMD, and others) and is relative to `Assets/Models/`. Skeleton,
  skinning, and animation are currently supported through the Assimp path; the
  `.egm` skeleton/animation blocks are not implemented yet.
- `props.animator`: `clip` may be empty (rest pose); a non-empty clip
  corresponds to an animation clip embedded in the model, which a script may
  inject from `onInit`. `speed` is a float (negative values play in reverse),
  and `loop`/`autoplay` are booleans. The generator does not automatically pick
  the first clip.
- Image pipe binding: `props.graphicPipeInput.pipe` (camera) and
  `props.canvas.pipe` (canvas) reference `engine.json.pipes[].id`. Each pipe has
  at most one camera input and one canvas output.
- The camera IO `targetWidth` / `targetHeight` are required inputs, fed from the
  canvas's `actualWidth` / `actualHeight` property outputs via `propertyPipes`;
  validation reports an error when they are not connected.
- **Planned audio/video export**: camera and recorder properties will split into
  `preview` / `export` configuration sets and gain `tryHardwareRayTracing` /
  `dlssMode`; the current templates still describe a single set. See
  [Audio/Video Export Design](media-export-design.md).

## 3. Naming

1. Object class names come from the `class` field. They must be valid
   identifiers, unique within the project (including scripts and the generated
   `EngineState`), and not reserved names.
2. Root object classes: a 3D root inherits `BasicObject`, and a 2D root inherits
   `Root2D`; other 3D objects inherit `BasicObject`, and other 2D objects
   inherit `BasicObject2D`.
3. `EngineState` member names are the lowerCamel class name plus `_`, with a
   suffix appended on a conflict or keyword. The 3D and 2D root members are
   returned by `root3D()` and `root2D()`.
4. Generated file paths: `Generated/Classes/<Class>.hpp|.cpp`.
5. Reserved names (case-insensitive): C++ keywords, `EngineState`, and public
   engine types:

    ```text
    Engine BasicObject BasicObject2D Transform TransformProp Transform2D Transform2DProp
    Mesh MeshProp Camera CameraProp Light LightProp Shader ShaderProp
    MonoBehavior MonoBehavior2D Canvas CanvasProp Canvas2D Root2D GraphicPipe
    GraphicPipeInputProp Rect2DProp AnimatorProp Face SubMesh MeshMaterial MeshTexture AlphaMode LightType
    ```

6. See [Script Design](script-design.md) for behavior path rules: each
   `behavior` entry is a project-relative header stem (for example,
   `Scripts/CameraOrbit`), and the class name equals the file name. Generated
   classes write `#include "<path>.hpp"`, and the project root is added to the
   include path.

## 4. Templates

File header:

```cpp
// AUTO-GENERATED by engineg_codegen. DO NOT EDIT.
// Source: Objects/<id>.json
```

Write project-relative paths only; no drive letters or absolute paths. Use UTF-8
without BOM, LF line endings, and 4-space indentation.

### 4.1 3D object classes

`mesh + Spin`:

```cpp
class Table final :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp),
    registerProperty(Spin)
{
public:
    using BasicObject::onUpdate;
    using BasicObject::onReversedUpdate;
    using BasicObject::onRender;
    using BasicObject::onReversedRender;

    Table();
    ~Table() override;
};
```

```cpp
Table::Table() {
    transform.translate = {0.0, 0.0, 0.0};
    transform.rotate = {0.0, 0.0, 0.0, 1.0};
    transform.scale = {1.0, 1.0, 1.0};

    mesh.sourcePath = "table_scene/table_scene.egm";
    mesh.loadModel(mesh.sourcePath);
    mesh.color = {1.0, 1.0, 1.0};

    shader.configFile = "mesh.json";

    Spin* spin = static_cast<Spin*>(this);
    spin->setOwner(this);
    registerBehavior(spin);
}

Table::~Table() {
    destroyBehaviors();
}
```

Mesh with `animator` (the model may contain a skeleton, skinning, and animation;
`mesh.source` may also use a non-`.egm` format such as `.glb`):

```cpp
class Character final :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp),
    registerProperty(AnimatorProp)
{
public:
    Character();
};
```

```cpp
Character::Character() {
    mesh.sourcePath = "character/character.glb";
    mesh.loadModel(mesh.sourcePath);
    mesh.color = {1.0, 1.0, 1.0};
    shader.configFile = "mesh.json";

    clip = "Walk";
    speed = 1.0f;
    loop = true;
    autoplay = true;
}
```

- Include `<engine/objects/properties/AnimatorProp.hpp>` and generate
  `registerProperty(AnimatorProp)` only when `animator` is present; otherwise do
  not generate that property.
- `AnimatorProp` is mixed in as a base class; the generated constructor assigns
  `clip`/`speed`/`loop`/`autoplay` directly (without an `animator.` prefix).
- Generated code writes only the four control fields, with defaults
  `""/1.0f/true/true`. It does not write runtime, read-only values such as
  `time()`/`duration()`/`playing()`/`finished()`.
- Animation is an engine property: `Engine::update` advances animation and
  updates the palette **after the object's behavior runs `onUpdate` and before
  its children are updated**. Settings made in `onInit`/`onStart` or the
  constructor take effect on the first animation step; changes made in
  `onReversedUpdate`/`onRender` take effect on the next step. Scripts can
  control playback through `dynamic_cast<AnimatorProp*>(owner())`
  (`play/pause/stop/seek` commands are consumed on the next animation step).
- Switching clips resets the time directly with no cross-fade. Root motion is
  not extracted. An empty or missing `clip` falls back to the rest pose. If the
  model has no skeleton, `AnimatorProp` warns and is skipped.
- Skeleton, skinning, and animation clips are loaded from the model by the
  engine. The default shader (`mesh.json`) includes
  `skinVertex: mesh_skin.vert.spv` and covers raster GPU skinning, OIT, and
  ray-traced CPU skinning. A custom shader must declare `skinVertex` in its
  config; otherwise skinned meshes fall back to the bind pose and warn.
- Only animation clips embedded in the model and LBS (no per-vertex influence
  limit) are supported for now. External animation files, blend trees/state
  machines, IK, morph, and retargeting are deferred.

Camera (the generated class adds `GraphicPipeInputProp` when the object's props
include `graphicPipeInput`):

```cpp
class MainCamera final :
    public BasicObject,
    registerProperty(CameraProp),
    registerProperty(GraphicPipeInputProp),
    registerProperty(CameraOrbit)
{
public:
    using BasicObject::onUpdate;
    using BasicObject::onReversedUpdate;
    using BasicObject::onRender;
    using BasicObject::onReversedRender;

    MainCamera();
    ~MainCamera() override;
};
```

```cpp
MainCamera::MainCamera() {
    transform.translate = {2.4, 2.1, 3.6};
    transform.rotate = {0.0, 0.0, 0.0, 1.0};
    transform.scale = {1.0, 1.0, 1.0};

    camera.fov = 1.0471975511965976;
    camera.nearPlane = 0.1;
    camera.farPlane = 1000.0;
    camera.rayTracing = false;
    camera.rayTracingSupersampling = 1;
    // Generated only when raytracingShader is non-empty:
    camera.raytracingShader = "rt_custom.json";
    camera.skyboxMode = SkyboxMode::Cubemap;
    camera.skybox = "studio/studio.json";
    camera.skyboxTime = 1234;
    camera.skyboxVariant = 3;
    camera.clearColor = Vec4{0.04, 0.05, 0.08, 1};

    // camera.pipe is bound by EngineState during construction
    CameraOrbit* cameraOrbit = static_cast<CameraOrbit*>(this);
    cameraOrbit->setOwner(this);
    registerBehavior(cameraOrbit);
}
```

- Base class order: `BasicObject`/`Root2D` → prop base classes in this fixed
  order (`mesh`→`MeshProp`, `shader`→`ShaderProp`, `camera`→`CameraProp`,
  `light`→`LightProp`, `graphicPipeInput`→`GraphicPipeInputProp`,
  `animator`→`AnimatorProp`) → behaviors in `behavior` array order.
- There is no `kind`; object class names are determined by `class`. A 2D root
  class inherits `Root2D`, other 3D classes inherit `BasicObject`, and other 2D
  classes inherit `BasicObject2D`. Objects without props are empty nodes.
- Generate the four `using` declarations and the destructor only when `behavior`
  is non-empty; do not generate behavior-related code otherwise. `onInit` is not
  an aggregate method, so generated classes need no `using` for it and scripts
  may override it directly.

### 4.2 2D object classes

`rect + UiHover`:

```cpp
class Panel final :
    public BasicObject2D,
    registerProperty(Rect2DProp),
    registerProperty(UiHover)
{
public:
    using BasicObject2D::onUpdate;
    using BasicObject2D::onReversedUpdate;
    using BasicObject2D::onRender;
    using BasicObject2D::onReversedRender;

    Panel();
    ~Panel() override;
};
```

```cpp
Panel::Panel() {
    transform2D.position = {0.62, 0.10, 1.0};
    transform2D.width = 0.28;
    transform2D.height = 0.28;

    color = {0.95, 0.55, 0.15, 0.85};

    UiHover* uiHover = static_cast<UiHover*>(this);
    uiHover->setOwner(this);
    registerBehavior(uiHover);
}
```

Canvas:

```cpp
class GameCanvas final :
    public BasicObject2D,
    registerProperty(CanvasProp)
{
    // canvas.pipe is bound by EngineState
};
```

- A 2D root class inherits `Root2D`; other 2D objects inherit `BasicObject2D`.
- Prop base classes: `rect` → `Rect2DProp`; `canvas` → `CanvasProp`.
- Scripts must derive from `MonoBehavior2D`.
- Generate the four `using` declarations and the destructor only when scripts
  are present; `onInit` needs no generated code.

### 4.3 `EngineState`

```cpp
class EngineState {
public:
    EngineState();

    BasicObject* root3D() { return &root3D_; }
    BasicObject2D* root2D() { return &root2D_; }

private:
    Root3D root3D_;
    MainCamera mainCamera_;
    Sun sun_;
    Table table_;
    Root2D root2D_;
    GameCanvas gameCanvas_;
    Panel panel_;
    GraphicPipe pipe1_;
};
```

```cpp
EngineState::EngineState() {
    // 3D hierarchy
    root3D_.const_children.push_back(&mainCamera_);
    root3D_.const_children.push_back(&sun_);
    root3D_.const_children.push_back(&table_);

    // 2D hierarchy
    root2D_.const_children.push_back(&gameCanvas_);
    root2D_.const_children.push_back(&panel_);

    // pipes
    mainCamera_.pipe = &pipe1_;
    gameCanvas_.canvas.pipe = &pipe1_;
}
```

- Member order: 3D root DFS preorder → 2D root DFS preorder → pipes
  (`engine.json` order).
- Member names are generated from class names in lowerCamel; `Root3D` / `Root2D`
  are example root class names.
- `const_children` is assembled in `children` array order.
- Binding direction: `graphicPipeInput.pipe` / `canvas.pipe` in the
  camera/canvas props point to a pipe id. `EngineState` looks up the
  corresponding `pipe<id>_` member and assigns `GraphicPipeInputProp::pipe` /
  `CanvasProp::canvas.pipe`.
- A camera without `pipe` does not get `GraphicPipeInputProp`, and a canvas
  without `pipe` gets no pointer assignment.
- `EngineState::pipelineMappingGraph()` generates the same typed mapping graph
  as the editor (image + integer pipes). `main.cpp` calls
  `engine.setPipelineMappingGraph(...)` after creating `Engine`; the in-editor
  runtime performs the same step through the dynamic library export
  `engineg_runtime_configure_pipeline`.
- There is no `Scene`/`Scene_Main` class.

### 4.4 `main.cpp`

```cpp
#include "EngineProperties.hpp"
#include "EngineState.hpp"

#include <engine/Engine.hpp>
#include <engine/AssetRoot.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <thread>

#ifdef _WIN32
#include <windows.h>

namespace {

std::filesystem::path executablePath() {
    wchar_t buffer[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);

    if (length == 0 || length == MAX_PATH) {
        throw std::runtime_error("Executable path is unavailable");
    }

    return std::filesystem::path(buffer);
}

} // namespace
#endif

namespace {

std::atomic<bool> stopRequested{false};
std::atomic<bool> renderFailed{false};
std::exception_ptr renderError;

void logicFrameLoop(Engine& engine) {
    constexpr double fixedDelta = 1.0 / 60.0;
    constexpr int maxCatchUpSteps = 8;

    auto previous = std::chrono::steady_clock::now();
    double accumulator = 0.0;

    while (!engine.shouldClose()) {
        if (renderFailed.load(std::memory_order_acquire)) {
            break;
        }

        const auto now = std::chrono::steady_clock::now();
        double frameSeconds = std::min(
            std::chrono::duration<double>(now - previous).count(), 0.25);
        previous = now;
        accumulator += frameSeconds;

        int steps = 0;
        while (accumulator >= fixedDelta && steps < maxCatchUpSteps) {
            engine.update(fixedDelta);
            accumulator -= fixedDelta;
            ++steps;
        }
        if (steps == maxCatchUpSteps) {
            accumulator = 0.0;
        }

        std::this_thread::sleep_for(
            std::chrono::duration<double>(std::max(0.0, fixedDelta - accumulator)));
    }
}

void renderFrameLoop(Engine& engine) {
    try {
        while (!engine.shouldClose() &&
               !stopRequested.load(std::memory_order_acquire)) {
            engine.render();
        }
    } catch (...) {
        renderError = std::current_exception();
        renderFailed.store(true, std::memory_order_release);
    }
}

} // namespace

int main() {
    try {
        const std::filesystem::path projectRoot =
            executablePath().parent_path().parent_path();

        engineg::setAssetRoot(projectRoot / "Assets");

        EngineState state;
        Engine engine(state.root3D(), state.root2D(), projectEngineProperties());

        std::thread renderThread(renderFrameLoop, std::ref(engine));

        std::exception_ptr logicError;
        try {
            logicFrameLoop(engine);
        } catch (...) {
            logicError = std::current_exception();
        }

        stopRequested.store(true, std::memory_order_release);
        renderThread.join();

        if (logicError != nullptr) {
            std::rethrow_exception(logicError);
        }
        if (renderError != nullptr) {
            std::rethrow_exception(renderError);
        }
    } catch (const std::exception& exception) {
        std::fprintf(stderr, "Demo: %s\n", exception.what());
        return 1;
    }

    return 0;
}
```

- The initial window position, size, title, and resizability come from
  `data.json.engine.graphics.window`, and the initial audio configuration comes
  from `data.json.engine.audio`. They are passed to `Engine` through the
  generated `projectEngineProperties()` and consumed by the graphics part and
  the audio part respectively.
- When `x`/`y` are null, the graphics part centers the window in the primary
  display's work area. `masterVolume`/`muted` are startup defaults; they can be
  changed at runtime through `engine.audio()` but are not written back to the
  project.
- The asset root is
  `<parent directory of the Bin directory containing the exe>/Assets`; set it
  before constructing `EngineState` (the model's `loadModel` needs it).
- `EngineState` must be declared before `Engine` (so that `Engine` is destroyed
  first, triggering the behaviors' `onDestroy`).
- The logic thread runs at a fixed 1/60 step, and the render thread calls
  `render()`. Exception handling follows `src/test/main.cpp`.
- `Threads::Threads` is required, and the SDK's `engineg.dll` must be linked
  (MinGW can link the DLL directly; the SDK provides no import library).

### 4.5 `EngineProperties.hpp`

A read-only configuration header generated from `data.json.engine` and included
by `main.cpp` (rebuilt entirely by the generator):

```cpp
#pragma once

#include <engine/EngineProperties.hpp>

inline EngineProperties projectEngineProperties() {
    EngineProperties properties;
    properties.graphics.window.x = std::nullopt;   // or an integer desktop coordinate
    properties.graphics.window.y = std::nullopt;
    properties.graphics.window.width = 1600;
    properties.graphics.window.height = 900;
    properties.graphics.window.title = "Demo";
    properties.graphics.window.resizable = true;
    properties.audio.pipeline = "Audio/pipeline.json";
    properties.audio.masterVolume = 0.85f;
    properties.audio.muted = false;
    return properties;
}
```

- `EngineProperties` is defined in the SDK public header
  `<engine/EngineProperties.hpp>`; the generated header only fills in values and
  does not redeclare the struct.
- The `Engine` constructor signature is extended to
  `Engine(BasicObject* root3D, BasicObject2D* root2D, const EngineProperties& properties)`;
  the old width/height/title constructor remains as a transitional overload for
  samples and editor previews.
- Fields, defaults, v1 migration, and the engine's two-part structure follow
  [Project Properties and Engine Composition](project-properties.md).

## 5. Regeneration strategy

1. Read and fully validate `Objects/` (write nothing if validation fails).
2. Generate all files in memory.
3. Write `Generated/**`: write each file to `.tmp` first, then replace it. After
   regeneration, delete stale class files according to `.manifest.json` (for
   objects that were renamed, removed, or changed class).
4. `.manifest.json` records `generator`, `version=1`, and the file list
   (relative to `Generated/`).
5. The generator never writes `Objects/`, `Assets/`, `CMakeLists.txt`, or
   `.gitignore`.
6. `--check` mode compares only and writes nothing.

## 6. Validation

| Case | Handling |
| --- | --- |
| `data.json` / `Objects/engine.json` missing, malformed, or version too high | Reject; `data.json` accepts v1 (migrated) and v2, and rejects higher versions |
| `engine.graphics.window` has `width/height <= 0`, `x/y` is not an integer or null, or `resizable` is not a boolean | Reject |
| `engine.audio.pipeline` is absolute or escapes `Assets/`; `masterVolume` is outside `[0,1]`; `muted` is not a boolean | Reject |
| The pipeline file referenced by `engine.audio.pipeline` is missing, unreadable, or cannot be mapped to OpenAL EFX | Missing: warning (the runtime falls back to the built-in pipeline); present but invalid: validation error |
| An `Objects` file id does not match the file name, or fields are missing | Reject |
| A root id is missing, is not a root, multiple roots exist, or an object is unreachable | Reject |
| `parent`/`children` are inconsistent or form a cycle | Reject |
| `world` does not match props (for example, `rect`/`canvas` on a 3D object, `mesh`/`camera` on a 2D object); an unknown props key is present | Reject |
| A class name is invalid, reserved, or duplicated (including scripts and `EngineState`) | Reject |
| `mesh` lacks `source`; `camera` parameters are invalid; `light` fields are missing; `shader` lacks `config` | Reject |
| An object with `animator` has no `mesh` prop | Warning (the engine warns once and skips) |
| `animator.clip` is non-empty but the model has no such clip; the model has no skeleton/animation; `.egm` uses `animator` | Warning (a script's `onInit` may inject the clip; the engine falls back to the rest pose; `.egm` skeleton/animation are not implemented yet) |
| An unknown key appears in `props`, `props` is not an object, or `behavior` is not an array of paths | Reject |
| The shader used by a skinned mesh lacks a usable `skinVertex` | Warning (the default shader includes a skinning variant; otherwise fall back to the bind pose) |
| 2D `width/height <= 0`; `rect` lacks color | Reject |
| `props.graphicPipeInput.pipe` / `props.canvas.pipe` points to a nonexistent pipe; the same pipe is referenced by multiple cameras or multiple canvases | Reject |
| The canvas's `image` input or the camera's `targetWidth`/`targetHeight` inputs are not connected | Reject |
| `propertyPipes` points to a nonexistent object/port or has a port type mismatch; the same port is connected by multiple pipes; dynamic image connections contain a cycle | Reject |
| An object with `graphicPipeInput` has no `camera` prop; an object with a `canvas` prop is not 2D | Reject/warn (see above) |
| The script for a behavior path is missing, its class name does not match, its base class does not match the world, it is attached twice, or it is not under `Scripts/` | Reject |
| `mesh` has no `shader` prop | Warning (the engine will not render the mesh) |
| An object attaches duplicate scripts or has names that differ only by case | Reject |
| `rayTracingSupersampling` is not an integer ≥ 1 | Reject |
| Camera `raytracingShader` config is missing, is not JSON, lacks the `shader` field, or the compute SPIR-V is missing | Warning |
| `skyboxMode` is not a known value; `skyboxTime`/`skyboxVariant` is not int32; `clearColor` is not four finite numbers; `clearColor.a` is outside `[0,1]`; `skybox` is absolute or escapes `Assets/Skyboxes/` | Reject |
| In `cubemap`/`shader` modes, `skybox` is empty; the JSON is missing, unreadable, or malformed; a cubemap face path is invalid, or a non-empty path points to a missing file; the shader JSON lacks `fragment` or a referenced SPV is missing | Warning (renderer fallback) |
| Camera has no `graphicPipeInput` / pipe is empty, or canvas has no `canvas.pipe` | Warning |
| 2D z is duplicated within the same group (rect / canvas) | Warning (behavior is undefined) |
| No 3D camera | Warning (engine default camera) |
| Lights > 8, textures > 16 | Warning (engine limits) |
| Model/shader file does not exist | Warning (the build or runtime may fail) |
| `Assets/Images` is empty or missing | No error; the generator uses only `Scripts/` and does not read Images |
| Old `pipes` fields `imageWidth`/`imageHeight` | Accepted and ignored when reading; image size is determined by the canvas/camera ports at runtime |

## 7. Contract with the engine/SDK

| Generated code depends on | Provided by |
| --- | --- |
| Engine public headers (`<engine/...>`), the `EngineG::engineg` imported target | SDK bundled with the editor (`engineg.dll`) |
| `BasicObject`/`BasicObject2D`/`Root2D`, property types, `MonoBehavior`/`MonoBehavior2D`, `GraphicPipe`/`Canvas` | `engineg.dll` (already SHARED; exports and SDK packaging pending) |
| The four aggregate methods (including `onReversedUpdate`/`onReversedRender`) and `using` disambiguation | Available |
| `onInit` and the six-hook behavior lifecycle (including post-order callbacks) | Available (`onInit` runs before the window and Vulkan are created) |
| `AnimatorProp`, `Skeleton`, `Mesh` skeleton/influence/clip, `AnimationRuntime`, raster/ray-traced skinning | Available (Assimp path); `.egm` skeleton/animation pending |
| `EngineProperties`/`EngineWindowProperties`/`EngineGraphicsProperties`/`EngineAudioProperties` (`<engine/EngineProperties.hpp>`) | Planned addition (see [Project Properties and Engine Composition](project-properties.md)) |
| `Engine(BasicObject*, BasicObject2D*, const EngineProperties&)`, `properties()`, `graphics()`, `audio()`, `update(dt)`, `render()` | Constructor and two-part interface are planned additions; the old `(w,h,title)` constructor remains as a transitional overload |
| `engineg::setAssetRoot(path)` | New (free function exported by the SDK) |
| Consistent toolchain: C++17, the same MinGW runtime, ABI match between `engineg.dll` and the generated project | the SDK's `toolchain.json` |

Generated projects use `find_package(EngineG CONFIG REQUIRED)` +
`engineg_add_project(Demo)` and do not access the EngineG source tree.

## 8. Example

Root `data.json`: `name=Demo, target=Demo`; `engine.graphics.window` defaults to
1600x900, centered, and resizable; `engine.audio` uses the default pipeline and
volume/mute settings.

`Objects/`:

```text
Objects/
├─ engine.json       # roots{world3D:1, ui2D:2}, pipes[{id:1, ...}]
├─ 1.json            # Root3D (group)
├─ 2.json            # Root2D (group)
├─ 3.json            # MainCamera (camera, script CameraOrbit)
├─ 4.json            # Sun (light)
├─ 5.json            # Table (mesh, script Spin)
├─ 6.json            # GameCanvas (props.canvas.pipe=1)
└─ 7.json            # Panel (rect, script UiHover)
```

Output:

```text
Generated/
├─ Classes/Root3D.hpp|.cpp
├─ Classes/Root2D.hpp|.cpp
├─ Classes/MainCamera.hpp|.cpp
├─ Classes/Sun.hpp|.cpp
├─ Classes/Table.hpp|.cpp
├─ Classes/GameCanvas.hpp|.cpp
├─ Classes/Panel.hpp|.cpp
├─ EngineState.hpp|.cpp
├─ EngineProperties.hpp
├─ main.cpp
└─ .manifest.json
```

## 9. Extension points (not in v4)

- A single-threaded option for generated code;
- Image asset properties (engine-side consumption of `Assets/Images`);
- Incremental code generation output for `Objects` file changes (currently a
  full rewrite);
- ABI checks and runtime version queries negotiated through SDK versions.
