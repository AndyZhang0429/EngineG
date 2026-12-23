# EngineG Skybox and Camera Background Design

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/skybox-design.md)
> Status: Implemented (v1; updated 2026-12-23)
> Code documentation: [Engine](../../help/develop/src/engine/Engine.md) · [Camera](../../help/develop/src/engine/objects/properties/Camera.md)
> Related: [Editor Design](editor-design.md) · [Project Structure Design](project-structure.md)

## Overview

EngineG cameras support solid-color, cubemap, and custom-shader skyboxes, composited with alpha over the base clear color.

## Design Details

- The skybox mode determines the type of additional layer; the base clear color is always present.
- Cubemaps and shader skyboxes are two separate resource types, each with its own configuration and resource reference.
- The skybox layer composites over the base clear color with straight alpha; the alphas of the base color and texture determine final transparency.
- The raster and ray-tracing paths use the same background compositing semantics; the image-tool path treats the background as an image layer that can be composited further.
- When a resource is missing or configuration is invalid, rendering falls back to no skybox layer and shows only the base clear color.
- Skybox fields are stored in camera configuration; Inspector editing, code generation, and serialization use the same data model.

### 1. Summary

Each camera has a skybox mode enum and a base background color:

- `skyboxMode` selects one of three values:
  - `solidColor`: no skybox layer is added; the camera background is
    `clearColor`.
  - `cubemap`: loads a cubemap skybox from a JSON definition.
  - `shader`: a custom full-screen skybox shader.
- `clearColor` is always the base background color. Cubemap or shader skyboxes
  are composited over `clearColor` using alpha compositing.
- The camera stores a skybox JSON path. The JSON lives under `Assets/Skyboxes/`
  and can reference the six face images by relative path.
- In `shader` mode, two signed 32-bit integers are passed to the skybox shader:
  - `skyboxTime`: time; the unit is defined by the shader or its consumer.
  - `skyboxVariant`: variant selection; the meaning is defined by the shader or
    its consumer.
- `skyboxTime` and `skyboxVariant` are CameraProperty fields. The engine passes
  them to the shader unchanged, defines no unit, and never increments them.
- Transparency is not a separate mode; it is `solidColor` mode with
  `clearColor.a == 0.0`. In cubemap/shader mode, transparent pixels of the
  skybox layer also reveal `clearColor`; if that color is itself transparent,
  the camera pixels are transparent.
- A missing cubemap face = no image = transparent in that part of the skybox
  layer, so the solid background shows. Images with alpha are composited over
  `clearColor` with source-over.

The camera defaults are:

```json
{
    "skyboxMode": "solidColor",
    "skybox": "",
    "skyboxTime": 0,
    "skyboxVariant": 0,
    "clearColor": [0.0, 0.0, 0.0, 0.0]
}
```

Thus a camera with no skybox configured outputs a transparent background by
default, as required.

### 2. CameraProperty data model

#### 2.1 Fields

The following optional fields are added to the camera property component in
`Objects/<id>.json`:

| Field | Type | Default | Meaning |
| --- | --- | --- | --- |
| `skyboxMode` | Enum string | `"solidColor"` | Selects the skybox layer mode. |
| `skybox` | String | `""` | JSON path relative to `Assets/Skyboxes/`, used by `cubemap` and `shader`. |
| `skyboxTime` | Signed 32-bit integer | `0` | Uninterpreted shader parameter, used only in `shader` mode. |
| `skyboxVariant` | Signed 32-bit integer | `0` | Uninterpreted shader parameter, used only in `shader` mode. |
| `clearColor` | RGBA array | `[0.0, 0.0, 0.0, 0.0]` | Base background color shared by all modes. An alpha of `0.0` means transparent. |

The engine-side `Camera` struct and the editor-side `CameraPropData` mirror
these fields.
`SkyboxMode` is an enum:

It serializes to stable, readable strings:

