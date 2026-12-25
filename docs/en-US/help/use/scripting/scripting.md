# EngineG Scripting Guide

> Language: English (United States) · [简体中文](../../../../zh-CN/help/use/scripting/scripting.md)
> Updated: 2026-12-25
> Applies to the current development build of EngineG.
> Related: [Editor User Manual](../editor-manual.md) · [Script Design](../../../design/details/script.md) · [Properties and Items](../../../design/details/properties.md)

## Overview

Scripts are C++ behavior classes under `Scripts/`. After a project is built or **Start** is pressed, the runtime mixes the scripts listed in an object's `behavior` array into its generated object class and calls their lifecycle callbacks. Scripts run only in the generated runtime; scene previews, 2D Layout, and the stopped Game preview do not execute scripts.

This guide covers writing behavior scripts, accessing properties, and mounting runtime prefabs through `dynamic_children`. For creating, attaching, and deleting scripts in the editor, see the [Scripts panel](scripts-panel.md) section of the editor manual.

## 1. Script files and classes

- Each behavior script is a pair of files with the same stem: `Scripts/<Name>.hpp` and `Scripts/<Name>.cpp`. The class name must equal the file stem; for example, `Scripts/Tilt.hpp` defines `Tilt`. Scripts may be placed in subdirectories of `Scripts/`.
- A 3D script directly inherits `public MonoBehavior`; a 2D script directly inherits `public MonoBehavior2D`. Use non-virtual inheritance, do not mark the class `final`, and do not derive one script from another script class.
- Script classes live in the global namespace and must be default-constructible. Class and file names must be unique in the project and must not collide with engine types, generated object classes, or other scripts.
- A 3D script can only be attached to a 3D object, and a 2D script only to a 2D object. An attached script must have both its `.hpp` and `.cpp` files.
- Scripts may keep state in ordinary C++ members. Script fields do not appear in the Inspector; after editing a script, rebuild or start the project. There is currently no runtime hot reload.
- The generator mixes scripts in the order of the object's `behavior` array. Script classes and generated object classes share the global namespace.

## 2. MonoBehavior lifecycle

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
- The engine manages the lifecycle of ordinary scripts; do not call `initBehaviors()` or `startBehaviors()` manually from a script. Those entry points exist only for manually mounting dynamic prefabs; see Section 4.

## 3. Accessing properties and behaviors

- `owner()` returns the object that owns the behavior: `BasicObject*` in 3D and `BasicObject2D*` in 2D.
- A 3D object always has `owner()->transform` with `translate`, `rotate` (quaternion `[x,y,z,w]`), and `scale`; a 2D object always has `owner()->transform2D` with `position`, `width`, and `height`.
- Access optional property components with `dynamic_cast` and check for null. For components and fields, see [Properties and Items](../../../design/details/properties.md). C++ member names sometimes differ from JSON fields, for example `Mesh::sourcePath` corresponds to JSON `source`, and `Camera::nearPlane` corresponds to `near`.
- `engine()` exposes runtime services. For example, use `isKeyDown(Engine::Key::W)`, `isKeyPressed(Engine::Key::Space)`, `isMouseButtonDown(...)`, `isMouseButtonPressed(...)`, and `mouseState()` for input.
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

## 4. Prefabs and dynamic_children

In EngineG, a prefab is a reusable C++ object class. A 3D prefab derives from `BasicObject`; a 2D prefab derives from `BasicObject2D`. Property components are combined with `registerProperty(...)`; when the prefab needs its own behavior, it can mix in `MonoBehavior`/`MonoBehavior2D` just like a generated object class.

After a script creates an instance, it adds the pointer to the parent object's `dynamic_children`. The engine includes `dynamic_children` in behavior lifecycle traversal, update, render, and destruction, and otherwise treats them like the `const_children` generated from the project. Dynamic objects do not appear in the editor's Objects panel and are not written to `Objects/` or saved in project data.

