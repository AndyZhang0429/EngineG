# ScenePanel.cpp

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/editor/panels/ScenePanel.cpp.md)
> Source: [ScenePanel.cpp](../../../../../../../src/editor/panels/ScenePanel.cpp)
> Directory: [src/editor/panels](README.md)

## Overview

Implements the Scene viewport: editor-camera overlays, selection, picking, and 3D gizmos.

## Code comments

```cpp
// Scene viewport: editor camera overlays, selection, picking and 3D gizmos.

            // Plane handles sit inside the axes. Test their projected
            // quadrilaterals first so they win over intersecting axis lines.

        // Unity-style scene markers for project cameras and lights. They are
        // annotations only: they never modify or replace the objects.

        // Gizmo handles are drawn above markers and consume their own clicks.
```
