# ScenePanel.cpp

> 语言：简体中文 · [English (United States)](../../../../../../en-US/help/develop/src/editor/panels/ScenePanel.cpp.md)
> 源码：[ScenePanel.cpp](../../../../../../../src/editor/panels/ScenePanel.cpp)
> 目录：[src/editor/panels](README.md)

## 概述

实现场景视口：编辑器相机叠加、选择、拾取和 3D 操纵器。

## 代码注释

```cpp
// Scene viewport: editor camera overlays, selection, picking and 3D gizmos.

            // Plane handles sit inside the axes. Test their projected
            // quadrilaterals first so they win over intersecting axis lines.

        // Unity-style scene markers for project cameras and lights. They are
        // annotations only: they never modify or replace the objects.

        // Gizmo handles are drawn above markers and consume their own clicks.
```
