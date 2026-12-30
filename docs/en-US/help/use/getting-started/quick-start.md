# Quick start: a camera-to-canvas scene

> Language: English (United States) · [简体中文](../../../../zh-CN/help/use/getting-started/quick-start.md)
> Updated: 2026-12-25
> Manual: [Editor User Manual](../editor-manual.md)

This walkthrough creates a project, adds a camera and a canvas, connects the
required camera/canvas links, optionally displays a mesh, and runs the result.

## Create the project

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

## Add and position the camera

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

## Add the canvas

1. Right-click `UiRoot` and choose **Add Child → Canvas**.
2. Select the new `CanvasObject`, press `F2`, rename it `GameCanvas`, and press
   Enter.
3. For this walkthrough, leave the default 2D transform (position
   `(0.1, 0.1, 1.0)`, width `0.5`, height `0.5`). The
   [2D Layout panel](../rendering/layout-2d.md) shows how to move and resize it.

## Wire the camera/canvas pipeline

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
standard camera-to-canvas setup described in the [Pipeline panel](../rendering/pipeline.md).

## Add a visible mesh (optional)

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

## Save, start, and stop

1. Press `Ctrl+S` (or **File → Save**). The Project panel should show **Saved**.
2. Focus the Game panel (`Ctrl+2`) and click **Start**. The first Start
   validates the project, generates code, builds the project, and loads the
   runtime.
3. When the build finishes, the Game view runs the generated scene. Without a
   mesh, the canvas shows the camera's background/clear output; if you added the
   mesh, it appears inside the canvas.
4. Click **Stop** to return to the stopped preview.

Expected result: a clean build, a running Game view with the camera image in
`GameCanvas`, and no validation errors. If Start is disabled or the build fails,
see [Builds, code generation, and validation](../building/builds.md) and
[Limitations and troubleshooting](../reference/limitations.md).

Next, you can:

- add motion with the Bob script example in the [Scripts panel](../scripting/scripts-panel.md);
- try ray tracing on this camera in the [Inspector](../editing/inspector.md);
- rename a referenced file with F2 in the [Files panel](../editing/files.md).
