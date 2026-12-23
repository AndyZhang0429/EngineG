# EngineG Project Properties and Engine Composition

> Language: English (United States) · [简体中文](../../zh-CN/design/project-properties.md)
> Status: Planning draft (updated 2026-12-23)
> Related: [Project Structure Design](project-structure.md) ·
> [Editor Design](editor-design.md) · [Code Generation Specification](codegen-spec.md) ·
> [Audio System Design](audio-design.md) · [Development Plan](plan.md) ·
> [Audio/Video Export Design](media-export-design.md)
> Implementation status: This document defines the target design; the current
> C++ implementation still uses `data.json` v1 and the old `Engine` construction
> form. Adoption will proceed in stages per this plan.

## 1. Goals and ownership

- `data.json` stores **project properties**: the project identity (`name` /
  `target`) and **engine properties** (`engine`).
- Engine properties are split into the **graphics part (`engine.graphics`)** and
  the **audio part (`engine.audio`)**, corresponding one-to-one with the two
  runtime parts of `Engine`.
- Properties belong to the engine: `Engine` receives and holds
  `EngineProperties` on construction and exposes it read-only through
  `engine.properties()`; generated programs no longer pass window parameters as
  scattered constructor arguments and do not re-read `data.json` at runtime.
- The editor is responsible only for editing and validation; the generator
  compiles `data.json.engine` into `Generated/EngineProperties.hpp`, which the
  generated `main.cpp` passes to `Engine`.
- Local UI state (recent projects, panel layout, shortcuts, editor language)
  still lives in `%APPDATA%/EngineG/editor.json`; it is not a project property
  and does not enter the engine.

## 2. `data.json` v2 (project properties)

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

### 2.1 `engine.graphics.window` (default window properties)

| Field | Type | Default | Description |
| --- | --- | --- | --- |
| `x` | int or null | `null` | Desktop coordinates (pixels) of the generated program window's top-left corner; `null`/omitted centers it in the primary monitor's work area |
| `y` | int or null | `null` | Same as `x`; when coordinates are provided, the platform clamps the window to the visible work area so it cannot end up entirely off-screen |
| `width` | int | `1600` | Initial window width; must be greater than 0 |
| `height` | int | `900` | Initial window height; must be greater than 0 |
| `title` | string | project `name` | Initial window title; an empty string falls back to the project name |
| `resizable` | bool | `true` | Whether the user can resize the window |

Window properties take effect only when the graphics part creates the window;
runtime resizing by the user is handled by the window system and is not written
back to project properties.

Audio/video export output width and height also use the default window width and
height defined here; see [Audio/Video Export Design](media-export-design.md).

### 2.2 `engine.audio` (default audio configuration)

| Field | Type | Default | Description |
| --- | --- | --- | --- |
| `pipeline` | string | `"Audio/pipeline.json"` | Audio pipeline asset path relative to `Assets/`; absolute paths and `..` are forbidden; if the file is missing, the runtime falls back to the built-in default pipeline |
| `masterVolume` | number [0,1] | `0.85` | Master output volume at startup; can be changed at runtime through `AudioControl::setMasterVolume()` |
| `muted` | bool | `false` | Whether audio starts muted; can be changed at runtime through `AudioControl::setMuted()` |

Responsibilities:

- `pipeline.json` (`Assets/Audio/pipeline.json`) describes the mix graph itself:
  buses/sends/effects, EFX mapping, acoustic quality, OpenAL Doppler, and source
  limits;
- `data.json.engine.audio` stores only startup defaults: pipeline asset
  location, master output volume, and mute state;
- `pipeline.json` no longer stores the output master volume; `Master` is the
  implicit final output bus, and the output master volume is initialized from
  the project property `masterVolume`;
- Fields owned by sources (`audioEmitter` / `audioSource2D` / `recorder` /
  `acoustic`) still belong to `Objects/<id>.json`, not to project properties.

`engine.graphics` and `engine.audio` are open groups: future engine-level
properties (such as display/quality options or more audio defaults) go directly
into the corresponding group; editor-local settings that do not belong to the
engine are never written to `data.json`.

### 2.3 Version and migration

- `format` remains `engineg.data` and `version` rises to `2`; newer versions
  are rejected.
- When v1 is read, it migrates automatically to v2:
  - top-level `window { width, height, title }` → `engine.graphics.window`, with
    `x: null`, `y: null`, and `resizable: true` added;
  - `engine.audio` uses the defaults in the table above;
  - the in-memory data is upgraded to v2, and saving or exporting writes v2;
    import accepts both v1 and v2.
