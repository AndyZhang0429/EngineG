# EngineG Audio/Video Export Design

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/audio-video-export.md)
> Status: Planning draft (updated 2026-12-24)
> Related: [Development Plan](../plan.md) · [Editor Design](editor.md) · [Audio System Design](audio.md) · [Project Properties and Engine Composition](project-properties.md)

## Overview

Audio/video export defines camera and recorder preview/export configuration, Engine capability queries, camera rendering options, and export job parameters.

## Design Details

- Each camera and recorder stores two complete configuration sets, preview and export; preview and export each use their corresponding set.
- Legacy single-set data is migrated to two sets with identical initial values when read.
- The drop-down in each property block selects the configuration set being edited; preview and export behavior stays unchanged.
- Engine capability queries reflect the current device, driver, and build; their results drive UI hints, option states, and validation without changing saved configuration.
- Camera configuration includes options to try hardware ray tracing and choose a DLSS mode; capability and parameter validation runs before export.
- Export jobs specify sample rate, logic frame rate, render frame rate, and simulation frames/time; output size uses the project default window size; containers, encoders, and the export UI are left to later design.

### 1. Goals and boundaries

Goals:

- Provide one configuration model for future audio/video export: `CameraProp` and `RecorderProp` each store two configuration sets—**Preview (Default)** and **Export (Default)**.
- The Preview (Default) configuration is used only for project preview; the Export (Default) configuration is used only for audio/video export.
- The two sets never fall back to each other, merge, or synchronize automatically.
- `Engine` exposes feasibility queries for hardware ray tracing and DLSS.
- Camera configurations gain the `tryHardwareRayTracing` and `dlssMode` options.
- The editor adds a drop-down at the top-right of each Camera and Recorder property block to switch the configuration set currently viewed and edited.
- The export job explicitly specifies the audio sample rate, logic frame rate, render frame rate, and simulation frames/time; the export output size uses the project default window size.

This document does not define:

- Export containers, video/audio encoders, bitrates, and output paths;
- The export UI, progress display, or cancellation rules;
- The concrete DLSS integration, scale factors, Ray Reconstruction, or other extra modes;
- Named configuration sets beyond the two built-in sets.

"Default" in "Preview (Default)" and "Export (Default)" is the name of the built-in configuration set; it is not a "restore defaults" action.

### 2. Terms and invariants