- Use `dynamic_children` to mount runtime prefabs. `const_children` is assembled by generated code from project-object parent/child relationships; do not modify it.
- A 3D dynamic object inherits its parent's world transform; a 2D dynamic object uses its own normalized coordinates relative to the canvas.
- The engine only borrows pointers in `dynamic_children`; it does not create or destroy those objects. A script or another owner is responsible for their ownership.
- Object classes generated from editor `Objects/` under `Generated/Classes/<Class>.hpp` can also be instantiated and added to `dynamic_children`. Such a generated class does not automatically reproduce the template object's editor child relationships or pipeline bindings.

### 4.1 Example: a bullet prefab

The following `Bullet` class is defined in `Spawner.cpp`. Project builds compile `.cpp` files under `Scripts/`, so it needs no `Objects/` entry. Replace `bullet.obj` with a model that actually exists under `Assets/Models/`.

`Scripts/Spawner.hpp`:

```cpp
#pragma once

#include <engine/objects/BasicObject.hpp>
#include <engine/objects/MonoBehavior.hpp>

#include <memory>
#include <vector>

class Spawner : public MonoBehavior {
public:
    void onStart() override;

private:
    std::vector<std::unique_ptr<BasicObject>> ownedPrefabs_;
};
```

`Scripts/Spawner.cpp`:

```cpp
#include "Spawner.hpp"

#include <engine/Engine.hpp>
#include <engine/objects/properties/Mesh.hpp>
#include <engine/objects/properties/Shader.hpp>

class Bullet final :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp)
{
public:
    Bullet(){
        mesh.sourcePath = "bullet.obj";
        mesh.loadModel(mesh.sourcePath);
        shader.configFile = "mesh.json";
    }
};

void Spawner::onStart(){
    BasicObject* parent = owner();
    if(parent == nullptr){
        return;
    }

    for(int index = 0; index < 3; ++index){
        auto* bullet = new Bullet();
        bullet->transform.translate = {0.0, 0.4 * index, 0.0};
        parent->dynamic_children.push_back(bullet);
        ownedPrefabs_.emplace_back(bullet);
    }

    engine().reloadSceneAssets();
}
```

`Bullet` gets mesh and shader components by inheriting `MeshProp` and `ShaderProp`; `Spawner` is a `MonoBehavior` attached to a scene object. `ownedPrefabs_` owns the prefab instances, while `owner()->dynamic_children` only borrows their pointers. This `Bullet` has no behavior of its own, so no behavior lifecycle entry points need to be called after creation; it is still rendered, and the parent script can update its position or properties through `ownedPrefabs_` in `onUpdate`.

`engine().reloadSceneAssets()` makes the runtime rebuild scene resource caches after new meshes and textures are added. It also clears animation runtime state, so call it once after a batch of creations, not every frame.

### 4.2 Creation time and lifecycle

A prefab can have its own `MonoBehavior`. In that case, mount it and complete its lifecycle as follows:

| Creation point | Mounting steps |
| --- | --- |
| In `onInit`, added to the current object's `dynamic_children` | After adding it, call `attachEngine(engine())`. The engine's current initialization traversal calls its `initBehaviors()`, and the following start traversal calls `startBehaviors()`; do not call `startBehaviors()` early in this phase. |
| In `onStart` or a later callback | After adding it, call `attachEngine(engine())`, `initBehaviors()`, and `startBehaviors()` in that order. |
| A prefab containing only properties and no behavior | No behavior lifecycle entry points are needed; add it to `dynamic_children`. |

When a mesh/texture prefab is created in `onStart` or later, call `engine().reloadSceneAssets()` after the batch is added. When it is added to the current object's `dynamic_children` in `onInit`, the engine's subsequent asset initialization includes it, so no separate call is needed.

### 4.3 Prefabs with their own behaviors

To give a prefab a behavior, mix the behavior script class into the prefab class with `registerProperty(...)`, and set its owner and register it in the constructor, as generated object classes do. `BulletSpin` must be a `MonoBehavior`-derived class:

