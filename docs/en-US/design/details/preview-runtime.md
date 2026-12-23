# EngineG Preview and Runtime

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/preview-runtime.md)
> Updated: 2026-12-23
> Related: [Development Plan](../plan.md) · [Editor Design](editor-design.md) · [Skeletal Animation System Design (Engine Side)](skeletal-animation-design.md)

## Overview

Preview and runtime describe Scene, Game, and 2D Layout views, and starting and stopping the generated runtime inside the editor.

## Items

- [x] **Scene:** 3D editing viewport with the editor camera, object picking, and View/Move/Rotate/Scale gizmos.
- [x] **Game:** project camera/canvas preview when stopped; **Start** builds and loads the generated project runtime in-process; **Stop** unloads it.
- [x] Scene and Game can be docked side by side, with the editor camera in Scene and the project/runtime camera in Game.
- [x] **2D Layout** panel with multiple edit-frame aspect ratios, normalized coordinates, drag move, eight resize handles, and shared selection.