| Enum | JSON value | Dropdown label |
| --- | --- | --- |
| `SolidColor` | `"solidColor"` | Solid Color |
| `Cubemap` | `"cubemap"` | Cubemap |
| `Shader` | `"shader"` | Skybox Shader |

`clearColor` is the initial clear color of the camera target in all modes. The
mode only determines which optional skybox layer is composited over the base
background.

| Mode | Skybox layer | Role of `clearColor` | `skyboxTime` / `skyboxVariant` |
| --- | --- | --- | --- |
| `solidColor` | None | Final background | Ignored |
| `cubemap` | Cubemap faces | Base color and missing-face fallback | Ignored |
| `shader` | Custom full-screen shader | Base color | Passed to the shader |

#### 2.2 Example

```json
{
    "fov": 1.0471975511965976,
    "near": 0.1,
    "far": 1000.0,
    "rayTracing": false,
    "rayTracingSupersampling": 1,
    "skyboxMode": "cubemap",
    "skybox": "studio/studio.json",
    "skyboxTime": 1234,
    "skyboxVariant": 3,
    "clearColor": [0.04, 0.05, 0.08, 1.0]
}
```

Even when the current mode is not `shader`, `skyboxTime` and `skyboxVariant`
are saved, so switching modes does not lose them. They are ignored in
`solidColor` and `cubemap` mode.

#### 2.3 Units and runtime updates

- `skyboxTime` and `skyboxVariant` are raw `int32_t` values. The engine must not
  scale, truncate, increment, interpret, or validate their units.
- The renderer reads the current `CameraPropData` values when collecting
  cameras. Behavior scripts or the application can change these values at
  runtime; the next frame passes the new values to the skybox shader.
- The editor does not advance `skyboxTime` automatically. For animation, a
  script (or other runtime code) updates the camera parameters using its own
  unit convention.
- Values outside the signed 32-bit range are project data parse errors.

### 3. Skybox assets

#### 3.1 Folders and path rules

The standard project directory is:

```text
Assets/Skyboxes/
```

- The camera's `skybox` field is a path relative to `Assets/Skyboxes/` and must
  end in `.json`.
- Paths may contain subdirectories.
- Absolute paths and paths that escape `Assets/Skyboxes/` via `..` are rejected.
- Image and shader paths inside a skybox JSON are resolved relative to that JSON
  file's own directory, and referred files must also reside under
  `Assets/Skyboxes/`.
- A new project creates an empty `Assets/Skyboxes/` directory.
  `Assets/Skyboxes/` is a required directory and cannot be renamed with F2.
- Renaming with F2 must also update:
  - the camera `skybox` references after a JSON file or directory is renamed;
  - the `faces` and shader paths inside skybox JSONs after an image or SPV file
    is renamed.

The camera's `skyboxMode` selects the JSON format. A cubemap JSON cannot be used
in `shader` mode and vice versa; validation reports the mismatch, and the
renderer falls back to `clearColor`.

#### 3.2 Cubemap JSON

```json
{
    "format": "engineg.skybox.cubemap",
    "version": 1,
    "faces": {
        "positiveX": "studio/right.png",
        "negativeX": "studio/left.png",
        "positiveY": "studio/top.png",
        "negativeY": null,
        "positiveZ": "studio/front.png",
        "negativeZ": ""
    }
}
```

Rules:

- `positiveX`, `negativeX`, `positiveY`, `negativeY`, `positiveZ`, and
  `negativeZ` correspond to the six world-axis directions.
- A face value may be omitted, `null`, or `""`; all three mean **no image**.
- A face without an image has skybox alpha `0.0` in that direction; it is
  transparent in the skybox layer, so the base `clearColor` shows through.
- Faces may independently have images or not. When all six have no image, the
  skybox layer is fully transparent and the camera background equals
  `clearColor`.
- Images are decoded by the existing image-loading path and used as color data
  (decoded from sRGB to linear where needed); they may have an alpha channel,
  which participates in compositing over `clearColor`.
