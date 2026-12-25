# 3. Objects panel

> Language: English (United States) · [简体中文](../../../../zh-CN/help/use/editing/objects.md)
> Updated: 2026-12-25
> Manual: [Editor User Manual](../editor-manual.md)

The Objects panel shows the hierarchy under the two roots:

- `Root3D` and its descendants (3D objects).
- `UiRoot` and its descendants (2D objects).

Click an object to select it. The Inspector, Scene viewport, 2D Layout, and
Pipeline panel use the same selection.

## 3.1 Toolbar actions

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

## 3.2 Adding objects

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

## 3.3 Reparenting and deleting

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
