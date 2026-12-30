# EngineG Scripting Guide

> Language: English (United States) · [简体中文](../../../../zh-CN/help/use/scripting/scripting.md)
> Updated: 2026-12-25
> Applies to the current development build of EngineG.
> Related: [Editor User Manual](../editor-manual.md) · [Script Design](../../../design/details/script.md) · [Properties and Items](../../../design/details/properties.md)

## Overview

Scripts are C++ behavior classes under `Scripts/`. After a project is built or **Start** is pressed, the runtime mixes the scripts listed in an object's `behavior` array into its generated object class and calls their lifecycle callbacks. Scripts run only in the generated runtime; scene previews, 2D Layout, and the stopped Game preview do not execute scripts.

This guide covers writing behavior scripts and accessing properties. For mounting runtime prefabs through `dynamic_children`, see [Prefabs and dynamic_children](prefab.md); for mouse and keyboard input, see [Mouse and keyboard input](input.md). For creating, attaching, and deleting scripts in the editor, see the [Scripts panel](scripts-panel.md) section of the editor manual.

## Script files and classes

- Each behavior script is a pair of files with the same stem: `Scripts/<Name>.hpp` and `Scripts/<Name>.cpp`. The class name must equal the file stem; for example, `Scripts/Tilt.hpp` defines `Tilt`. Scripts may be placed in subdirectories of `Scripts/`.
- A 3D script directly inherits `public MonoBehavior`; a 2D script directly inherits `public MonoBehavior2D`. Use non-virtual inheritance, do not mark the class `final`, and do not derive one script from another script class.
- Script classes live in the global namespace and must be default-constructible. Class and file names must be unique in the project and must not collide with engine types, generated object classes, or other scripts.
- A 3D script can only be attached to a 3D object, and a 2D script only to a 2D object. An attached script must have both its `.hpp` and `.cpp` files.
- Scripts may keep state in ordinary C++ members. Script fields do not appear in the Inspector; after editing a script, rebuild or start the project. There is currently no runtime hot reload.
- The generator mixes scripts in the order of the object's `behavior` array. Script classes and generated object classes share the global namespace.

## MonoBehavior lifecycle

`MonoBehavior` (3D) and `MonoBehavior2D` (2D) have identical callback signatures; only the return type of `owner()` differs. Override the callbacks you need; the others keep their empty defaults.

| Callback | When it runs | Use and notes |
| --- | --- | --- |
| `onInit()` | Once per behavior, before `onStart`; all behaviors already have engine references | Prepare runtime data, such as loading or replacing meshes and injecting animation clips. Only `owner()` and `engine()` are guaranteed; do not depend on the window or Vulkan being initialized. |
| `onStart()` | Once per behavior, after window/Vulkan initialization and before the first frame | Start runtime logic; window-related interfaces and input queries are available. |
| `onUpdate(double deltaSeconds)` | Every logic step, pre-order, before children | Main game logic; the callback may modify Transforms and properties. |
| `onReversedUpdate(double deltaSeconds)` | Every logic step, post-order, after all descendants | Logic that must wait for children to finish updating. |
| `onRender()` | Every render, pre-order, before children | Rendering-related work; do not advance simulation logic in a render callback. |
| `onReversedRender()` | Every render, post-order, after all descendants | Cleanup work that depends on descendant rendering results. |
| `onDestroy()` | Once per behavior when the engine stops or is destroyed; `engine()` is still valid and the hierarchy is still intact | Release external resources or unregister handlers; do not throw exceptions. |

- The 3D and 2D pre-order/post-order structure is the same: parent `onUpdate` → children update → parent `onReversedUpdate`; render callbacks follow the same structure. 2D has no skeletal-animation step.
- When an object has multiple behaviors, callbacks run in behavior-list order. Access a specific behavior through its concrete script type; generated object classes can contain multiple behavior-base copies, so do not use `static_cast<MonoBehavior*>` or `static_cast<MonoBehavior2D*>` in place of the concrete type.
- `deltaSeconds` is clamped to `[0, 0.1]`. Player input queries are available from `onStart` onward.
- The engine holds the scene lock while callbacks run. You may safely modify Transforms and properties inside callbacks, but do not modify the object tree directly from other threads.
- The engine manages the lifecycle of ordinary scripts; do not call `initBehaviors()` or `startBehaviors()` manually from a script. Those entry points exist only for manually mounting dynamic prefabs; see [Prefabs and dynamic_children](prefab.md).