- v2 rejects a top-level `window` field and unknown fields in
  `engine.graphics` / `engine.audio` (matching the existing strict schema
  style).
- Opening, importing, validation, and the generator all use the normalized v2
  structure; v1 data appears only at the read boundary.

## 3. EngineProperties and generated code

### 3.1 C++ property types (public header `engine/EngineProperties.hpp`)

```cpp
struct EngineWindowProperties {
    std::optional<int> x;
    std::optional<int> y;
    int width = 1600;
    int height = 900;
    std::string title = "Demo";
    bool resizable = true;
};

struct EngineGraphicsProperties {
    EngineWindowProperties window;
};

struct EngineAudioProperties {
    std::string pipeline = "Audio/pipeline.json";
    float masterVolume = 0.85f;
    bool muted = false;
};

struct EngineProperties {
    EngineGraphicsProperties graphics;
    EngineAudioProperties audio;
};
```

- Field names and defaults correspond one-to-one with `data.json.engine`;
- The properties are value types, copied into the engine when `Engine` is
  constructed; `Engine` does not depend on the editor's JSON parser and does not
  read `data.json` at runtime;
- The editor data layer reuses the same semantics (`ProjectData.engine` holds
  the corresponding fields), avoiding two schemas.

### 3.2 Generated artifacts

The generator adds `Generated/EngineProperties.hpp` (added to `.manifest.json`):

```cpp
#pragma once

#include <engine/EngineProperties.hpp>

inline EngineProperties projectEngineProperties() {
    EngineProperties properties;
    properties.graphics.window.x = std::nullopt;   // or an integer coordinate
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

Generated `main.cpp`:

```cpp
engineg::setAssetRoot(projectRoot / "Assets");

EngineState state;
Engine engine(state.root3D(), state.root2D(), projectEngineProperties());
```

- The generator only reads `data.json.engine` (if it is v1, it migrates per
  §2.3) and does not modify user data;
- `EngineProperties.hpp` is fully rebuilt by the generator and must not be
  edited by hand;
- The asset root must still be set before `EngineState` / `Engine`, so that the
  audio pipeline path and model/shader lookups resolve relative to `Assets/`.

### 3.3 Runtime rules

- `engine.properties()` returns the read-only `EngineProperties` captured at
  construction;
- Only state managed by explicit APIs can change at runtime: window size and
  position are changed by the window system, and audio output is changed by
  `engine.audio().setMasterVolume()` / `setMuted()`; these runtime changes are
  never written back to project properties;
- The embedded Scene/Game preview `Engine` in the editor uses the editor's own
  preview properties (an embedded editor window and the Audio Preview toggle)
  rather than the project's default window position/size; only generated
  programs (run after building, or launched externally) use the project's
  `EngineProperties`;
- Scripts can read project properties through `engine().properties()` and
  access both parts through `engine().audio()` / `engine().graphics()`.

## 4. Engine composition: graphics and audio parts

### 4.1 Structure

```mermaid
flowchart TB
    data["data.json.engine<br/>EngineProperties"] --> gen["Generated/EngineProperties.hpp"]
    gen --> engine
    state["EngineState (generated object tree)"] --> engine
    subgraph engine["Engine (facade: shared scene roots, update, behavior lifecycle)"]
        facade["Engine<br/>properties() / update(dt) / shouldClose()"]
        gfx["graphics part GraphicsSystem<br/>window / Vulkan / rendering / graphics resources"]
        aud["audio part AudioSystem<br/>OpenAL Soft / decoding / sources / acoustics / EFX"]
        facade --> gfx
        facade --> aud
    end
```

`Engine` remains a facade externally and internally consists of only two
runtime parts:

| Part | Responsibilities |
| --- | --- |
| Graphics part `GraphicsSystem` | Creates the window from `properties.graphics.window` (position/size/title/resizable); GLFW/Vulkan context, renderer, graphics resource cache, cameras/previews, `render()`, and graphics reload |
| Audio part `AudioSystem` | Initializes OpenAL Soft from `properties.audio`, loads the pipeline asset, and sets initial volume/mute; PCM decoding and buffer queues, 3D/2D sources, recorder listener, acoustic tracing, and EFX mapping (see [Audio System Design](audio-design.md)) |

Shared scene roots, the `EngineState` object tree, behavior lifecycle,
`update(dt)` scheduling, and thread synchronization remain the responsibility of
the `Engine` facade; they are not a third "part" and only coordinate graphics
and audio.

### 4.2 Interface plan

```cpp
class GraphicsSystem; // window/rendering responsibilities extracted from the former Engine::Impl
class AudioSystem;    // audio part, returned by engine().audio()

