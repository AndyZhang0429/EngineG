# EngineG Project Properties and Engine Composition

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/project-properties.md)
> Status: Implemented (updated 2026-12-26)
> Related: [Project Structure Design](project-structure.md) · [Editor Design](editor.md) · [Audio/Video Export Design](audio-video-export.md)

## Overview

Project properties and engine composition define the project's engine defaults and the structure and interfaces of the Engine's graphics and audio parts.

## Design Details

- Project identity and engine defaults belong to project properties; default window, audio, and logic frame-rate settings are stored there.
- Legacy project data is migrated to the new engine-property group when read; invalid versions or fields are rejected.
- The engine receives and owns read-only project properties at construction and creates the window and audio system from them; runtime changes are not written back to the project.
- At runtime, the engine is split into graphics and audio parts that share lifecycle and thread boundaries.
- Generated programs use project properties at startup; runtime state and local editor state are not project properties.

### 1. Goals and ownership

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

### 2. `data.json` v2 (project properties)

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
      "masterVolume": 0.85,
      "muted": false
    },
    "logic": {
      "frameRate": 60
    }
  }
}
```

#### 2.1 `engine.graphics.window` (default window properties)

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
height defined here; see [Audio/Video Export Design](audio-video-export.md).

#### 2.2 `engine.audio` (default audio configuration)

| Field | Type | Default | Description |
| --- | --- | --- | --- |
| `masterVolume` | number [0,1] | `0.85` | Master output volume at startup; can be changed at runtime through `AudioControl::setMasterVolume()` |
| `muted` | bool | `false` | Whether audio starts muted; can be changed at runtime through `AudioControl::setMuted()` |

Responsibilities:

- Global audio settings (sample rate, voice limit, acoustic quality, and
  OpenAL Doppler) live with the audio node graph (`audioTools` / `audioLinks`)
  in `audioPipeline` inside `Objects/engine.json` and are saved with the
  project; there is no `Assets/Audio/pipeline.json` asset;
- `data.json.engine.audio` stores only startup defaults: master output volume
  and mute state;
- The output master volume is initialized from the project property
  `masterVolume` and changed at runtime through `AudioControl`;
- Fields owned by sources (`audioEmitter` / `audioSource2D` / `recorder` /
  `acoustic`) still belong to `Objects/<id>.json`, not to project properties.

`engine.graphics` and `engine.audio` are open groups: future engine-level
properties (such as display/quality options or more audio defaults) go directly
into the corresponding group; editor-local settings that do not belong to the
engine are never written to `data.json`.

#### 2.3 `engine.logic` (logic frame rate)

| Field | Type | Default | Description |
| --- | --- | --- | --- |
| `frameRate` | number (double), > 0 | `60` | Runtime logic frame rate (Hz), fractional values allowed, with no upper limit; invalid input (non-positive or non-finite) falls back to 60. Each logic step advances exactly `1 / frameRate` seconds |

Generated programs and the editor's in-process game runtime step logic at this fixed rate; rendering continues at the display refresh rate. Higher rates update behaviors more often, while lower rates advance more time per step.

#### 2.4 Version and migration

- `format` remains `engineg.data` and `version` rises to `2`; newer versions
  are rejected.
- When v1 is read, it migrates automatically to v2:
  - top-level `window { width, height, title }` → `engine.graphics.window`, with
    `x: null`, `y: null`, and `resizable: true` added;
  - `engine.audio` and `engine.logic` use the defaults in the tables above;
  - the in-memory data is upgraded to v2, and saving or exporting writes v2;
    import accepts both v1 and v2.
- v2 rejects a top-level `window` field and unknown fields in
  `engine.graphics` / `engine.audio` / `engine.logic` (matching the existing strict schema
  style).
- Opening, importing, validation, and the generator all use the normalized v2
  structure; v1 data appears only at the read boundary.

### 3. EngineProperties and generated code

#### 3.1 C++ property types (public header `engine/EngineProperties.hpp`)

- Field names and defaults correspond one-to-one with `data.json.engine`;
- The properties are value types, copied into the engine when `Engine` is
  constructed; `Engine` does not depend on the editor's JSON parser and does not
  read `data.json` at runtime;
- The editor data layer reuses the same semantics (`ProjectData.engine` holds
  the corresponding fields), avoiding two schemas.

#### 3.2 Generated artifacts

The generator adds `Generated/EngineProperties.hpp` (added to `.manifest.json`):

Generated `main.cpp`:

- The generator only reads `data.json.engine` (if it is v1, it migrates per
  §2.3) and does not modify user data;
- `EngineProperties.hpp` is fully rebuilt by the generator and must not be
  edited by hand;
- The asset root must still be set before `EngineState` / `Engine`, so that the
  model/shader and audio asset lookups resolve relative to `Assets/`.

#### 3.3 Runtime rules

- `engine.properties()` returns the read-only `EngineProperties` captured at
  construction;
- Only state managed by explicit APIs can change at runtime: window size and
  position are changed by the window system, and audio output is changed by
  `engine.audio().setMasterVolume()` / `setMuted()`; these runtime changes are
  never written back to project properties;
- `engine.logic.frameRate` is read by generated programs and by the editor's
  game runtime to drive their fixed-timestep logic loops;
- The embedded Scene/static Game preview `Engine` in the editor uses the editor's own
  preview properties (an embedded editor window) and does not play audio; it
  does not use the project's default window position/size. A game test or
  generated program uses the project's audio configuration; only generated
  programs (run after building, or launched externally) use the project's
  `EngineProperties`;
- Scripts can read project properties through `engine().properties()` and
  access both parts through `engine().audio()` / `engine().graphics()`.

### 4. Engine composition: graphics and audio parts

#### 4.1 Structure

```mermaid
flowchart TB
    data["data.json.engine<br/>EngineProperties"] --> gen["Generated/EngineProperties.hpp"]
    gen --> engine
    state["EngineState (generated object tree)"] --> engine
    subgraph engine["Engine (facade: shared scene roots, update, behavior lifecycle)"]
        facade["Engine<br/>properties() / update(dt) / shouldClose()"]
        gfx["graphics part GraphicsSystem<br/>window / Vulkan / rendering / graphics resources"]
        aud["audio part AudioSystem<br/>OpenAL Soft / decoding / 2D graph / acoustics"]
        facade --> gfx
        facade --> aud
    end
