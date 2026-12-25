# 4. Inspector

> Language: English (United States) · [简体中文](../../../../zh-CN/help/use/editing/inspector.md)
> Updated: 2026-12-25
> Manual: [Editor User Manual](../editor-manual.md)

The Inspector shows:

- The selected object's ID, world (`3d` or `2d`), and class name.
- The built-in **Transform** component.
- Each optional property component.
- The **Behaviors** section.

Transform is always present and cannot be removed. For 3D objects it exposes
**Translate**, **Rotate** (a quaternion), and **Scale**. For 2D objects it
exposes **Position**, **Width**, and **Height**.

## 4.1 Adding and removing properties

Use **Add Property...** to add a missing component. The list is filtered by the
object's world:

- **3D:** Mesh, Shader, Camera, Light, Graphic Pipe Input, Animator.
- **2D:** Rect, Canvas.

Each component has a **Remove** button. Adding **Camera** also adds **Graphic
Pipe Input** when it is missing. Adding **Mesh** does not automatically add
**Shader**; adding **Shader** uses `mesh.json` by default.

### Example — Turn an Empty object into a mesh

1. Right-click `Root3D`, choose **Add Child → Empty**. The new `Object` is
   selected.
2. With that object selected, choose **Add Property... → Mesh**.
3. Choose **Add Property... → Shader**. Its **Config** field is `mesh.json`.
4. If you have the EngineG source tree, copy `assets\models\ninja_head.obj` into
   `Assets/Models/`; then focus Files (`Ctrl+6`), expand **Assets → Models**, and
   drag `ninja_head.obj` onto the Mesh **Source** field. You can also type
   `ninja_head.obj` directly.
5. Save with `Ctrl+S`.

The result is a Mesh property, a Shader property, and a referenced model file.
The validation warning about a missing model disappears when the Source file
exists under `Assets/Models/`. **Remove Mesh** or **Remove Shader** removes only
the property from the object; it does not delete the model or shader file.

## 4.2 Property reference