class Engine {
public:
    Engine(
        BasicObject* root3D,
        BasicObject2D* root2D,
        const EngineProperties& properties
    );
    ~Engine();

    const EngineProperties& properties() const;
    GraphicsSystem& graphics();
    const GraphicsSystem& graphics() const;
    AudioSystem& audio();
    const AudioSystem& audio() const;

    // Existing graphics APIs remain as compatibility entry points forwarding to GraphicsSystem:
    GLFWwindow* window() const;
    EngineRenderContext renderContext() const;
    void render();
    void reloadSceneAssets();
    void setPreviewCamera(BasicObject* camera);
    void setUiOverlay(...);
    // ...
};
```

The old constructor overload `Engine(root3D, root2D, width, height, title)` is
kept during the transition for `src/test` samples and editor previews, using
those arguments to build default `EngineProperties`; generated programs and new
code use only the `EngineProperties` constructor.

### 4.3 Lifecycle and threads

1. `Engine` stores `properties`; it first runs each behavior's `attach` / `init`
   (`onInit`, before the window/Vulkan; behavior scripts can set source
   properties).
2. Construct the **graphics part**: create the window and Vulkan resources from
   `properties.graphics.window`; the part handles window centering and position
   clamping; initialization failure throws an exception (matching current
   behavior).
3. Start each behavior's `onStart`.
4. Construct and start the **audio part**: resolve `properties.audio.pipeline`
   (relative to the asset root), initialize OpenAL Soft (with no device or a
   missing library, degrade to disabled audio and warn without preventing the
   graphics part from starting), apply `masterVolume` and `muted`, and publish
   the initial `AudioSceneSnapshot`.
5. Runtime: the logic thread calls `engine.update(dt)` (behaviors, animation,
   and audio snapshots); the render thread calls `engine.render()` (forwarded to
   the graphics part); the audio part runs independently on the OpenAL Soft
   mixing thread and the engine audio service thread.
6. Destruction: first trigger each behavior's `onDestroy`/`detach`, then stop
   and destroy the **audio part** (audio service thread, acoustics worker,
   OpenAL context), and finally destroy the **graphics part**
   (Vulkan/GLFW/window). `EngineState` must outlive `Engine` (declare
   `EngineState` first in the generated `main.cpp`).

The editor preview `Engine` is owned by `EditorApp` and still uses the same
two-part structure, but its properties come from the editor itself (the preview
window is embedded in the main window, and audio is muted by default and
controlled by Audio Preview). Only a generated program's `Engine` uses the
project properties in `Generated/EngineProperties.hpp`.

## 5. Editor and validation impact

- **New Project dialog**: add `Window default X` and `Window default Y`
  (optional; blank centers the window) and `Resizable`; the window default
  title, width, and height fields are unchanged; audio defaults to
  `Audio/pipeline.json`, `masterVolume=0.85`, and `muted=false`.
- **Project panel and project property editing**: shows and edits all
  `data.json.engine.graphics.window` fields and `engine.audio` (pipeline path,
  masterVolume, muted); commits go through `SetProjectCommand`, and saving
  writes v2.
- **Validation**:
  - `window.width/height > 0`; `x`/`y` are null or integers; `title` is a
    string; `resizable` is a boolean;
  - `audio.pipeline` must be a relative path that does not escape `Assets/`; if
    the file exists, validate the pipeline-to-OpenAL-EFX mapping per the audio
    design; if it is missing, warn (the runtime falls back to the built-in
    pipeline);
  - `masterVolume ∈ [0,1]`; `muted` is a boolean;
  - v1 migrates automatically; v2 rejects a top-level `window` field and
    unknown fields inside `engine`.
- **Generator**: reads and normalizes v2, generates
  `Generated/EngineProperties.hpp`; `main.cpp` uses it to construct `Engine`;
  `--check` compares that file.
- **Tests** (when implemented later): `data.json` v1→v2 migration, defaults,
  validation of invalid window/audio properties, generated header contents,
  `Engine` creating the window and audio defaults from properties,
  `engine.properties()` read-only behavior, and editor panel round trips.

## 6. Open questions

1. When `x`/`y` are `null`, should the window always be centered on the primary
   monitor, or should it use the platform default position in multi-monitor
   setups?
2. Should the Game preview in the editor apply the project's `engine.audio`
   (pipeline/volume) defaults, or should Audio Preview control everything?
3. When should a `data.json` v1 file be written back as v2: only when the user
   saves, or immediately when an old project is opened? (Leaning: normalize in
   memory on open and write v2 on the first save.)