- A written path that cannot be read produces a validation/runtime warning and
  is treated as no image. Deliberately leaving a face unfilled (no image)
  produces no warning.
- Face images should be square, and all faces that have images should have the
  same dimensions. v1 does not validate dimensions yet; each face is loaded and
  sampled at its actual size.
- The v1 implementation uses the "looking outward from the camera center"
  convention below. Images are uploaded without flipping the vertical
  coordinate, so `v = 0` is the top of the image; "right" and "up" are the
  image's right and up directions at that face's origin when viewed from the
  camera center:

  | Face | Image right | Image up |
  | --- | --- | --- |
  | `positiveX` | `+Z` | `+Y` |
  | `negativeX` | `-Z` | `+Y` |
  | `positiveY` | `+X` | `+Z` |
  | `negativeY` | `+X` | `-Z` |
  | `positiveZ` | `-X` | `+Y` |
  | `negativeZ` | `+X` | `+Y` |

  Compared with the standard OpenGL cubemap image convention, side-face images
  may need horizontal mirroring. v1 has verified left/right with six solid-color
  faces; up/down follows the table above and should still be confirmed with a
  labeled reference scene.

#### 3.3 Shader JSON

```json
{
    "format": "engineg.skybox.shader",
    "version": 1,
    "vertex": "procedural_sky.vert.spv",
    "fragment": "procedural_sky.frag.spv"
}
```

Rules:

- `fragment` is required. `vertex` is optional; when omitted, the engine's
  built-in full-screen vertex stage reconstructs the view direction.
- SPIR-V paths are resolved relative to the JSON. This shader uses a dedicated
  skybox pipeline layout and interface; it does not reuse the mesh or
  ray-tracing shader layout.
- A missing or unreadable shader or SPV produces a warning; the renderer falls
  back to no skybox layer and shows only `clearColor`.
- The shader JSON does not contain `skyboxTime` or `skyboxVariant`; those
  values come from CameraProperty and are passed through push constants.
- As with other EngineG shaders, the editor does not compile GLSL; `.spv` files
  are supplied externally.

#### 3.4 Skybox shader interface

The skybox renders a full-screen triangle and outputs a straight-alpha RGBA
layer; the engine then composites it over `clearColor`. The shader must not
premultiply `clearColor` itself; compositing is done by the engine.

Fixed per-camera values are passed through a **112-byte push constant** (not a
UBO, and no descriptor set is needed). The two camera parameters are in
`timeVariant`; v1 defines only `x` and `y`:

- `skyboxTime` and `skyboxVariant` are passed as `timeVariant.x` and
  `timeVariant.y`. They are signed 32-bit values; the shader or application
  defines their units and meaning.
- The built-in vertex stage outputs an unnormalized `vDirection` at location 0,
  so the fragment shader should call `normalize(vDirection)` first. This
  built-in stage is used when `vertex` is not set.
- A custom vertex stage must generate a full-screen triangle from
  `gl_VertexIndex` and output an unnormalized world direction in the same
  coordinate system at location 0.
- A custom fragment stage must declare the same inputs/outputs. It may use
  `vDirection` for a procedural sky or ignore the direction.
- `outColor.a` is the skybox layer alpha used when compositing over
  `clearColor`. `0.0` reveals the background color; `1.0` covers it.
- v1 passes only two 32-bit integers. `timeVariant.z` and `timeVariant.w` are
  reserved for future format/version extensions; adding parameters requires
  changing the interface/format version and must not implicitly alter this
  block.

A minimal fragment example:

Note: the pipeline layout of a v1 custom skybox shader contains no descriptor
set; do not declare additional sampler/uniform bindings. Use `cubemap` mode when
textures need to be referenced.

The built-in cubemap and solid color modes do not use this custom shader
interface.

### 4. Background compositing

#### 4.1 Layer model

The camera target is a straight-alpha RGBA image:

1. Clear the target with `clearColor` (RGBA).
2. `solidColor` mode: no additional layer; the background is `clearColor`.
3. `cubemap` mode: render the built-in cubemap skybox into a transparent RGBA
   layer. Faces with no image output alpha `0.0`.
4. `shader` mode: render the custom skybox into a transparent RGBA layer using
   the interface above; `skyboxTime` and `skyboxVariant` come from the camera.
5. Composite the skybox layer over `clearColor` with straight-alpha source-over.
6. Render the scene (rasterized or ray traced) on the resulting background.

For skybox layer `S` and base color `B`:

```text
outA = S.a + B.a * (1 - S.a)

outRGB = (S.rgb * S.a + B.rgb * B.a * (1 - S.a)) / outA
         (when outA > 0; otherwise (0, 0, 0))
```

Consequences:

- With no image (`S.a == 0`), the output is the background color `B`.
- When image alpha is less than 1, its color blends with `B`, and the resulting
  alpha includes both alphas.
- When `B.a == 0`, the final pixel is transparent where the layer is
  transparent.
- When `B.a == 1`, the final pixel is opaque where the layer is transparent.
- A transparent background is therefore represented by `clearColor.a == 0.0`
  (usually in `solidColor` mode); there is no separate `None` mode.

In the implementation, when `clearColor.a` is neither 0 nor 1, ordinary
fixed-pipeline straight-alpha blending would produce dark fringes, so it cannot
be used directly. The image-tool path renders the skybox layer to a temporary
straight-alpha texture, then uses the `skybox_composite` shader to composite it
over the camera target using the formula above, so 0, 1, and intermediate values
all remain correct. The direct/ray-traced paths ultimately composite over an
opaque window background, where fixed-pipeline straight-alpha blending is
equivalent to compositing onto an opaque backdrop; those paths do not expose
camera image alpha.

#### 4.2 Camera targets and render paths

To support the following semantics, every camera needs its own RGBA color
target:

- a per-camera `clearColor`;
- a per-camera cubemap/shader skybox and mode;
- alpha in the camera image.

The v1 image-tool graph path creates an independent RGBA target for each camera
(plus a temporary skybox layer target):

- Raster camera: clear to `clearColor`, render the skybox layer, composite the
  background with a shader, then render the scene.
- Ray-traced camera: still handled as a raster camera within the same image-tool
  path (an existing image-tool limitation). Outside the image-tool path, the
  built-in `rt.comp` samples the camera skybox on a primary-ray miss, composites
  it over `clearColor` with source-over, and writes the background alpha;
  environment samples for primary-ray hits, secondary reflection/refraction, and
  transparent interfaces also return the skybox color. Built-in RT cameras no
  longer depend on an engine pre-drawn background layer; custom RT shaders still
  keep that layer.
- A camera not bound to a Canvas uses a target at viewport size.
- Final Canvas display uses straight-alpha blending over the window background;
  the window background defaults to `(0, 0, 0, 1)`.

The non-image-tool direct path does not keep an external image per camera.
Raster cameras draw the `clearColor` base, the skybox layer, and the scene on
the swapchain camera by camera; custom RT shaders use the same pre-drawn
background layer, while the built-in RT shader outputs the background composited
from the skybox and `clearColor` itself. Each camera therefore has its own
`clearColor`/skybox mode, and transparent pixels visually reveal the window
background; however, this path does not preserve camera image alpha — only the
image-tool path can pass a transparent camera image to downstream tools and the
Canvas.

The alpha of `clearColor` does not indicate operating-system-level game window
transparency. The final display window still has the engine/player background;
camera image alpha is the value used by image tools, the Canvas, and
compositors. Desktop transparent windows require a separate design.

#### 4.3 Ray tracing compatibility

- Visible background: raster cameras draw the skybox with a background pass; for
  ray-traced cameras, the built-in `rt.comp` samples the same camera skybox on a
  primary-ray miss, composites it over `clearColor` with source-over, and writes
  the final background alpha. Custom RT shaders still use the engine's pre-drawn
  raster background layer.