- **Project preview**: the Scene, Game, and 2D Layout previews in the editor, plus the in-editor runtime started with **Start**/**Stop** in the Game panel. Project preview reads only Preview (Default) configuration.
- **Audio/video export**: a future offline audio/video rendering job initiated by the editor. Export reads only Export (Default) configuration.
- **Configuration set**: the complete field set owned by a `CameraProp` or `RecorderProp`; JSON keys are `preview` and `export`, and C++ members are `preview` and `exportConfig` (`export` is a C++ keyword). The editor drop-down displays **Preview (Default)** and **Export (Default)**; the Simplified Chinese UI shows **预览（默认）** and **导出（默认）**.
- **Editing view**: the drop-down at the top-right of a property block selects only which configuration set is displayed and edited; it does not determine which set preview or export actually uses.

Invariants:

1. The preview path resolves only Preview (Default) configuration; the export path resolves only Export (Default) configuration.
2. When a configuration set is missing or a field is invalid, only that set's own defaults apply or a validation error is reported; the other set is never used as a fallback, fill-in, or copy source.
3. Switching the drop-down in the Inspector does not change preview or export behavior; editing one configuration set does not modify the other.
4. Shared object-level data is not copied: `transform`/`transform2D`, hierarchy, `behavior`, and scripts still have one copy.
5. Capability queries are read-only and side-effect-free; their results are never written to project configuration.

### 3. Data model for the two configuration sets

#### 3.1 CameraProp

`props.camera` changes from the current single field object to an object containing two objects, `preview` and `export`; each stores the complete camera field set plus the camera options defined in §6. Legacy single-set data is migrated on read as described in §3.3.

```json
{
  "camera": {
    "preview": {
      "fov": 1.0471975511965976,
      "near": 0.1,
      "far": 1000.0,
      "rayTracing": false,
      "tryHardwareRayTracing": true,
      "rayTracingSupersampling": 1,
      "dlssMode": "off",
      "raytracingShader": "",
      "skyboxMode": "solidColor",
      "skybox": "",
      "skyboxTime": 0,
      "skyboxVariant": 0,
      "clearColor": [0.0, 0.0, 0.0, 0.0]
    },
    "export": {
      "fov": 1.0471975511965976,
      "near": 0.1,
      "far": 1000.0,
      "rayTracing": false,
      "tryHardwareRayTracing": true,
      "rayTracingSupersampling": 1,
      "dlssMode": "off",
      "raytracingShader": "",
      "skyboxMode": "solidColor",
      "skybox": "",
      "skyboxTime": 0,
      "skyboxVariant": 0,
      "clearColor": [0.0, 0.0, 0.0, 0.0]
    }
  }
}
```

- The camera fields `fov`/`near`/`far`/`rayTracing`/`rayTracingSupersampling`/`raytracingShader`/skybox fields/`clearColor` all belong to a configuration set; the two sets store independent values.
- The new fields `tryHardwareRayTracing` and `dlssMode` are defined in §6.
- Shared fields such as object ID, name, class name, parent/children, `behavior`, and `transform` are not copied into the two sets.

#### 3.2 RecorderProp

`props.recorder` likewise changes from a single field object to an object containing `preview` and `export`, each holding the complete serializable field set of RecorderProp:

```text
"recorder": {
  "preview": { ...RecorderProp serializable fields... },
  "export":  { ...RecorderProp serializable fields... }
}
```

- The current audio design's `RecorderProp` only has position, orientation, and velocity derived from Transform; it has no independent serializable fields. The two sets may therefore be empty objects in the first version, and any future recorder fields must be defined in both sets.
- The recorder uses `preview` configuration during project preview and `export` configuration during audio/video export; position and orientation still come from the shared world transform.

#### 3.3 Defaults and migration

- New objects start both sets with each field's factory default; `tryHardwareRayTracing` defaults to `true` and `dlssMode` to `"off"`.
- When legacy single-set `camera` or `recorder` props are read, they migrate in memory to `preview`, and the same values are copied into `export` as initial values; the two sets are subsequently edited and saved independently.
- Writing always emits both complete configuration sets; a missing set must never be inferred or filled in from the other set.
- A missing or damaged configuration set uses only its own defaults or reports validation errors; it never falls back to the other set.

#### 3.4 C++ representation (planned)

- Extract the existing camera fields into `CameraConfig`, which also holds `tryHardwareRayTracing` and `dlssMode`.
- `Camera` holds `CameraConfig preview` and `CameraConfig exportConfig`; `CameraProp` still exposes `Camera camera`, so scripts access the two sets through `camera.preview.*` and `camera.exportConfig.*`.
- `RecorderConfig`, `Recorder`, and `RecorderProp` follow the same pattern.
- Legacy single-set script access (for example `camera.rayTracing`) must migrate to the corresponding configuration set; whether to provide a read-only compatibility alias is outside this document.

### 4. Configuration-set switching in the Inspector

- The title bar of each Camera and Recorder property block has a drop-down at its top-right with **Preview (Default)** and **Export (Default)**; the Simplified Chinese UI shows **预览（默认）** and **导出（默认）**.
- Selecting an entry only changes which set is displayed and edited: selecting **Export (Default)** edits and writes `export`; selecting **Preview (Default)** edits and writes `preview`.
- A property block shows **Preview (Default)** by default. The drop-down state is editor UI state; it is not written to project data or generated code.
- The two sets do not affect each other; switching the drop-down does not copy, synchronize, or restore defaults.
- The configuration set actually used for preview and export is determined by the execution path, independent of the current drop-down entry.

### 5. Engine capability queries

`Engine` adds two read-only queries; they report only the device/build capabilities of the current `Engine` instance and do not change state:

| API | Meaning |
| --- | --- |
| `bool hardwareRayTracingAvailable() const` | Whether the hardware ray-tracing path is usable on the current device and build (Vulkan 1.2 + `VK_KHR_acceleration_structure` + `VK_KHR_ray_query`, and hardware ray-tracing shaders and pipelines initialize successfully). |
| `bool dlssAvailable() const` | Whether DLSS is usable on the current device, driver, and build. Returns `false` when DLSS support was not compiled in, the required DLSS/NGX runtime is missing, or the device is unsupported. |

- The existing `bool rayTracingAvailable() const` remains and reports whether the engine's ray-tracing pipeline is available (software or hardware); it is not the hardware-specific query.
- Queries are valid after `Engine` construction, and their results are stable for the lifetime of that `Engine` instance; they return `false` if no device is available.
- The queries are read-only: they do not initialize or switch hardware ray tracing or DLSS, and they do not modify project configuration.
- The editor uses the query results to show hints and to disable or annotate currently unavailable options; it does not rewrite saved configuration because a query returns `false`.

### 6. Camera hardware ray-tracing and DLSS options

DLSS here means NVIDIA DLSS super resolution; this document defines the mode field and target behavior, while the actual integration is implemented later.

Both fields live in `CameraConfig`, so Preview (Default) and Export (Default) each hold their own copy:

| Field | Type | Default | Semantics |
| --- | --- | --- | --- |
| `tryHardwareRayTracing` | bool | `true` | When `rayTracing` is enabled, try hardware ray tracing. If `hardwareRayTracingAvailable()` is `false` or the hardware path fails to initialize, fall back to the built-in software ray-tracing path; when `false`, do not try the hardware path. |
| `dlssMode` | enum | `"off"` | DLSS mode: `off`, `quality`, `balanced`, `performance`, `ultraPerformance`. |

- `tryHardwareRayTracing` defaults to `true` to preserve the current engine behavior of preferring hardware ray tracing; it is meaningful only when `rayTracing` is `true`.
- `dlssMode` takes effect only when `dlssAvailable()` is `true`. When a non-`off` mode is configured while DLSS is unavailable:
  - the editor shows a validation warning but keeps the stored value;
  - project preview falls back to `off` and warns once;
  - audio/video export preflight fails and does not silently downgrade to `off`, so the export result never disagrees with Export (Default) configuration.
- DLSS mode is stored independently of `rayTracing`/`tryHardwareRayTracing`; which render paths DLSS can apply to (raster, ray tracing, or both) is determined by the DLSS integration.
- The `DlssMode` enum uses `Off`, `Quality`, `Balanced`, `Performance`, and `UltraPerformance`; JSON uses the corresponding lowercase mode names.

### 7. Export job parameters

An export job is a runtime task independent of preview configuration and the camera/recorder configuration sets. The following parameters belong to the export job itself, not to `CameraProp`, `RecorderProp`, or `EngineProperties`.

| Parameter | Type/unit | Semantics |
| --- | --- | --- |
| `sampleRate` | positive integer, Hz | Sample rate of the exported audio; affects only the export result and does not change the real-time preview audio device sample rate. |
| `logicFrameRate` | positive number (double), Hz | Logic simulation frame rate, fractional values allowed; each logic step advances exactly `1 / logicFrameRate` seconds, independent of the render frame rate. |
| `renderFrameRate` | positive integer, fps | Render frame rate of the output video; logic frames and render frames need not be 1:1. |
| `simulationFrames` (equivalent `simulationTime`) | positive integer frames / seconds | Simulation length. The canonical value is the simulation frame count; `simulationTime = simulationFrames / logicFrameRate` seconds. The export UI may accept simulation frames or time and convert to an integer simulation frame count using the logic frame rate. |

- Output width and height use the project's default window width and height (planned `data.json.engine.graphics.window.width` / `height`; currently the v1 top-level `window.width` / `height` in `data.json`). The export job does not provide a separate output-size setting.
- Output size does not use the editor's current window, the Game preview size, or a window size adjusted by the user at runtime.
- Simulation frames and simulation time are two input forms of the same length; storage and execution use the integer simulation frame count.
- Exact alignment and rounding between logic frames, render frames, and audio samples are left to the export implementation.

### 8. Audio/video export flow (planned)

- Audio/video export is a separate offline job that renders each camera and mixes recorder audio using Export (Default) configuration; it does not read Preview (Default) configuration.
- Project preview, including Game-panel Start/Stop, reads only Preview (Default) configuration and never `export`.
- An export job fixes the export configuration values at start; later edits do not affect an export already in progress.
- The export job specifies sample rate, logic frame rate, render frame rate, and simulation length as described in §7; output size is fixed to the project default window size. File container, encoder, bitrate, output path, exact audio/video sync rounding, and offline determinism remain for a later export design.

### 9. Code generation and validation impact

- The generator reads and writes both configuration sets for `camera` and `recorder`; generated initialization sets the fields of both sets, including `tryHardwareRayTracing` and `dlssMode`.
- Generated code uses `CameraConfig`/`RecorderConfig` and `preview`/`exportConfig`; JSON uses `preview`/`export`.
- Camera and recorder fields are validated per configuration set; error paths include the `preview` or `export` configuration-set prefix.
- Validate the `dlssMode` enum and the `tryHardwareRayTracing` type; do not auto-rewrite saved configuration when DLSS is unavailable; export preflight reports an error for an unavailable DLSS mode.
- Legacy single-set data migrates as described in §3.3; legacy script access to `camera.*`/`recorder.*` must migrate to the corresponding configuration set.
- The new public types and Engine query methods are exposed in the SDK public headers using the export scheme in [Project Structure Design](project-structure.md) §5.1.

### 10. Tests and acceptance

- Legacy single-set camera and recorder data migrates to two sets with matching initial values and independent editing afterward.
- Changing `export` configuration does not affect Scene/Game/2D Layout previews or the `preview` configuration used by **Start**/**Stop**; changing `preview` configuration does not affect export output.
- The Inspector drop-down changes only the editing view; after switching, saving, and reopening the project, both configuration sets keep their contents.
- With `tryHardwareRayTracing`, the hardware path is used when available; the software path is used as a fallback when hardware is unavailable or initialization fails; when `false`, hardware is not attempted.
- Capability queries return correct results on hardware with and without ray tracing and DLSS, and do not change device state.
- DLSS mode takes effect when available; when unavailable, preview falls back and export preflight fails without a silent downgrade.
- The export job's sample rate, logic frame rate, render frame rate, and simulation length take effect as specified, and simulation frames convert correctly to and from time.
- The export output size equals the project default window width and height, independent of editor or preview window size.
- Exported audio/video uses Export (Default) configuration; project preview always uses Preview (Default) configuration.

