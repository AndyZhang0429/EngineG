# 7. Pipeline panel

> Language: English (United States) · [简体中文](../../../../zh-CN/help/use/rendering/pipeline.md)
> Updated: 2026-12-30
> Manual: [Editor User Manual](../editor-manual.md)

The Pipeline panel is the graph of camera views, canvases, property pipes, and
optional image tools.

## 7.1 Nodes and ports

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

When a camera object has `hidden` enabled, its camera node and `image` output
remain, but the output is a fully transparent image (RGBA 0). The camera does
not switch to the default camera and does not draw the skybox, background,
scene, or 3D particles. The Canvas and subsequent image tools still process
that transparent image.

## 7.2 Connecting and disconnecting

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

## 7.3 Tools and fixed inputs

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

### Example — Blend a still image over the camera view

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

## 7.4 Working with the graph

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
