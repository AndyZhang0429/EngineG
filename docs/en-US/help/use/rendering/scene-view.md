# 9. Scene view

> Language: English (United States) · [简体中文](../../../../zh-CN/help/use/rendering/scene-view.md)
> Updated: 2026-12-25
> Manual: [Editor User Manual](../editor-manual.md)

The Scene panel is the 3D editing viewport. It uses the editor camera, not a
project camera, and shows 3D objects only. Project camera components and 2D
canvases are configured for the Game view and Pipeline.

## 9.1 Selecting and transforming

- Click an object in the viewport to select it.
- Press `Escape` to deselect.
- The toolbar modes are **View**, **Move**, **Rotate**, and **Scale**.
- In a transform mode, drag the axis, plane, or center handles of the gizmo to
  modify the selected object. View mode leaves the gizmo hidden and is used for
  camera navigation.

### Example — Move a mesh with the gizmo

1. Select `Ninja` in Objects and focus the Scene panel (`Ctrl+1`).
2. Choose **Move** in the Scene toolbar.
3. Drag the green Y-axis arrow upward by about one unit. The Inspector's
   **Translate** Y value should increase by the same amount.
4. Switch to **Rotate** or **Scale** and drag an axis ring or handle; press
   `Escape` to deselect.

## 9.2 Editor camera controls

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