- Environment: the built-in `rt.comp` samples the camera skybox for all misses
  (primary rays, secondary reflection/refraction, and transparent-interface
  reflection). A primary-ray miss composites the skybox with `clearColor` and
  outputs the composited alpha; secondary misses use the skybox RGB and still
  return its RGB even when the sampled pixel alpha is `0` (sampling is not
  skipped for transparency). In `shader` mode, the custom skybox is baked into
  six environment faces per RT camera per frame; `cubemap` mode binds the six
  faces directly as the environment; `solidColor` mode uses `clearColor`.
- Raster ambient light: raster `mesh.frag` takes diffuse ambient light from the
  same camera skybox (cubemap uses the average color of the six faces,
  `solidColor` uses `clearColor`, and `shader` mode averages six 16×16 probes
  per frame) and adds it to the surface diffuse term; the built-in `skyColor`
  gradient is no longer used. The raster skybox background itself is unlit.
- The engine no longer adds a default directional light when the scene has no
  Light. With no direct lights, raster objects are lit by skybox ambient light,
  and ray-traced objects receive lighting through secondary ray bounces to the
  skybox.
- Custom RT shaders may still ignore the new set 2 environment and extended push
  constant fields; the built-in `rt.comp` uses these extensions. `skyboxTime`
  and `skyboxVariant` are used for both the visible background and the RT
  environment bake.

### 5. Editor experience

#### 5.1 Camera Inspector

Add a **Skybox** group to the **Camera** component:

- a `skyboxMode` dropdown with the options **Solid Color**, **Cubemap**, and
  **Skybox Shader**.
- a **Clear Color** RGBA field. It is shown in all modes because it is the base
  background shared by all three modes; its alpha controls transparency.
- when the mode is **Cubemap** or **Skybox Shader**:
  - a **Skybox JSON** path field relative to `Assets/Skyboxes/`; a JSON can be
    dragged in from the Files panel.
- when the mode is **Skybox Shader**:
  - **Skybox Time** and **Skybox Variant** fields (signed 32-bit integers).
  - a short note: the values are passed through to the skybox shader; the shader
    defines their units.
- when the mode is **Solid Color**, the JSON path and shader parameters are
  irrelevant; the fields are retained but ignored. Hiding or disabling fields
  for the inactive mode is recommended.
- switching the dropdown does not clear values for other modes; they return when
  switching back.

The dropdown is the only UI control for the `SkyboxMode` enum.

#### 5.2 Project and Files integration

- New projects include an empty `Assets/Skyboxes/` directory.
- The Files panel shows `Assets/Skyboxes/` like other asset directories.
- The camera's Skybox JSON field accepts `.json` drag payloads from the Skyboxes
  tree.
- F2 rename synchronizes camera `skybox` paths and the relative paths inside
  skybox JSONs. The Skyboxes root directory cannot be renamed.
- The editor does not create or edit skybox JSON files or images; like shader
  assets, they are edited with external tools. A future asset-creation UI is out
  of scope for this design.

### 6. Serialization, code generation, and compatibility

- camera JSON gains optional fields: `skyboxMode`, `skybox`, `skyboxTime`,
  `skyboxVariant`, and `clearColor`.
- missing fields load with the defaults from section 1, producing a transparent
  camera background.
- The updated editor can read old projects. Older editors' strict JSON parsers
  may reject the new fields; this is the forward-compatibility limitation of the
  current data format. When only optional fields are appended, the project
  format version can stay at 1 unless compatibility with old binaries is
  required.
- The code generator emits assignments for the new camera fields, and the engine
  `Camera` struct must provide fields with the same names and types.
- `skyboxTime`/`skyboxVariant` are generated as signed integer literals.
  Generated C++ must avoid literal overflow for the minimum int32 value.
- Both the project cameras used by editor preview and the generated executable
  must load skybox JSON relative to the project's `Assets/Skyboxes/` directory.

