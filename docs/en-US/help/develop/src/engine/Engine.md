# Engine

> Language: English (United States) · [简体中文](../../../../../zh-CN/help/develop/src/engine/Engine.md)
> Source: [Engine.hpp](../../../../../../src/engine/Engine.hpp) · [Engine.cpp](../../../../../../src/engine/Engine.cpp)
> File: [Engine.hpp / Engine.cpp](Engine.hpp.md)

## Overview

Main engine class: owns window and Vulkan lifecycle, scene updates, rendering, and runtime controls.

## Code comments

```cpp
        // rootObject is borrowed and acts as the world origin. Every CameraProp in
        // its tree renders the scene in order; MeshProp objects are drawn only when
        // they also carry a resolved ShaderProp. Mesh submeshes use their
        // MeshMaterial albedo textures when available. Every LightProp contributes
        // to lighting; overlapping camera views are undefined.

        // Adds an independent 2D hierarchy. A 2D Canvas can bind a 3D camera
        // and renders that camera into its Transform2D rectangle.

        // Renderer selection lives on each Camera (rayTracing /
        // rayTracingSupersampling / raytracingShader). Raster views keep using
        // their objects' shader; ray-traced views use the camera's optional
        // raytracingShader config (empty selects the built-in rt.comp).
        // Both raster and ray-tracing pipelines are created at engine startup.
        // The built-in ray tracer uses hardware ray queries/acceleration
        // structures when available, and otherwise falls back to software
        // triangle intersection in rt.comp.

        // Pumps window events and advances one variable-delta logic step.

        // Advances one logic step with an explicit delta. Use this from a
        // fixed-timestep logic loop.

        // Freezes object and 2D updates while window events and rendering keep
        // running. Used by the editor's Game preview Start/Stop controls.

        // Called inside the UI render pass after the engine's 2D rectangles.
        // The editor installs an ImGui renderer here. Only one overlay is
        // supported.

        // Rebuilds GPU mesh/texture caches from the current object tree. Call
        // after adding, removing or editing objects and before the next
        // update/render pass.

        // Swaps the active 3D/2D roots (used by the editor's Scene/Game
        // preview switch). The caller should call reloadSceneAssets() before
        // the next update/render pass. Preview roots must outlive the Engine.

        // Optional editor/preview camera that is not part of the scene object
        // tree. When ignoreSceneCameras is true, scene cameras are ignored for
        // this frame (Scene preview).

        // Maps the engine's normalized project UI/camera viewport space into a
        // sub-rectangle of the window. (0,0,1,1) is the normal full-window
        // mapping; the editor uses this to render the running project inside
        // the Game dock window.

        // Validated mapping graph supplied by the editor or generated project.
        // Its nodes reference existing scene objects; the renderer never
        // creates cameras. Image links map camera outputs to canvas inputs with
        // dynamic canvas sizes (stretched to the target rectangle).

        // Root used to resolve ImageSource nodes from Assets/Images when the
        // editor runs a generated project in-process.

        // Pipes discovered in the scene plus any pipes registered by the user.
```

## Examples

```cpp
int runSample(){
    TestRoot root;
    TestRoot2D root2D;
    root.camera.pipe = &root2D.cameraPipe;

    Engine engine(&root, &root2D, 1280, 720, "EngineG - Samples");
    runEngine(engine);
    return EXIT_SUCCESS;
}
```

Source: [src/test/main.cpp](../../../../../../src/test/main.cpp)
