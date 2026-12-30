# Prefabs and dynamic_children

> Language: English (United States) · [简体中文](../../../../zh-CN/help/use/scripting/prefab.md)
> Updated: 2026-12-30
> Manual: [Editor User Manual](../editor-manual.md)
> Related: [Scripting Guide](scripting.md) · [Scripts panel](scripts-panel.md)

In EngineG, a prefab is a reusable C++ object class. A 3D prefab derives from `BasicObject`; a 2D prefab derives from `BasicObject2D`. Property components are combined with `registerProperty(...)`; when the prefab needs its own behavior, it can mix in `MonoBehavior`/`MonoBehavior2D` just like a generated object class.

After a script creates an instance, it adds the pointer to the parent object's `dynamic_children`. The engine includes `dynamic_children` in behavior lifecycle traversal, update, render, and destruction, and otherwise treats them like the `const_children` generated from the project. Dynamic objects do not appear in the editor's Objects panel and are not written to `Objects/` or saved in project data.

- Use `dynamic_children` to mount runtime prefabs. `const_children` is assembled by generated code from project-object parent/child relationships; do not modify it.
- A 3D dynamic object inherits its parent's world transform; a 2D dynamic object uses its own normalized coordinates relative to the canvas.
- The engine only borrows pointers in `dynamic_children`; it does not create or destroy those objects. A script or another owner is responsible for their ownership.
- Object classes generated from editor `Objects/` under `Generated/Classes/<Class>.hpp` can also be instantiated and added to `dynamic_children`. Such a generated class does not automatically reproduce the template object's editor child relationships or pipeline bindings.

## Example: a bullet prefab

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

## Creation time and lifecycle

A prefab can have its own `MonoBehavior`. In that case, mount it and complete its lifecycle as follows:

| Creation point | Mounting steps |
| --- | --- |
| In `onInit`, added to the current object's `dynamic_children` | After adding it, call `attachEngine(engine())`. The engine's current initialization traversal calls its `initBehaviors()`, and the following start traversal calls `startBehaviors()`; do not call `startBehaviors()` early in this phase. |
| In `onStart` or a later callback | After adding it, call `attachEngine(engine())`, `initBehaviors()`, and `startBehaviors()` in that order. |
| A prefab containing only properties and no behavior | No behavior lifecycle entry points are needed; add it to `dynamic_children`. |

When a mesh/texture prefab is created in `onStart` or later, call `engine().reloadSceneAssets()` after the batch is added. When it is added to the current object's `dynamic_children` in `onInit`, the engine's subsequent asset initialization includes it, so no separate call is needed.

## Prefabs with their own behaviors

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

Such a prefab must complete its behavior lifecycle at the times described in [Creation time and lifecycle](#creation-time-and-lifecycle). When mounting it in `onStart` or a later callback, explicitly call `attachEngine`, `initBehaviors`, and `startBehaviors`; when adding it to the current object's `dynamic_children` in `onInit`, call only `attachEngine` and let the engine traversal handle the remaining phases. Without the required mounting calls, the behavior object exists but never receives a valid `engine()` reference or the expected lifecycle callbacks.

## Ownership and deletion

- `dynamic_children` only borrows pointers. The example uses `std::unique_ptr` to own prefab instances; the owner must destroy them only after the engine no longer traverses these objects.
- During normal runtime shutdown, the engine first destroys and detaches dynamic-child behaviors, after which runtime state and script members are destroyed; the example therefore does not delete prefabs manually.
- To remove a prefab while the runtime is running, first remove its pointer from `dynamic_children`, then call `destroyBehaviors()` and `detachEngine()` according to its behavior state, and then release it. A prefab with its own dynamic subtree needs its descendants handled first. Never delete an object that is still in `dynamic_children`.
- Add or remove runtime children inside behavior callbacks; do not modify `dynamic_children` from other threads.

## 2D prefabs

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

## Limitations and notes

- Dynamic objects are not written to project data and are rebuilt by scripts on each runtime start.
- Prefab object classes do not automatically appear in the editor, and their behavior scripts cannot be attached as a behavior list on a generated object; combine properties or behaviors with `registerProperty(...)` instead.
- New runtime instances do not automatically join the generated project pipeline mapping graph. Dynamic prefabs are suitable for scene content such as meshes and lights; cameras, canvases, and pipeline nodes should continue to be managed as project objects.
- `reloadSceneAssets()` rebuilds scene resource caches and clears animation runtime state. Call it only after adding or modifying meshes/textures and other resources, preferably in batches.

## Related documentation

- [Scripting Guide](scripting.md)
- [Scripts panel](scripts-panel.md)
- [Mouse and keyboard input](input.md)
- [Script Design](../../../design/details/script.md)
- [Properties and Items](../../../design/details/properties.md)
- [MonoBehavior code documentation](../../develop/src/engine/objects/MonoBehavior.md)
- [BasicObject code documentation](../../develop/src/engine/objects/BasicObject.md)