### 7. Validation and fallback

Project data parse errors:

- `skyboxMode` is unknown or invalid.
- `skyboxTime` or `skyboxVariant` is not an integer or is outside the signed
  32-bit range.
- `clearColor` is not an array of four finite numbers.
- `clearColor.a` is outside `[0, 1]`.
- `skybox` is an absolute path or escapes `Assets/Skyboxes/`.

Asset warnings (they do not block the build; the renderer falls back to the base
background layer):

- `skybox` is empty in `cubemap`/`shader` mode.
- The skybox JSON is missing, unreadable, invalid JSON, or its format does not
  match the selected mode.
- A cubemap face path escapes `Assets/Skyboxes/` or points to a
  missing/unreadable image. An omitted value, `null`, or `""` is a deliberate
  "no image" and produces no warning.
- The shader JSON lacks `fragment`, or a referenced SPV is missing.

v1 does not yet implement two design checks: the square/dimension consistency
check for face images, and a parse check of the SPIR-V contents themselves.
Images are loaded at their actual file size; if a SPIR-V is invalid or a
pipeline cannot be created, the runtime logs a warning and falls back to no
skybox layer.

Fallback behavior:

- A missing/invalid cubemap or shader produces no skybox layer, and the
  background is `clearColor`.
- A missing single face has alpha `0.0` only in that direction; other faces
  render normally.
- With `clearColor.a == 0.0` and no visible layer, the camera background is
  transparent.

### 8. Testing

Data/editor tests:

- Parse/serialize all three modes, defaults, and missing fields, and test the
  int32 extremes of `skyboxTime`/`skyboxVariant`.
- Verify that the dropdown selects only enum values; switching modes preserves
  fields for inactive modes.
- Verify that F2 rename updates camera `skybox` references and references inside
  cubemap/shader JSONs.
- Verify that faces without images (omitted, null, `""`) are valid and that a
  written but missing image produces a warning.

Manually verified in a temporary project:

- A camera with `clearColor.a == 0` outputs a transparent image in the
  image-tool path, which reveals the window background when displayed by the
  Canvas; overlaying a semi-transparent custom skybox layer yields the expected
  color.
- A custom full-screen shader and a six-face cubemap both display; ray-traced
  cameras use the same mode for the visible background, and primary-ray misses
  reveal the background.
- Six solid-color faces verified the left/right orientation of the cubemap; the
  up/down orientation still needs a labeled reference scene.

Automated coverage still missing: per-pixel assertions for `clearColor.a`/image
alpha combinations, bitwise checks of `skyboxTime`/`skyboxVariant`, the F2
rename UI, and a labeled six-face orientation reference.

### 9. Implementation order

1. Add camera fields, the enum, defaults, JSON parse/serialize, code generation,
   the editor dropdown and fields, validation, project directory creation, and
   F2 reference updates.
2. Generalize/generate per-camera RGBA targets; implement the `clearColor` and
   background compositing convention in the raster/image-tool path.
3. Add skybox asset loading (cubemap JSON and shader JSON), the full-screen
   background pass, and per-camera shader parameters.
4. Add Canvas display that handles alpha correctly, plus RT camera
   targets/background compositing; also decide on migrating the direct path.
5. Complete the secondary-environment plan for `shader` mode in ray tracing, or
   record the fallback as a known limitation for the next version.

### 10. Decisions and remaining issues

- **Ray-traced secondary environment (implemented)**: all misses in the built-in
  `rt.comp` sample the camera skybox; cubemap binds its six faces directly,
  `solidColor` uses `clearColor`, and `shader` mode bakes six environment faces
  per RT camera per frame. Secondary/reflection/refraction misses use the skybox
  RGB and ignore alpha under the "transparent pixels still return color"
  convention. Raster mode adds only diffuse ambient light based on the skybox
  average color; it does not do full IBL.