```cpp
class Bullet final :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp),
    registerProperty(BulletSpin)
{
public:
    Bullet(){
        mesh.sourcePath = "bullet.obj";
        mesh.loadModel(mesh.sourcePath);
        shader.configFile = "mesh.json";

        auto* spin = static_cast<BulletSpin*>(this);
        spin->setOwner(this);
        registerBehavior(spin);
    }

    ~Bullet() override {
        destroyBehaviors();
    }
};
```

Such a prefab must complete its behavior lifecycle at the times described in Section 4.2. When mounting it in `onStart` or a later callback, explicitly call `attachEngine`, `initBehaviors`, and `startBehaviors`; when adding it to the current object's `dynamic_children` in `onInit`, call only `attachEngine` and let the engine traversal handle the remaining phases. Without the required mounting calls, the behavior object exists but never receives a valid `engine()` reference or the expected lifecycle callbacks.

### 4.4 Ownership and deletion

- `dynamic_children` only borrows pointers. The example uses `std::unique_ptr` to own prefab instances; the owner must destroy them only after the engine no longer traverses these objects.
- During normal runtime shutdown, the engine first destroys and detaches dynamic-child behaviors, after which runtime state and script members are destroyed; the example therefore does not delete prefabs manually.
- To remove a prefab while the runtime is running, first remove its pointer from `dynamic_children`, then call `destroyBehaviors()` and `detachEngine()` according to its behavior state, and then release it. A prefab with its own dynamic subtree needs its descendants handled first. Never delete an object that is still in `dynamic_children`.
- Add or remove runtime children inside behavior callbacks; do not modify `dynamic_children` from other threads.

### 4.5 2D prefabs

A 2D prefab derives from `BasicObject2D`, gets rectangle properties by mixing in `Rect2DProp`, and is mounted through `MonoBehavior2D`. Example:

```cpp
class Tile final :
    public BasicObject2D,
    registerProperty(Rect2DProp)
{
public:
    Tile(){
        transform2D.position = {0.1, 0.1, 0.0};
        transform2D.width = 0.2;
        transform2D.height = 0.1;
        color = {0.2, 0.7, 1.0, 1.0};
    }
};
```

- The 2D parent's `dynamic_children` is `std::vector<BasicObject2D*>`; do not add 3D prefabs to it, or vice versa.
- 2D children use their own normalized coordinates relative to the canvas; a parent's `transform2D` is not stacked onto them.
- `CanvasProp` requires a valid `GraphicPipe*` binding. A canvas created at runtime does not automatically enter the project pipeline graph built by the code generator, so camera and canvas nodes should remain project objects in the editor.

## 5. Limitations and notes

- Scripts run only in the generated runtime; Scene, 2D Layout, and the stopped Game preview do not execute scripts. Dynamic objects are not written to project data and are rebuilt by scripts on each runtime start.
- Prefab object classes do not automatically appear in the editor, and their behavior scripts cannot be attached as a behavior list on a generated object; combine properties or behaviors with `registerProperty(...)` instead.
- New runtime instances do not automatically join the generated project pipeline mapping graph. Dynamic prefabs are suitable for scene content such as meshes and lights; cameras, canvases, and pipeline nodes should continue to be managed as project objects.
- For compatibility with standalone runs, do not rely on window or Vulkan interfaces in `onInit`; use them from `onStart` onward.
- `reloadSceneAssets()` rebuilds scene resource caches and clears animation runtime state. Call it only after adding or modifying meshes/textures and other resources, preferably in batches.
- Scripts have no Inspector reflection and no runtime hot reload. Rebuild and start the project after editing a script.
- Do not use `static_cast<MonoBehavior*>` or `static_cast<MonoBehavior2D*>` on a generated object with multiple behaviors; use concrete script types with `dynamic_cast` or `getBehavior<T>()`.

## Related documentation

- [Editor User Manual](../editor-manual.md)
- [Script Design](../../../design/details/script.md)
- [Properties and Items](../../../design/details/properties.md)
- [MonoBehavior code documentation](../../develop/src/engine/objects/MonoBehavior.md)
- [BasicObject code documentation](../../develop/src/engine/objects/BasicObject.md)
- [Engine code documentation](../../develop/src/engine/Engine.md)
