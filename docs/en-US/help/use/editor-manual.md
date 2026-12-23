# EngineG Editor User Manual

> Language: English (United States) · [简体中文](../../../zh-CN/help/use/editor-manual.md)
> Updated: 2026-12-23
> Applies to the current development build of EngineG Editor.

The EngineG Editor is the authoring tool for EngineG projects. You build a
project from 3D and 2D objects, attach properties and scripts, connect cameras
and canvases through the Pipeline graph, preview the result, and generate and
run the project as a real EngineG runtime.

A typical workflow:

1. Create or open a project.
2. Add objects and edit their properties and behaviors.
3. Connect cameras, canvases, and optional image tools in the Pipeline panel.
4. Preview in Scene, Game, and 2D Layout.
5. Save the project.
6. Build the project, or press **Start** in the Game panel to build and run it.

For internal architecture and file formats, see [developer documentation](../../README.md#developer-documentation).

Worked examples use Windows-style paths and the example project
`D:\Projects\MyFirstProject` with target `MyFirstGame`; replace them with paths
and names that match your machine. Examples that need a model use the sample
model `assets/models/ninja_head.obj` from the EngineG source tree; a fresh
project has no model files, so you can substitute another model under
`Assets/Models/` or skip the optional mesh steps.

For a complete runnable walkthrough, start with
[Quick start: a camera-to-canvas scene](#quick-start-a-camera-to-canvas-scene).
The later sections explain each panel and include smaller task-focused examples.

## Quick start: a camera-to-canvas scene

This walkthrough creates a project, adds a camera and a canvas, connects the
required camera/canvas links, optionally displays a mesh, and runs the result.

### Step 1 — Create the project

1. Choose **File → New Project...** (`Ctrl+N`).
2. Enter:
   - **Name:** `MyFirstProject`
   - **Target:** `MyFirstGame`
   - **Window default title:** `My First Game`
   - **Window default width:** `1600`
   - **Window default height:** `900`
   - **Parent folder:** `D:\Projects` (create it first if needed)
3. Confirm that **Project folder** shows `D:\Projects\MyFirstProject`, then click
   **Create**.

The project opens with `Root3D` and `UiRoot`; the editor also copies the shader
templates into `Assets/Shaders/`.

### Step 2 — Add and position the camera

1. In the Objects panel, right-click `Root3D` and choose **Add Child → Camera**.
2. Click the new `CameraObject` in the Objects panel, press `F2`, type
   `MainCamera`, and press Enter.
3. With `MainCamera` selected, open the Inspector. In **Transform**, set
   **Translate** to `(0, 1, 4)` and leave **Rotate** at `(0, 0, 0, 1)` and
   **Scale** at `(1, 1, 1)`.
4. In the **Camera** component, leave **FOV**, **Near**, **Far**, **Ray
   tracing**, **Skybox**, and **Clear Color** at their defaults. The **Graphic
   Pipe Input** component was added with the Camera preset.

With the identity rotation, the camera looks along its local `-Z` axis, toward
the scene near the origin.

### Step 3 — Add the canvas

1. Right-click `UiRoot` and choose **Add Child → Canvas**.
2. Select the new `CanvasObject`, press `F2`, rename it `GameCanvas`, and press
   Enter.
3. For this walkthrough, leave the default 2D transform (position
   `(0.1, 0.1, 1.0)`, width `0.5`, height `0.5`). Section 8 shows how to move
   and resize it.

### Step 4 — Wire the camera/canvas pipeline

1. Focus the Pipeline panel with `Ctrl+4` (or **View → Pipeline**).
2. If the nodes are off-screen, click **Fit**.
3. Drag these ports:
   - **MainCamera** `image` output → **GameCanvas** `image` input.
   - **GameCanvas** `actualWidth` output → **MainCamera** `targetWidth` input.
   - **GameCanvas** `actualHeight` output → **MainCamera** `targetHeight`
     input.
4. Save (`Ctrl+S`) and check that the Validation section of the Project panel
   has no errors.

The first link creates the image pipe and binds it to both objects. The two
integer links make the camera render at the canvas's current size. This is the
standard camera-to-canvas setup described in Section 7.1.

### Step 5 (optional) — Add a visible mesh

Skip this step if you do not have a model; the camera/canvas project still
builds and runs. The sample `ninja_head.obj` is self-contained; models with
textures or other sidecar files need those files copied too, keeping their
relative layout.

1. Copy `<EngineG>\assets\models\ninja_head.obj` into the project as
   `D:\Projects\MyFirstProject\Assets\Models\ninja_head.obj`.
   The Files panel reads the folder directly, so no import dialog is needed.
2. Right-click `Root3D`, choose **Add Child → Mesh**, and use `F2` to rename the
   new object to `Ninja`.
3. With `Ninja` selected, in **Mesh**, drag `Assets/Models/ninja_head.obj` from
   the Files panel onto **Source** (or type `ninja_head.obj`). Verify that
   **Shader → Config** is `mesh.json`.
4. If the model is not in frame, adjust the **Camera** or **Mesh** Transform. If
   you want a different lighting setup, add a **Light** under `Root3D` and
   adjust it.

The engine does not add a fallback light. With no Light object, raster meshes
receive only the camera skybox ambient term, and ray-traced surfaces are lit by
secondary bounces into the camera skybox. Add a Light when you need direct
illumination.

### Step 6 — Save, start, and stop

1. Press `Ctrl+S` (or **File → Save**). The Project panel should show **Saved**.
2. Focus the Game panel (`Ctrl+2`) and click **Start**. The first Start
   validates the project, generates code, builds the project, and loads the
   runtime.
3. When the build finishes, the Game view runs the generated scene. Without a
   mesh, the canvas shows the camera's background/clear output; with Step 5,
   the mesh appears inside the canvas.
4. Click **Stop** to return to the stopped preview.

Expected result: a clean build, a running Game view with the camera image in
`GameCanvas`, and no validation errors. If Start is disabled or the build fails,
see Sections 11 and 13.

Next, you can:

- add motion with the Bob script example in Section 5.3;
- try ray tracing on this camera in Section 4.3;
- rename a referenced file with F2 in Section 6.

## 1. Projects

### 1.1 Creating a project

Use **File → New Project...**, `Ctrl+N`, or **New Project...** on the welcome
screen. The New Project dialog contains:

| Field | Purpose |
| --- | --- |
| **Name** | Project name and the name of the project folder under the parent folder. |
| **Target** | Generated executable and CMake target name. It must be a valid identifier such as `MyGame`. |
| **Window default title** | Default initial title of the generated game window. It matches the project name by default. |
| **Window default width**, **Window default height** | Default initial size of the generated game window. The window can be resized. |
| **Parent folder** | Folder where the project folder will be created. **Browse...** opens a folder chooser. |

The dialog shows the resulting **Project folder** below the fields. The folder
must be new or empty; creating a project in a non-empty folder is refused.

A new project starts with the two root objects `Root3D` and `UiRoot`, copies the
shader templates into `Assets/Shaders/`, and creates the standard project
folders and CMake files. It does not start with a camera or canvas.

### 1.2 Opening a project

Use **File → Open Project...**, `Ctrl+O`, or **Open Project...** on the welcome
screen. Choose a project folder containing `data.json` and
`Objects/engine.json`, or type its path. **Browse...** opens the folder chooser.

The welcome screen also lists recently opened projects; click a path to open it.

### 1.3 Saving, closing, and unsaved changes

- **File → Save**, `Ctrl+S`, or the **Save** button in the Project panel writes
  the current project data to `Objects/` and `data.json`.
- The Project panel shows **Saved** or **Unsaved changes**.
- New Project, Open Project, Close Project, and Exit ask what to do when there
  are unsaved changes:
  - **Save & Continue** saves first and then performs the action.
  - **Discard** performs the action without saving.
  - **Cancel** leaves the current project open.
- The editor does not auto-save. Builds and runtime starts do not replace the
  separate Save action.

### 1.4 Project folder layout

| Path | Contents |
| --- | --- |
| `data.json` | Project name, target, and default window settings. |
| `Objects/` | One JSON file per object, plus `engine.json` for roots, pipes, and the pipeline graph. |
| `Assets/Models/` | Model files referenced by Mesh properties. |
| `Assets/Shaders/` | Shader JSON configs and compiled SPIR-V files. |
| `Assets/Skyboxes/` | Cubemap and skybox-shader JSON configs, face images, and skybox SPIR-V files. |
| `Assets/Images/` | Image files used by image tools. |
| `Scripts/` | C++ behavior source files. |
| `Generated/` | Auto-generated C++ classes, `EngineState`, and `main.cpp`. |
| `Bin/` | Build outputs, including the game executable, runtime module, and build logs. |
| `CMakeLists.txt`, `.gitignore` | Generated project build files. |

`Generated/` and `Bin/` are build-side directories. Do not hand-edit files in
`Generated/`; the code generator owns them and removes stale generated files.

## 2. Editor workspace

The default layout uses dockable panels:

| Panel | Purpose |
| --- | --- |
| **Objects** | 3D/2D object hierarchy and object creation/deletion. |
| **Inspector** | Built-in Transform, optional property components, and attached behavior scripts for the selected object. |
| **Scripts** | Create, list, attach, and delete behavior scripts. |
| **Files** | Tree of `Assets/` and `Scripts/` for selection, drag-and-drop assignment, and F2 rename. |
| **Project** | Project summary, save/close/build controls, and validation results. |
| **Scene** | 3D editing viewport with the editor camera and object gizmos. |
| **Game** | Project/game viewport with **Start** and **Stop**. |
| **2D Layout** | Visual editor for 2D rectangles and canvases. |
| **Pipeline** | Node graph for cameras, canvases, image tools, and integer property pipes. |

Panels can be dragged, split, resized, and tabbed. Use **View → Reset Layout** to
restore the default arrangement.

The **View** menu focuses panels. The shortcuts shown are the defaults:

| Item | Default shortcut |
| --- | --- |
| Scene | `Ctrl+1` |
| Game | `Ctrl+2` |
| 2D Layout | `Ctrl+3` |
| Pipeline | `Ctrl+4` |
| Scripts | `Ctrl+5` |
| Files | `Ctrl+6` |
| Objects | `Ctrl+7` |
| Inspector | `Ctrl+8` |
| Project | `Ctrl+9` |
| Reset Layout | `Ctrl+0` |

Panel-focus shortcuts require an open project, and keyboard shortcuts are
suppressed while a popup is open.

### 2.1 Preferences window

Use **File → Preferences...** (`Ctrl+,`) to open the Preferences window. The
**Panel Focus Shortcuts** section maps each `Ctrl+number` slot to a panel,
**Reset Layout**, or **None**:

- Choose **Restore Defaults** to return to the table above.
- Changes take effect immediately and are saved to `editor.json`.
- Function keys `F1`-`F12` are not assigned to panel focus. `F2` is the rename
  key for the selected object or file.

#### Example — Move the Objects shortcut

This example assumes a project is open; panel-focus shortcuts are inactive
without one. It starts from the default shortcut table above.

1. Open **File → Preferences...** (`Ctrl+,`).
2. In **Panel Focus Shortcuts**, open the drop-down next to `Ctrl+4` and choose
   **Objects**.
3. Press **Close**. `Objects` is now bound to `Ctrl+4`; its previous slot
   (`Ctrl+7`) now shows **None**.
4. Focus the editor and press `Ctrl+4`. The Objects panel receives focus, and
   **View → Objects** shows the new shortcut.
5. Reopen Preferences and press **Restore Defaults** to restore the table
   above.

The preference file is `editor.json`; changes are written immediately and
survive an editor restart.

## 3. Objects panel

The Objects panel shows the hierarchy under the two roots:

- `Root3D` and its descendants (3D objects).
- `UiRoot` and its descendants (2D objects).

Click an object to select it. The Inspector, Scene viewport, 2D Layout, and
Pipeline panel use the same selection.

### 3.1 Toolbar actions

- **Rename** renames the selected object. The same action is available by
  double-clicking an object row, by pressing `F2` while the Objects panel is
  focused, or by right-clicking and choosing **Rename**.
- **Duplicate** copies the selected object and its descendants.
- **Delete** removes the selected object and all of its descendants.
- **Deselect** clears the selection. With nothing selected, dragging in the
  Scene viewport orbits the editor camera.

Objects in the root rows cannot be duplicated or deleted. The object **Name** is
the display name; the class name used for generated C++ code is shown in the
Inspector.

### 3.2 Adding objects

Right-click an object and choose **Add Child**. The available presets depend on
the target object's world:

- **3D objects:** Empty, Mesh, Camera, Light.
- **2D objects:** Empty, Rect, Canvas.

The preset creates an object with these default properties:

| Preset | Default properties |
| --- | --- |
| **Empty** | Transform only. |
| **Mesh** | `mesh` and `shader` (using `mesh.json`). |
| **Camera** | `camera` and `graphicPipeInput`. |
| **Light** | `light`. |
| **Rect** | `rect`. |
| **Canvas** | `canvas`. |

The child is added under the right-clicked object when the worlds match;
otherwise it is added under the appropriate root.

### 3.3 Reparenting and deleting

- Drag an object onto another object to reparent it. Objects can only be
  reparented within the same world, and an object cannot be moved into its own
  descendant subtree.
- Duplicating a camera or canvas leaves the copy's `Pipe` binding unbound.
  Reconnect it in the Pipeline panel.
- Deleting an object removes its descendants too. The delete action asks for
  confirmation and cannot be undone.
- After deleting a camera or canvas, review the Pipeline panel and Project
  validation results, since existing pipe connections may need to be repaired.

The bottom of the panel shows the object count, total pipe count, and quick
reference hints for drag-and-drop and Scene camera controls.

## 4. Inspector

The Inspector shows:

- The selected object's ID, world (`3d` or `2d`), and class name.
- The built-in **Transform** component.
- Each optional property component.
- The **Behaviors** section.

Transform is always present and cannot be removed. For 3D objects it exposes
**Translate**, **Rotate** (a quaternion), and **Scale**. For 2D objects it
exposes **Position**, **Width**, and **Height**.

### 4.1 Adding and removing properties

Use **Add Property...** to add a missing component. The list is filtered by the
object's world:

- **3D:** Mesh, Shader, Camera, Light, Graphic Pipe Input, Animator.
- **2D:** Rect, Canvas.

Each component has a **Remove** button. Adding **Camera** also adds **Graphic
Pipe Input** when it is missing. Adding **Mesh** does not automatically add
**Shader**; adding **Shader** uses `mesh.json` by default.

#### Example — Turn an Empty object into a mesh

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

### 4.2 Property reference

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

### 4.3 Ray tracing settings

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

#### Example — Render one camera with ray tracing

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

### 4.4 Shader assets

A mesh shader config is a JSON file under `Assets/Shaders/` with `vertex` and
`fragment` entries. Skinned meshes can use optional `skinVertex` and
`skinFragment` entries. All entries name compiled `.spv` files, relative to the
config file.

A camera ray-tracing config uses the `shader` entry described in
[Ray tracing settings](#43-ray-tracing-settings).

Skybox shader configs use the separate formats under `Assets/Skyboxes/`
described in [Skybox settings](#45-skybox-settings).

### 4.5 Skybox settings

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

#### Skybox assets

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

#### Example — Add a cubemap background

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

### 4.6 Behaviors

The **Behaviors** section lists the scripts attached to the selected object.

- **Up** and **Down** change the order of behaviors.
- **Remove** detaches a behavior from this object.
- **Attach Script...** opens a list of compatible scripts for the object's
  world.
- You can also drag a script `.hpp` file from Files onto the Behaviors section.

The editor only offers scripts whose world matches the object and whose `.cpp`
source exists. Attaching a script does not run it until the game is started.

## 5. Scripts panel

The Scripts panel manages behavior source files.

### 5.1 Creating a script

Enter a **Class name**, choose **3D** or **2D**, and press **Create**. The editor
creates two files:

- `Scripts/<Name>.hpp`
- `Scripts/<Name>.cpp`

The header derives from `MonoBehavior` for 3D scripts or `MonoBehavior2D` for 2D
scripts and includes an `onUpdate(double deltaSeconds)` stub. Class names must be
valid C++ identifiers, must not be reserved, and must be unique among scripts and
object classes.

The list below shows each script's world and status. A script with a missing
`.cpp` is marked accordingly. The **Delete** button removes the script and asks
for confirmation; if the script is attached, its references are removed too.
Script deletion cannot be undone.

### 5.2 Attaching scripts

Attach a compatible script to the selected object from either:

- **Attach to Selected** in the Scripts panel, or
- **Attach Script...** in the Inspector's Behaviors section.

You can attach the same script to multiple objects through the Inspector. The
Scripts panel also shows how many objects use each script.

### 5.3 Example — Create and run the Bob script

This example creates a 3D behavior that moves its owner up and down. It assumes
the quick start project with a 3D mesh; if you skipped the mesh, attach the
script to any 3D object. The motion is visible only in the generated runtime
started by **Start**, not in the stopped Game preview or the Scene view.

1. Focus the Scripts panel (`Ctrl+5`).
2. Enter `Bob` as the **Class name**, choose **3D**, and click **Create**. The
   editor creates `Scripts/Bob.hpp` and `Scripts/Bob.cpp`.
3. Open `Scripts/Bob.hpp` in your text editor and add the `private` member shown
   below. The complete file should be:

   ```cpp
   #pragma once

   #include <engine/objects/MonoBehavior.hpp>

   class Bob : public MonoBehavior {
   public:
       void onUpdate(double deltaSeconds) override;

   private:
       double elapsed_ = 0.0;
   };
   ```

4. Replace the contents of `Scripts/Bob.cpp` with:

   ```cpp
   #include "Bob.hpp"

   #include <engine/objects/BasicObject.hpp>

   #include <cmath>

   void Bob::onUpdate(double deltaSeconds){
       auto* transform = dynamic_cast<TransformProp*>(owner());
       if(transform == nullptr){
           return;
       }

       elapsed_ += deltaSeconds;
       transform->transform.translate.y +=
           std::sin(elapsed_ * 2.0) * deltaSeconds;
   }
   ```

5. Select `Ninja` in Objects. In the Inspector's **Behaviors** section, click
   **Attach Script...** and choose `Bob`. Alternatively, use the Bob row in the
   Scripts panel and click **Attach to Selected**.
6. Save and press **Start**. The mesh should oscillate between its starting
   height and about one unit higher; click **Stop** to end the run.

The header includes `MonoBehavior`; the source includes `BasicObject.hpp` to
make `TransformProp` available. `owner()` returns the object that owns the
behavior, and `TransformProp::transform.translate` is its 3D position. The
`elapsed_` member is needed to accumulate time across frames.

If the mesh is off-screen, use the Scene view to frame it (Section 9) or adjust
the camera. If the script cannot be attached, confirm that it is a 3D script and
that `Scripts/Bob.cpp` exists.

## 6. Files panel

The Files panel shows a tree of:

- `Assets/` (including `Models`, `Shaders`, `Skyboxes`, and `Images`)
- `Scripts/`

Hover a file to see its project-relative path and where it can be dropped. Drag
files to these targets:

| Source | Drop target |
| --- | --- |
| `Assets/Models/...` | Mesh **Source** field |
| `Assets/Shaders/...json` | Shader **Config** field, or Camera **Raytracing shader** field |
| `Assets/Skyboxes/...json` | Camera **Skybox JSON** field |
| `Assets/Images/...` | **Image Path** field of an Image fixed-input node |
| `Scripts/...hpp` | **Behaviors** section of an object |

Click a file or folder to select it, then press `F2` while Files is focused to
rename the selected file or folder. The rename field is focused with the current
name selected; press Enter to confirm or Escape to cancel. Rename updates known
project references, like Unity's project-window rename:

- References in the project are updated: Mesh **Source**, Shader **Config**,
  Camera **Raytracing shader**, Camera **Skybox JSON**, Image tool paths, and
  **Behaviors** are rewritten when they point into the renamed file or folder.
- Renaming a script `.hpp`/`.cpp` file also renames its paired source file,
  updates the class name inside the files, and rewrites **Behaviors** entries to
  the new script path.
- Renaming a `.spv` shader updates matching shader-config references under
  `Assets/Shaders/`.
- Renaming a skybox face image or skybox `.spv` updates the matching relative
  paths inside the JSON files under `Assets/Skyboxes/`.
- The required folders `Assets/Models`, `Assets/Shaders`, `Assets/Skyboxes`,
  `Assets/Images`, and the project roots `Assets` and `Scripts` cannot be
  renamed. Target-name collisions are refused.
- References inside model files and C++ references to a renamed script class in
  other script files are not rewritten automatically.

#### Example — Rename a referenced model with F2

This example uses the quick start scene and the sample model. If you skipped the
mesh, use any referenced file in your project instead.

1. Save, select `Ninja`, and note that **Mesh → Source** reads `ninja_head.obj`.
2. Focus Files (`Ctrl+6`), expand **Assets → Models**, click
   `ninja_head.obj`, press `F2`, type `ninja.obj`, and press Enter.
3. Select `Ninja` again. **Mesh → Source** should now read `ninja.obj`. Every
   object whose Mesh Source used `ninja_head.obj` is updated.
4. Save and press **Start** to confirm that the mesh still loads.

The same mechanics apply to a model in a subfolder or to a folder rename: the
project-relative prefix of every matching Mesh Source is rewritten.

#### Example — Rename a script and its class

This example assumes the `Bob` script from Section 5.3 is attached to `Ninja`.

1. Save, focus Files (`Ctrl+6`), and expand `Scripts/`.
2. Select `Bob.hpp`, press `F2`, type `Bobbing.hpp`, and press Enter. Selecting
   `Bob.cpp` works the same way.
3. Both `Bob.hpp` and `Bob.cpp` are renamed to `Bobbing.*`. The class name,
   constructor/method definitions, and header include inside those files are
   rewritten as well. In the Inspector, the **Behaviors** entry changes from
   `Scripts/Bob` to `Scripts/Bobbing`.
4. Save and press **Start**. The mesh should still exhibit the same motion, now
   from `Bobbing`.

The rename updates the script pair and project **Behaviors** paths. If other C++
files include or reference `Bob` by name, update those files manually; their
code is not rewritten.

#### Example — Rename a shader SPIR-V file

1. Save, focus Files (`Ctrl+6`), expand **Assets → Shaders**, select
   `mesh.vert.spv`, press `F2`, type `mesh_vertex.spv`, and press Enter.
2. Open `Assets/Shaders/mesh.json` in an external editor. Its `vertex` entry is
   now `mesh_vertex.spv`; any other shader JSON that referenced the same file is
   updated too.
3. The editor loads its shader catalog at startup. Restart the editor before
   checking the in-editor preview or pressing Start. To verify without
   restarting, use **Build** and run the generated executable in `Bin/`.

The panel does not create, edit, or delete files. Create scripts through the
Scripts panel and edit project files with external tools.

## 7. Pipeline panel

The Pipeline panel is the graph of camera views, canvases, property pipes, and
optional image tools.

### 7.1 Nodes and ports

A node appears for:

- a 3D object with **Graphic Pipe Input** (normally a camera), and
- a 2D object with **Canvas**.

Camera nodes show their camera properties in a read-only **Properties** box and
their inputs/outputs below it:

| Node | Inputs | Outputs |
| --- | --- | --- |
| **Camera** | `targetWidth` (int), `targetHeight` (int) | `image` (image) |
| **Canvas** | `image` (image) | `actualWidth` (int), `actualHeight` (int) |

Required inputs must be connected. Image ports are dynamic and have no fixed
per-pipe resolution. The image size of a camera follows its target size inputs;
a Canvas stretches the received image to its own rectangle when the sizes do not
match.

A standard camera-to-canvas setup uses:

1. Camera `image` → Canvas `image`.
2. Canvas `actualWidth` → Camera `targetWidth`.
3. Canvas `actualHeight` → Camera `targetHeight`.

The camera target size inputs can instead be driven by **Value** fixed-input
nodes. Creating a direct camera-to-canvas image connection assigns the pipe
binding to both objects automatically; property connections create integer
property pipes.

### 7.2 Connecting and disconnecting

- Drag an output port to an input port of the same type to connect them.
- Image ports connect only to image ports; integer ports connect only to
  integer ports.
- Each port accepts one connection. Connecting again replaces the existing
  connection on that port.
- Right-click a pipe to cut it. Select a pipe and press `Delete`, or use the
  **Disconnect** button in the Pipeline toolbar, to cut it as well.
- The toolbar shows the selected pipe as `Pipe N` when one is selected.

The built-in Pipeline checks reject mismatched types, duplicate connections,
connections to missing nodes or ports, unconnected required inputs, and cycles
in the dynamic image graph. These errors appear in the Project panel and block
Build, Rebuild, and Start.

### 7.3 Tools and fixed inputs

Right-click empty space in the Pipeline canvas and use **Add tool** or **Add
fixed input**.

| Node | Inputs | Outputs | Parameters |
| --- | --- | --- | --- |
| **Invert** | image | image | None |
| **Blend** | Image A, Image B | image | Factor |
| **Split** | image | R, G, B images | None |
| **Copy** | image | Image 1, Image 2 | None |
| **Color** | — | image | RGBA color |
| **Value** | — | int | Integer value |
| **Image** | — | image | Image Path under `Assets/Images/` |

Image outputs are stored in offscreen textures and processed in graph order.
Image tools can be chained. The **Image** fixed input's path can be typed or
filled by dragging an image from Files.

Select a tool node to edit its parameters and use **Delete Node**. Camera and
Canvas nodes are deleted by deleting their objects in the Objects panel.

#### Example — Blend a still image over the camera view

This example assumes the camera/canvas graph from the quick start. It uses any
supported image file. If you cloned EngineG, you can use
`assets\models\table_scene\textures\ceramic_albedo.bmp` as a sample.

1. Copy the image into `D:\Projects\MyFirstProject\Assets\Images\`.
2. In the Pipeline panel, right-click empty space and choose **Add fixed input →
   Image**. Select the new Image node and set **Image Path** to the file name
   (for example `ceramic_albedo.bmp`), or drag the image from Files onto the
   field.
3. Right-click empty space and choose **Add tool → Blend**. Select the Blend node
   and set **Factor** to `0.35`.
4. Right-click the existing camera-image → canvas-image pipe to cut it.
5. Drag these image ports:
   - **MainCamera** `image` → Blend **Image A**.
   - Image fixed input `image` → Blend **Image B**.
   - Blend `image` → **GameCanvas** `image`.
6. Leave the two canvas-size → camera-target links connected. Save and press
   **Start**.

The Game view now shows the camera render blended with the still image. Image
tools process the raster camera path, so they do not include ray-tracing results
or OIT transparency. To display only the still image, connect the Image fixed
input directly to **GameCanvas** `image` instead of using Blend; the camera
image output may remain unused while its target-size links stay connected.

### 7.4 Working with the graph

- Drag nodes to reposition them.
- Middle-mouse drag pans the canvas; the mouse wheel zooms.
- **Auto Layout** rearranges the graph; **Fit** fits the graph into the panel.
- Right-click empty space for **Add tool**, **Add fixed input**, **Auto Layout**,
  **Fit**, and **Cut selected pipe**.
- A camera that has no **Graphic Pipe Input** is hidden from the graph. The
  Pipeline panel warns about hidden cameras and provides **Add Graphic Pipe
  Input to Cameras** to add it to all of them.

Current image-tool limitations:

- Image-tool graphs use the raster offscreen camera path. Ray-tracing results and
  OIT transparency are not yet available through image tools.
- The **Image** fixed input uses a text path plus drag-and-drop; there is no
  filtered asset picker or thumbnail preview yet.

## 8. 2D Layout panel

The 2D Layout panel edits 2D placement visually. Its **Edit frame** drop-down
selects the aspect ratio of the editing frame:

`1:1 (square)`, `4:3`, `3:2`, `16:10`, `16:9`, `3:4`, `2:3`, `9:16`.

The default is `1:1 (square)`.

The edit frame is editor-only; the runtime window aspect ratio is independent.
2D coordinates are normalized, with the origin at the top-left of the edit
frame. `Position` z is used to order 2D items; avoid duplicate z values when two
items overlap.

- Click a Rect or Canvas to select it.
- Left-drag the body to move it.
- Drag any of the eight handles to resize it.
- Press `Escape` to deselect.
- **Rect** objects appear as filled color rectangles; **Canvas** objects appear
  as outlines. Camera images are not rendered in this panel; use the Game view
  for the rendered output.

Use the Inspector for exact Position, Width, and Height values. Adding 2D objects
is done in the Objects panel.

### Example — Move a canvas and add a Rect overlay

This example uses `GameCanvas` from the quick start and places it in the
upper-right area of the normalized frame.

1. Select `GameCanvas`. In Inspector **Transform**, set **Position** to
   `(0.55, 0.08, 1.0)`, **Width** to `0.4`, and **Height** to `0.4`. This is a
   0.4 × 0.4 canvas offset toward the upper-right.
2. Focus 2D Layout (`Ctrl+3`). Click the canvas outline, drag its body or a
   handle, and watch the Inspector values update. Press `Escape` to deselect.
3. To add an overlay, right-click `UiRoot`, choose **Add Child → Rect**, and set
   **Position** to `(0.05, 0.05, 2.0)`, **Width** to `0.3`, **Height** to `0.1`.
   In **Rect**, set **Color** to RGBA `(0.95, 0.55, 0.15, 0.85)`.
4. Save and press **Start**. The orange Rect is drawn as a 2D UI element over the
   frame, and `GameCanvas` shows the pipeline output at its new size.

## 9. Scene view

The Scene panel is the 3D editing viewport. It uses the editor camera, not a
project camera, and shows 3D objects only. Project camera components and 2D
canvases are configured for the Game view and Pipeline.

### 9.1 Selecting and transforming

- Click an object in the viewport to select it.
- Press `Escape` to deselect.
- The toolbar modes are **View**, **Move**, **Rotate**, and **Scale**.
- In a transform mode, drag the axis, plane, or center handles of the gizmo to
  modify the selected object. View mode leaves the gizmo hidden and is used for
  camera navigation.

#### Example — Move a mesh with the gizmo

1. Select `Ninja` in Objects and focus the Scene panel (`Ctrl+1`).
2. Choose **Move** in the Scene toolbar.
3. Drag the green Y-axis arrow upward by about one unit. The Inspector's
   **Translate** Y value should increase by the same amount.
4. Switch to **Rotate** or **Scale** and drag an axis ring or handle; press
   `Escape` to deselect.

### 9.2 Editor camera controls

| Input | Action |
| --- | --- |
| Left-drag (not on a gizmo) | Orbit the editor camera |
| Right-drag | Look around |
| Middle-drag | Pan |
| Mouse wheel | Move forward/back |
| `W`, `A`, `S`, `D` | Move horizontally |
| `Q`, `E` | Move down/up |
| `Shift` while moving | Move faster |

Keyboard movement works while the Scene viewport has focus.

## 10. Game view and runtime

The Game panel contains **Start** and **Stop**.

- When stopped, Game shows a preview of the project scene with project cameras,
  canvases, and pipeline mapping. Project behavior scripts do not execute in this
  preview. Every camera is forced to rasterization in this stopped preview, even
  when its **Ray tracing** setting is on. Animation playback can still be
  previewed.
- **Start** validates the project, generates and compiles code automatically, and
  loads the generated runtime module into the editor. The Game view then runs the
  generated scene and behavior scripts.
- **Stop** unloads the runtime and returns to the stopped preview.
- **Start** is disabled while validation has errors, while a build is running, or
  while the game is already running.
- If the build or runtime load fails, the editor shows a **Game Start Failed**
  dialog containing the error and build log.

The Scene and Game panels can be docked separately to view both at the same
time. In that arrangement, Scene keeps the editor camera while Game uses the
project/runtime camera.

### Packaging a game

**Project → Package Game (To...)** builds a runnable package for the current
platform. It is a folder package, not a single-file executable.

1. Choose an empty destination folder outside the project. The folder must be
   writable by the editor.
2. The editor runs a full code generation and build, then copies the game
   executable, the runtime libraries, and `Assets/` into that folder. The
   in-editor `<target>Runtime` module, `Generated/`, `Scripts/`, `Objects/`,
   CMake files, compilers, and the editor itself are not copied.
3. Run the executable from the package folder. It locates `Assets/` next to
   itself (a package) or in the parent folder (the project `Bin/` layout).

The package layout is:

```text
<target>.exe
engineg.dll + runtime dependencies
Assets/
```

The current platform's build output is used; cross-platform packaging is not
performed. Packaging stops the in-editor runtime, and the menu item is disabled
while a build or package job is running. A sandboxed or otherwise restricted
editor session may be unable to write outside its writable workspace: choose a
destination inside that workspace, or run the editor with normal file
permissions for arbitrary destinations.

## 11. Builds, code generation, and validation

### 11.1 Project panel

The Project panel shows the project settings and build controls:

- Project folder, name, target, default window settings, object count, and pipe count.
- **Saved** / **Unsaved changes**.
- **Save** and **Close Project** buttons.
- The **Build** split button with its drop-down arrow.
- Validation results.

Validation uses the same rules as the code generator. Errors block Build,
Rebuild, and Start; warnings are informational and do not block them. Validation
messages include the affected location and description. Typical errors include
invalid property values, missing required pipeline connections, incompatible
pipeline types, missing behavior scripts, and invalid class names. Typical
warnings include missing camera or canvas bindings, meshes without a shader, and
missing or incomplete shader configs.

### 11.2 Build, Rebuild, and Start

| Action | How to invoke | Behavior |
| --- | --- | --- |
| **Build** | Main Build button, drop-down **Build**, **Project → Build Project**, `Ctrl+B` | Full code generation, then an incremental CMake build. Stops a running game first. |
| **Rebuild (full)** | Build drop-down, **Project → Rebuild Project (full)**, `Ctrl+Shift+B` | Full code generation, removes `Bin/build`, then configures and rebuilds the project from scratch. Stops a running game first. |
| **Start** | **Start** in the Game panel | Performs the code-generation and build steps automatically, then loads and runs the generated project runtime. |

The Build button's main area performs a normal Build; its arrow opens the
drop-down with **Build** and **Rebuild (full)**.

#### Example — Build, run, and clean-rebuild

1. Save with `Ctrl+S`, then press `Ctrl+B` (or click the main Build button). The
   Build modal runs code generation and an incremental CMake build, but does not
   start the runtime.
2. Click **Start** in the Game panel to build if needed and run the generated
   project.
3. If a scene still shows a deleted object after a normal Start, press
   `Ctrl+Shift+B` (**Rebuild (full)**) to remove `Bin/build`, then click
   **Start** again. Rebuild also regenerates all generated code and removes
   stale generated classes.

### 11.3 Code generation and stale files

- **Build** and **Rebuild** perform full code generation. Changed files are
  written; unchanged generated files are left untouched so CMake can avoid
  recompiling them.
- **Start** uses incremental generation when possible. Before building, it scans
  `Generated/` against the current object set and manifest. If it finds stale
  generated classes (for example, classes for objects deleted while the editor
  was closed), missing files, or a manifest mismatch, it performs a full
  regeneration: stale files are deleted and `EngineState` is rewritten.
- **Rebuild** additionally removes the `Bin/build` directory, forcing a complete
  recompile of the project.
- Generated source lives under `Generated/`; build products and the build log
  live under `Bin/`. Do not edit generated files by hand.

### 11.4 Build output and errors

Build and Start run on a background thread; the editor remains responsive. A
modal shows the current stage and the tail of the compiler output. The full build
log is written to `Bin/build.log`.

If a build fails, the editor displays a **Build Failed** or **Game Start Failed**
dialog with the error and compiler log. Fix the reported errors and run the build
again.

## 12. Shortcuts and input summary

### 12.1 Keyboard shortcuts

| Shortcut | Action |
| --- | --- |
| `Ctrl+N` | New Project |
| `Ctrl+O` | Open Project |
| `Ctrl+S` | Save (with a project open) |
| `Ctrl+,` | Open Preferences |
| `Ctrl+B` | Build Project |
| `Ctrl+Shift+B` | Rebuild Project (full) |
| `Ctrl+1` | Focus Scene |
| `Ctrl+2` | Focus Game |
| `Ctrl+3` | Focus 2D Layout |
| `Ctrl+4` | Focus Pipeline |
| `Ctrl+5` | Focus Scripts |
| `Ctrl+6` | Focus Files |
| `Ctrl+7` | Focus Objects |
| `Ctrl+8` | Focus Inspector |
| `Ctrl+9` | Focus Project |
| `Ctrl+0` | Reset Layout |
| `F2` | Rename selected object (Objects) or selected file/folder (Files) |
| `Alt+F4` | Exit the editor |
| `Escape` | Deselect in Scene/2D Layout, or cancel an open dialog |
| `Delete` | Cut the selected pipe in Pipeline |

### 12.2 Mouse gestures

| Context | Gesture | Action |
| --- | --- | --- |
| Objects | Double-click | Rename object |
| Objects | Drag onto another object | Reparent |
| Scene | Click | Select object |
| Scene | Left-drag off a gizmo | Orbit editor camera |
| Scene | Right-drag | Look around |
| Scene | Middle-drag | Pan |
| Scene | Wheel | Zoom |
| 2D Layout | Drag body / handles | Move / resize |
| 2D Layout | `Escape` | Deselect |
| Pipeline | Middle-drag / wheel | Pan / zoom |
| Pipeline | Right-click pipe | Cut pipe |
| Pipeline | Right-click empty space | Open graph context menu |

## 13. Limitations and troubleshooting

### 13.1 Current limitations

- There is no undo/redo command. Object and script deletion is permanent.
- F2 renames update known project references and script class names, but they do
  not rewrite references to a renamed script class inside other C++ script files,
  or paths embedded inside model files.
- Image-tool graphs currently render through the raster offscreen path. They do
  not include ray-tracing results or OIT transparency.
- The **Image** fixed input has a manual path field and accepts drag from Files,
  but there is no filtered asset picker. Tool nodes have no thumbnail previews.
- The editor does not compile GLSL. Shader configs must reference existing
  compiled SPIR-V files.
- Project zip export/import, distributable SDK packaging, and `.egm`
  skeleton/animation editing are not available as editor UI workflows yet.
- The shader catalog is loaded when the editor starts and is not reloaded when
  a project is opened or shader files are added. The in-editor preview and
  in-editor runtime use that catalog. To verify shader files in the project's
  `Assets/Shaders/` folder, build the project and run the standalone executable
  in `Bin/` (or the equivalent output on non-Windows platforms).

### 13.2 Common fixes

- **Build is disabled:** check the Project panel's Validation section and fix
  all errors. Warnings do not block builds.
- **A camera is missing from Pipeline:** add **Graphic Pipe Input** in the
  Inspector, or use **Add Graphic Pipe Input to Cameras** in the Pipeline panel.
- **A camera or canvas does not show up at runtime:** connect the required
  Pipeline ports (camera `image` to canvas `image`, and canvas actual size to
  camera target size) and fix the validation messages.
- **A script cannot be attached:** the script must have a matching 3D/2D world, a
  valid `.cpp` file, and must be compatible with the selected object's world.
- **A deleted camera still appears in Game:** click **Rebuild (full)** to clear
  `Bin/build` and force a clean rebuild, then click Start again. A normal Start
  scans and removes stale generated classes automatically.
- **A build fails:** inspect the build log shown in the dialog or
  `Bin/build.log`. Fix the first compiler or CMake error and rebuild.

## Related documentation

- [Editor Design](../../design/details/editor-design.md)
- [Project Structure Design](../../design/details/project-structure.md)
- [Code Generation Specification](../../design/details/codegen-spec.md)
- [Script Design](../../design/details/script-design.md)
- [Skeletal Animation System Design (Engine Side)](../../design/details/skeletal-animation-design.md)
- [Development Plan](../../design/plan.md)