- **Full migration of the direct path (remaining)**: v1 keeps the path that
  draws directly to the swapchain, drawing the background camera by camera; only
  the image-tool path produces a camera image that preserves alpha. Fully
  unifying all paths requires a larger target/compositing refactor later.
- **Window transparency (remaining)**: the final window stays opaque;
  transparent camera pixels reveal the engine window background.
  Operating-system-level transparent windows need a separate platform/compositor
  design.
- **Cubemap orientation (decided)**: use the "looking outward from the camera
  center" convention from section 3.2; uploads do not flip the vertical
  coordinate.
- **More parameters in the future (decided)**: use a 112-byte push constant;
  v1's two signed 32-bit integers occupy `timeVariant.xy`, and the remaining
  fields are reserved in the block and zero-filled. Adding parameters should
  still bump the format/interface version.
- **Shader file locations (decided)**: cubemap JSONs and skybox-shader JSON/SPV
  files all live under `Assets/Skyboxes/`; a camera has only one JSON path.
- **Signedness (decided)**: `skyboxTime` and `skyboxVariant` are signed 32-bit
  integers passed to the shader as raw values, preserving their bit patterns.

### 11. Implementation notes

- Editor data parsing/validation/code generation/Inspector/project directory/F2
  reference updates are wired in; `editor_data_tests` covers skybox fields,
  validation, code generation, and directory-creation checks for old projects.
- New built-in shaders: `skybox.vert`, `skybox_solid.frag`,
  `skybox_cubemap.frag`, and `skybox_composite.frag`. When the editor builds a
  project, it fills in missing built-in `.spv` files and force-refreshes
  `rt.comp.spv`, `mesh.frag.spv`, and `mesh_oit.frag.spv`; creating a new
  project copies all shader templates directly.
- Per-camera parameters for a custom skybox shader are passed through a 112-byte
  push constant; the v1 custom skybox pipeline layout has no descriptor set.
- The image-tool path creates an RGBA camera target and a temporary skybox layer
  target for each camera; after the skybox layer is rendered by the fixed
  pipeline or a custom shader, `skybox_composite` performs exact source-over
  compositing, supporting 0, 1, and intermediate alpha. Canvas display enables
  straight-alpha blending.
- The non-image-tool path draws the background camera by camera; the window's
  default background is opaque black `(0, 0, 0, 1)`. The built-in RT shader
  samples the camera skybox itself and writes the composited background alpha
  into the RT result; custom RT shaders still use the engine's pre-drawn
  background layer. `CameraUniform` gains a linear `skyboxAmbient` field (80→96
  bytes); `mesh.frag` uses it to add diffuse ambient light and replaces the
  hard-coded environment-reflection gradient with that color.
- The engine no longer adds a default directional light when the scene has no
  Light. Without direct lights, raster objects receive only skybox average-color
  ambient light (plus the material's own specular); ray-traced objects receive
  lighting through multiple bounces to the skybox. `skyboxTime`/`skyboxVariant`
  drive the visible background and the RT environment bake in `shader` mode;
  raster shader ambient light averages six 16×16 probes and does not do full
  prefiltered IBL.
- Known limitations: cubemap face image dimensions and SPIR-V contents are not
  validated; ray-traced cameras in the image-graph path are still handled as
  raster; custom RT shaders must handle the alpha of primary-ray misses
  themselves; raster ambient light is an average-color approximation.

## Features

- [Camera skybox mode, background color, and variant parameters.](../../help/develop/src/engine/objects/properties/Camera.md)
- [Cubemap and custom-shader skybox assets.](../../help/develop/src/engine/Engine.md)
- [The skybox shader's two integer parameters and output interface.](../../help/develop/src/engine/Engine.md)
- [Layered camera background compositing, transparency, and ray-tracing compatibility.](../../help/develop/src/engine/Engine.md)
- [Inspector editing, file integration, serialization, and code generation.](../../help/develop/src/editor/panels/InspectorPanel.cpp.md)
