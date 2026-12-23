# PreviewWorld

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/editor/preview/PreviewWorld.md)
> Source: [PreviewWorld.hpp](../../../../../../../src/editor/preview/PreviewWorld.hpp) · [PreviewWorld.cpp](../../../../../../../src/editor/preview/PreviewWorld.cpp)
> File: [PreviewWorld.hpp / PreviewWorld.cpp](PreviewWorld.hpp.md)

## Overview

Scene-preview world with stable roots, the editor camera, preview objects, and rebuild/sync/picking operations.

## Code comments

```cpp
// Stable preview roots plus the generic prototype objects derived from the
// project's 3D object tree. Scene preview ignores project cameras and all 2D
// content, and always uses the default mesh shader.

        // Internal 2D canvas that presents the editor camera. The editor may
        // mount it in another world's 2D root so the Scene camera can render
        // alongside a live Game view without replacing the Game world.

        // Rebuilds preview nodes from scratch (mesh loading included). The
        // caller is responsible for calling Engine::reloadSceneAssets() before
        // the next render so GPU caches are rebuilt for the new node set.

        // Removes all project preview nodes while keeping the stable roots and
        // the editor camera.

        // Copies non-structural values (transforms, colors, lights, animator
        // controls) into the current preview nodes.

        // Positions the internal viewport canvas so the editor camera renders
        // only inside the Scene dock window content region (normalized to the
        // main window: x, y, width, height).

        // Ray-picks the nearest rendered mesh in the scene preview and returns
        // its project object id (0 when nothing was hit).

        // World-space bounds of all meshes in the object's subtree (the
        // object itself when it has a mesh). Returns false when the object
        // has no renderable mesh.
```
