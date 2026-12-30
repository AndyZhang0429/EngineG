# EngineG Object, Property, and Script Editing

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/object-property-script-editing.md)
> Updated: 2026-12-25
> Related: [Development Plan](../plan.md) · [Properties and Items](properties.md) · [Editor Design](editor.md) · [Script Design](script.md) · [Project Browser Preview and Open](project-browser.md) · [Editor User Manual](../../help/use/editor-manual.md)

## Overview

Object, property, and script editing covers the object tree, presets, Inspector property components, script and Files panels, and reference maintenance after renames.

## Items

- [x] Objects tree with 3D and 2D roots, selection, rename, duplicate, delete, drag-to-reparent, and right-click **Add Child** presets.
- [x] Presets: Empty, Mesh, Camera, Light, Rect, Canvas. Camera presets include `graphicPipeInput`; Mesh presets include a default shader.
- [x] Inspector with a built-in Transform, add/remove property components, and an attached **Behaviors** list with up/down ordering.
- [x] Scripts panel creates 3D/2D `MonoBehavior` scripts, lists existing scripts, attaches them to the selected object, and deletes scripts with reference cleanup.
- [x] Files panel browses `Assets/` and `Scripts/`; files can be dragged onto Mesh Source, Shader Config, Camera Raytracing shader, Image path, or Behaviors.
- [x] `F2` renames the selected object in Objects, or the selected file/folder in Files. File and folder renames update known project references (Mesh Source, Shader Config, Camera Raytracing shader, Image paths, Behaviors, and matching shader-config SPIR-V paths). Script `.hpp`/`.cpp` renames also rename the paired file, synchronize the class name, and update Behaviors. Required project folders are protected, and target-name collisions are rejected.
- [x] Component fields are validated and serialized to the project data format.
- [ ] Single-click Inspector preview and double-click open in the project browser (planned for `0.2.0`; see [Project Browser Preview and Open](project-browser.md)).
- [x] The same script can be attached to multiple objects; both the Inspector and the Scripts panel can attach an already used script, and each object owns an independent behavior instance.