```

`Engine` remains a facade externally and internally consists of only two
runtime parts:

| Part | Responsibilities |
| --- | --- |
| Graphics part `GraphicsSystem` | Creates the window from `properties.graphics.window` (position/size/title/resizable); GLFW/Vulkan context, renderer, graphics resource cache, cameras/previews, `render()`, and graphics reload |
| Audio part `AudioSystem` | Initializes OpenAL Soft, applies the 2D audio graph and global audio settings, and sets initial volume/mute; PCM decoding and buffer queues, 3D/2D sources, recorder listener, acoustic tracing, 2D graph mixing, and 3D spatialization (see [Audio System Design](audio.md)) |

Shared scene roots, the `EngineState` object tree, behavior lifecycle,
`update(dt)` scheduling, and thread synchronization remain the responsibility of
the `Engine` facade; they are not a third "part" and only coordinate graphics
and audio.

#### 4.2 Interface plan

The old constructor overload `Engine(root3D, root2D, width, height, title)` is
kept during the transition for `src/test` samples and editor previews, using
those arguments to build default `EngineProperties`; generated programs and new
code use only the `EngineProperties` constructor.

#### 4.3 Lifecycle and threads

1. `Engine` stores `properties`; it first runs each behavior's `attach` / `init`
   (`onInit`, before the window/Vulkan; behavior scripts can set source
   properties).
2. Construct the **graphics part**: create the window and Vulkan resources from
   `properties.graphics.window`; the part handles window centering and position
   clamping; initialization failure throws an exception (matching current
   behavior).
3. Start each behavior's `onStart`.
4. Construct and start the **audio part**: initialize OpenAL Soft (with no device
   or a missing library, degrade to disabled audio and warn without preventing
   the graphics part from starting), apply `masterVolume` and `muted`, apply
   `EngineState::audioGraph()` / `audioPipeline()`, and publish the initial
   `AudioSceneSnapshot`.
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
window is embedded in the main window, and Scene preview is muted; audio is
enabled only while a game test is running). Only a generated program or game
test uses the project audio configuration in `Generated/EngineProperties.hpp`.

### 5. Editor and validation impact

- **New Project dialog**: add `Window default X` and `Window default Y`
  (optional; blank centers the window), `Resizable`, and the logic frame rate; the window default
  title, width, and height fields are unchanged; global audio uses the default
  `audioPipeline` in `engine.json`, with `masterVolume=0.85` and `muted=false`.
- **Project panel and project property editing**: shows and edits all
  `data.json.engine.graphics.window` fields, `engine.audio` (masterVolume,
  muted), and `engine.logic.frameRate`; commits go through `SetProjectCommand`, and saving
  writes v2.
- **Validation**:
  - `window.width/height > 0`; `x`/`y` are null or integers; `title` is a
    string; `resizable` is a boolean;
  - validate `audioPipeline` and the audio node graph per the audio design;
    the legacy `data.json.engine.audio.pipeline` path is no longer used;
  - `masterVolume ∈ [0,1]`; `muted` is a boolean;
  - `logic.frameRate` is a finite floating-point number (double) > 0, fractional values allowed, with no upper limit;
  - v1 migrates automatically; v2 rejects a top-level `window` field and
    unknown fields inside `engine`.
- **Generator**: reads and normalizes v2, generates
  `Generated/EngineProperties.hpp`; `main.cpp` uses it to construct `Engine`;
  `--check` compares that file.
- **Tests** (when implemented later): `data.json` v1→v2 migration, defaults,
  validation of invalid window/audio properties, generated header contents,
  `Engine` creating the window and audio defaults from properties,
  `engine.properties()` read-only behavior, and editor panel round trips.

### 6. Open questions

1. When `x`/`y` are `null`, should the window always be centered on the primary
   monitor, or should it use the platform default position in multi-monitor
   setups?
2. How should an in-editor game test apply the project's `engine.audio`
   startup volume and mute defaults?
3. When should a `data.json` v1 file be written back as v2: only when the user
   saves, or immediately when an old project is opened? (Leaning: normalize in
   memory on open and write v2 on the first save.)

## Items

- [x] Implement project identity and engine properties in `data.json` v2 (default window properties and default audio configuration).
- [x] Implement `data.json` version upgrades, automatic migration, and strict field validation.
- [x] Make the engine own read-only project properties and use them to initialize the window and audio.
- [x] Implement the composition, interfaces, lifecycle, and thread boundaries of the graphics and audio parts.
- [x] Implement editor editing, round-trip saving, and validation of project properties.
- [x] Make generated programs run from project properties without reading configuration at runtime.