### 11. Open questions

1. Which fields RecorderProp's two configuration sets should contain (it currently has only Transform-derived state; are audio-export-specific fields needed?).
2. Should a standalone built executable and a game package use Preview (Default) or Export (Default) configuration?
3. Which render paths DLSS applies to (raster, ray tracing, or both), whether Ray Reconstruction or DLAA is included, and the full mode list.
4. Whether a global, linked configuration-switch entry is needed in addition to each property block's top-right drop-down.
5. Export container, encoder, bitrate, output path, exact audio/video sync rounding, and offline determinism.
6. Allowed ranges and default values for the export job parameters (sample rate, logic frame rate, render frame rate, and simulation frames/time).

## Items

- [ ] Implement two preview/export configuration sets for cameras and recorders, with independent editing and legacy migration.
- [ ] Provide a drop-down at the top-right of each property block to switch the configuration set currently edited.
- [ ] Make project preview and export use only their respective sets, with no cross-set fallback or synchronization.
- [ ] Make `Engine` provide hardware ray-tracing and DLSS availability queries.
- [ ] Provide camera options to try hardware ray tracing and choose a DLSS mode, with behavior when unavailable.
- [ ] Make export jobs accept a sample rate, logic frame rate, render frame rate, and simulation frames/time.
- [ ] Make export output size follow the project's default window width and height.
- [ ] Implement the audio/video export flow and validation in the editor, and design the export containers, encoders, and export UI.