## Accessing properties and behaviors

- `owner()` returns the object that owns the behavior: `BasicObject*` in 3D and `BasicObject2D*` in 2D.
- A 3D object always has `owner()->transform` with `translate`, `rotate` (quaternion `[x,y,z,w]`), and `scale`; a 2D object always has `owner()->transform2D` with `position`, `width`, and `height`.
- Access optional property components with `dynamic_cast` and check for null. For components and fields, see [Properties and Items](../../../design/details/properties.md). C++ member names sometimes differ from JSON fields, for example `Mesh::sourcePath` corresponds to JSON `source`, and `Camera::nearPlane` corresponds to `near`.
- `engine()` exposes runtime services. For example, use `isKeyDown(Engine::Key::W)`, `isKeyPressed(Engine::Key::Space)`, `isMouseButtonDown(...)`, `isMouseButtonPressed(...)`, and `mouseState()` for input. See [Mouse and keyboard input](input.md) for the full key names, mouse buttons, and examples.
- To access another behavior on the same object, use `owner()->getBehavior<OtherBehavior>()`, or `dynamic_cast<OtherBehavior*>(owner())` when the concrete type is known.

### Example: a Tilt behavior

`Scripts/Tilt.hpp`:

```cpp
#pragma once

#include <engine/objects/MonoBehavior.hpp>

class Tilt : public MonoBehavior {
public:
    void onUpdate(double deltaSeconds) override;

private:
    double elapsed_ = 0.0;
};
```

`Scripts/Tilt.cpp`:

```cpp
#include "Tilt.hpp"

#include <engine/objects/BasicObject.hpp>
#include <engine/objects/properties/Mesh.hpp>

#include <cmath>

void Tilt::onUpdate(double deltaSeconds){
    if(owner() == nullptr){
        return;
    }

    elapsed_ += deltaSeconds;
    owner()->transform.rotate = {
        0.0,
        std::sin(elapsed_ * 1.5),
        0.0,
        std::cos(elapsed_ * 1.5)
    };

    if(auto* mesh = dynamic_cast<MeshProp*>(owner())){
        mesh->mesh.color = {1.0, 0.2, 0.2};
    }
}
```

The 3D `BasicObject` has `TransformProp` built in, so `owner()->transform` is directly accessible. Optional components such as `MeshProp` require a cast and null check. A 2D script uses `MonoBehavior2D` and `BasicObject2D`, accessing `owner()->transform2D` and `Rect2DProp`/`CanvasProp`.

## Limitations and notes

- Scripts run only in the generated runtime; Scene, 2D Layout, and the stopped Game preview do not execute scripts. Dynamic objects are not written to project data and are rebuilt by scripts on each runtime start.
- For compatibility with standalone runs, do not rely on window or Vulkan interfaces in `onInit`; use them from `onStart` onward.
- Scripts have no Inspector reflection and no runtime hot reload. Rebuild and start the project after editing a script.
- Do not use `static_cast<MonoBehavior*>` or `static_cast<MonoBehavior2D*>` on a generated object with multiple behaviors; use concrete script types with `dynamic_cast` or `getBehavior<T>()`.

## Related documentation

- [Editor User Manual](../editor-manual.md)
- [Scripts panel](scripts-panel.md)
- [Prefabs and dynamic_children](prefab.md)
- [Mouse and keyboard input](input.md)
- [Script Design](../../../design/details/script.md)
- [Properties and Items](../../../design/details/properties.md)
- [MonoBehavior code documentation](../../develop/src/engine/objects/MonoBehavior.md)
- [BasicObject code documentation](../../develop/src/engine/objects/BasicObject.md)
- [Engine code documentation](../../develop/src/engine/Engine.md)