| Component | Fields | Notes |
| --- | --- | --- |
| **Mesh** | Source, Color | Source is relative to `Assets/Models/`. Drag a model from Files to the Source field to assign it. Color is an RGB tint. |
| **Shader** | Config | Config is relative to `Assets/Shaders/`. Drag a JSON config from Files to the Config field. |
| **Camera** | FOV, Near, Far, Ray tracing, Supersampling, Raytracing shader, Skybox, Clear Color, Skybox JSON, Skybox Time, Skybox Variant | FOV is in radians. Supersampling is an integer from 1 to 16. See [Ray tracing settings](#43-ray-tracing-settings) and [Skybox settings](#45-skybox-settings). |
| **Light** | Type, Color, Intensity, Range | Type is `directional` or `point`. |
| **Graphic Pipe Input** | Pipe | Pipe ID used to bind the camera in the Pipeline panel. |
| **Animator** | Clip, Speed, Loop, Autoplay | Clip is the animation clip name; an empty clip shows the rest pose. |
| **Rect** | Color | RGBA color. |
| **Canvas** | Pipe | Pipe ID used to bind the canvas in the Pipeline panel. |

If a camera has a Camera component but no Graphic Pipe Input, the Inspector
shows a warning and an **Add Graphic Pipe Input** button. Without it, the camera
does not appear as a Pipeline node.

## 4.3 Ray tracing settings

Ray-tracing settings are per camera:

- When **Ray tracing** is off, the camera uses rasterization. Each mesh uses its
  own object **Shader** property.
- When **Ray tracing** is on, the camera uses ray tracing and its own
  **Raytracing shader** setting. Different cameras can use rasterization and
  ray tracing in the same scene.
- **Supersampling** is passed to the ray-tracing shader per camera. `1` means
  one sample per pixel; `2` means 2×2 = 4 samples per pixel, and so on. The
  engine passes this value in the ray-tracing push constants for the camera's
  dispatch.
- **Raytracing shader** is optional. Leave it empty to use the built-in ray
  tracer (`rt_hw.comp.spv` when hardware ray tracing is available, otherwise
  `rt.comp`). Otherwise, enter a JSON config under `Assets/Shaders/` (or drag a
   JSON file from Files). The JSON identifies a compiled SPIR-V file:

  ```json
  {
      "shader": "my_rt.comp.spv"
  }
  ```

  The `.spv` file is resolved relative to the JSON config. A shader config can
  also contain `vertex` and `fragment` entries and be reused by meshes.
- A custom ray-tracing compute shader must implement the same descriptor set,
  push constant, and `resultImage` interface as the built-in `rt.comp`. It must
  read the per-camera supersampling value from the push constants.
- The built-in `mesh.frag` and `rt.comp` use `texture2D` arrays at bindings 2–4
  of descriptor set 0 (32 slots per type, including the fallback texture) and a
  shared `sampler` at binding 5; custom mesh fragment and ray-tracing shaders
  must be compiled against this layout. After a type's slots are full, extra
  textures use the fallback texture and appear in a preview warning in the
  Project panel, listing the affected objects.
- The built-in `rt.comp` also receives a per-camera skybox environment set at
  descriptor set 2 and skybox mode/clear-color fields after the original
  push-constant prefix. Custom compute shaders may ignore those additions;
  their original `counts`/`resolution` prefix remains compatible.
- If the config file or the compute `.spv` is missing, validation reports a
  warning and the engine falls back to the built-in ray-tracing shader.

On Vulkan 1.2 devices exposing `VK_KHR_acceleration_structure` and
`VK_KHR_ray_query`, the built-in ray tracer uses hardware ray queries over
BLAS/TLAS acceleration structures (`rt_hw.comp.spv`), so NVIDIA RTX GPUs use
their ray-tracing hardware. Other devices fall back to software triangle
traversal (`rt.comp.spv`). Both variants share the same camera, material,
lighting, and skybox logic. The hardware path rebuilds its acceleration
structures every frame; static-scene caching is not implemented yet. The
engine requires the device feature `shaderSampledImageArrayDynamicIndexing`
for its mesh and ray-tracing shaders. Custom **Raytracing shader** configs
remain user-supplied compute shaders and are not automatically converted to
the hardware ray-query variant.

The editor edits shader references; it does not compile GLSL. Shader files must
already exist as compiled SPIR-V under `Assets/Shaders/`.

Building a project refreshes the built-in `rt.comp.spv`, `rt_hw.comp.spv`,
`mesh.frag.spv`, and `mesh_oit.frag.spv` from the editor's engine templates,
and adds built-in `.spv` files that are missing, such as the skybox shaders.
Put custom ray-tracing shaders in separate files and select them with
**Raytracing shader**.

### Example — Render one camera with ray tracing

This example assumes the `MainCamera` and `Ninja` mesh from the quick start. If
the scene has no mesh, the ray-traced image will show only the background.

1. Select `MainCamera` and expand **Camera** in the Inspector.
2. Check **Ray tracing**, set **Supersampling** to `2`, and leave
   **Raytracing shader** empty.
3. Save and press **Start**. The camera now dispatches the built-in ray-tracing
   shader (hardware ray-query variant when supported, otherwise `rt.comp`) with
   2×2 = 4 samples per pixel; the Game view shows the ray-traced result. The
   Scene view remains the editor's raster preview.
4. To use a custom compute shader, place a JSON config such as
   `Assets/Shaders/my_rt.json` with `{"shader": "my_rt.comp.spv"}` and the
   compiled `.spv` in the same folder. Enter `my_rt.json` in **Raytracing
   shader**, or drag the JSON onto that field.

The stopped Game preview always rasterizes every project camera, regardless of
each camera's **Ray tracing** setting. The setting takes effect only after
**Start** loads the generated runtime.

If the custom config or its `.spv` is missing, validation reports a warning and
the engine falls back to the built-in ray-tracing shader. To compare renderers,
create a second camera with another canvas and leave that camera's **Ray
tracing** off.

## 4.4 Shader assets

A mesh shader config is a JSON file under `Assets/Shaders/` with `vertex` and
`fragment` entries. Skinned meshes can use optional `skinVertex` and
`skinFragment` entries. All entries name compiled `.spv` files, relative to the
config file.

A camera ray-tracing config uses the `shader` entry described in
[Ray tracing settings](#43-ray-tracing-settings).

Skybox shader configs use the separate formats under `Assets/Skyboxes/`
described in [Skybox settings](#45-skybox-settings).

## 4.5 Skybox settings

The **Skybox** group in the **Camera** component controls the camera background:

- **Skybox** selects **Solid Color**, **Cubemap**, or **Skybox Shader**.
- **Clear Color** is RGBA and is the base background in every mode. Its alpha
  controls transparency of that base. A skybox layer is composited over it, so
  an opaque skybox image can still make the final camera pixels opaque.
- **Skybox JSON** appears for **Cubemap** and **Skybox Shader**. The path is
  relative to `Assets/Skyboxes/`; drag a JSON file from Files to assign it.
- **Skybox Time** and **Skybox Variant** appear for **Skybox Shader**. They are
  signed 32-bit integers passed to the shader unchanged. The engine and editor
  do not advance them automatically; update them from behavior code if you need
  animation.
- Switching modes keeps the hidden JSON/time/variant values so you can switch
  back without retyping them.

The OS game window remains opaque. Transparent camera pixels show the engine's
window backdrop, which is black: `(0, 0, 0, 1)`. In the image-tool pipeline,
transparency is preserved in the camera image and through the Canvas display.

### Skybox assets

Skybox assets live under `Assets/Skyboxes/`:

```text
Assets/Skyboxes/studio/studio.json
Assets/Skyboxes/studio/right.png
Assets/Skyboxes/studio/left.png
...
```

A cubemap JSON looks like:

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

- Face paths are relative to the JSON file and must stay inside
  `Assets/Skyboxes/`. Absolute paths and `..` components are rejected.
- Omitting a face, writing `null`, or writing `""` means "no image" for that
  face; that face is transparent. A non-empty path that does not exist produces
  a validation warning and is treated as transparent.
- Face images may contain alpha. Their alpha is composited with **Clear Color**
  (straight-alpha source-over).
- The six face images use this orientation convention:

  | Face | Image right | Image top |
  | --- | --- | --- |
  | `positiveX` | `+Z` | `+Y` |
  | `negativeX` | `-Z` | `+Y` |
  | `positiveY` | `+X` | `+Z` |
  | `negativeY` | `+X` | `-Z` |
  | `positiveZ` | `-X` | `+Y` |
  | `negativeZ` | `+X` | `+Y` |

A skybox shader JSON looks like:

```json
{
  "format": "engineg.skybox.shader",
  "version": 1,
  "vertex": "procedural_sky.vert.spv",
  "fragment": "procedural_sky.frag.spv"
}
```

`fragment` is required. `vertex` is optional; when omitted, the engine uses its
built-in full-screen vertex stage. Both SPIR-V paths are relative to the JSON
and must stay inside `Assets/Skyboxes/`. The editor does not compile GLSL, so
the `.spv` files must be compiled externally.

The skybox shader interface uses a 112-byte push constant block and has no
descriptor sets:

```glsl
layout(push_constant) uniform SkyboxFrame {
    mat4 inverseViewProjection;
    vec4 cameraPosition;
    ivec4 timeVariant;  // x = skyboxTime, y = skyboxVariant, z/w = 0
    vec4 clearColor;
} skybox;

layout(location = 0) in vec3 vDirection; // unnormalized world-space ray
layout(location = 0) out vec4 outColor;  // straight RGBA layer
```

- Normalize `vDirection` in the fragment shader.
- `outColor` is a straight-alpha skybox layer; the engine composes it over
  `clearColor`. Do not premultiply `clearColor` in the shader.
- A custom vertex stage must use `gl_VertexIndex` to draw a full-screen triangle
  and write the same kind of `vDirection`.
- The shader JSON and/or its SPIR-V can be missing; validation warns and the
  engine falls back to `clearColor`.

### Example — Add a cubemap background

1. Put six square face images and a cubemap JSON under `Assets/Skyboxes/`.
2. Select the camera and expand **Camera** in the Inspector.
3. Set **Skybox** to **Cubemap**, drag the JSON onto **Skybox JSON**, and set
   **Clear Color** to the color that should show through missing/transparent
   faces.
4. Save and press **Start**. The Game view shows the skybox behind the camera
   scene.

For ray-traced cameras, the visible background uses the same skybox. The built-in
ray tracer samples the camera skybox for primary, secondary, reflection, and
refraction misses. Primary misses composite the skybox over `Clear Color` with
source-over alpha and write the resulting background alpha; secondary misses
use the skybox RGB even when the sampled pixel is transparent. For **Skybox
Shader**, the custom shader is baked into six environment faces for that camera
each frame so it can be sampled in the trace.

Raster cameras receive a diffuse ambient term from the same skybox (its average
color); **Solid Color** uses `Clear Color` as that ambient term. The skybox
background itself is never lit. A custom ray-tracing shader keeps the
engine-drawn background layer and should write alpha `0.0` for primary misses if
that background should remain visible. The engine does not add a default light
when the scene has no Light object.

## 4.6 Behaviors

The **Behaviors** section lists the scripts attached to the selected object.

- **Up** and **Down** change the order of behaviors.
- **Remove** detaches a behavior from this object.
- **Attach Script...** opens a list of compatible scripts for the object's
  world.
- You can also drag a script `.hpp` file from Files onto the Behaviors section.

The editor only offers scripts whose world matches the object and whose `.cpp`
source exists. Attaching a script does not run it until the game is started.
