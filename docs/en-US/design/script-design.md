# EngineG Script Design

> Language: English (United States) · [简体中文](../../zh-CN/design/script-design.md)
> Status: v3 (updated 2026-12-22). Supersedes v2.
> Related: [Editor Design](editor-design.md) ·
> [Code Generation Specification](codegen-spec.md) ·
> [Project Structure Design](project-structure.md) ·
> [Skeletal Animation System Design (Engine Side)](skeletal-animation-design.md)
> Scope: This document is the single source of truth for the script system. 3D
> and 2D each have a parallel set of types, with identical lifecycle and
> attachment rules; projects have no scene concept; engine animation is
> controlled through `AnimatorProp`, and behaviors gain an `onInit` hook.

## 1. Current state (implemented)

| Capability | Implementation | Status |
| --- | --- | --- |
| 3D behavior base `MonoBehavior` (`owner()`, `engine()`, `onInit` plus six hooks, including the reversed ones) | `objects/MonoBehavior.hpp` | Available |
| 3D object `BasicObject` behavior aggregation, `onUpdate/onReversedUpdate/onRender/onReversedRender`, `attach/init/start/destroy` | `objects/BasicObject.hpp/.cpp` | Available |
| 2D behavior base `MonoBehavior2D` | `objects/MonoBehavior2D.hpp` | Available |
| 2D object `BasicObject2D` behavior aggregation (including reversed callbacks) | `objects/BasicObject2D.hpp/.cpp` | Available |
| attach/init/start and destroy/detach in the Engine constructor/destructor (`onInit` before the window/Vulkan is created) | `Engine.cpp` | Available (both the 3D and 2D roots) |
| `Engine::update()` / `update(delta)` drive forward and reversed `update`; `render()` drives forward and reversed `render` | `Engine.cpp` | Available |
| Pre-editor script directory `src/test/scripts/` | `CameraOrbit`, `ToggleRendererBehavior`, `LogicFpsBehavior`, `RenderTimeBehavior`, `ArmSwingBehavior` (demonstrates `onInit` animation) | Available |
| Editor, code generator, script reflection | `src/editor` is still empty | To do |

## 2. Type correspondence

| | 3D | 2D |
| --- | --- | --- |
| Object base class | `BasicObject` (`TransformProp`) | `BasicObject2D` (`Transform2DProp`) |
| Behavior base class | `MonoBehavior` | `MonoBehavior2D` |
| `owner()` | `BasicObject*` | `BasicObject2D*` |
| `engine()` | `Engine&` | `Engine&` |
| Property composition macro | `registerProperty(X)` | Same |
| Object tree root | `BasicObject` (inherited by the root class) | `Root2D` (inherited by the root class) |
| Typical properties | `MeshProp`/`ShaderProp`/`CameraProp`/`LightProp`/`GraphicPipeInputProp` | `Rect2DProp`/`CanvasProp` |
| Script base-class constraints | Directly inherits `MonoBehavior` (non-virtual) | Directly inherits `MonoBehavior2D` (non-virtual) |

The 3D and 2D hooks have identical signatures but different owner types; the
generated class chooses its behavior base class according to the tree the object
belongs to. The hooks are `onInit` (once, after all behaviors are attached to
the Engine and before `onStart`), `onStart/onUpdate/onRender/onDestroy`, and
the **reversed** callbacks `onReversedUpdate(double)` / `onReversedRender()`: a
parent's forward callbacks run before its children, and the reversed callbacks
run after the entire subtree. `ArmSwingBehavior` demonstrates loading/adding
model animation clips in `onInit` and handing them to `AnimatorProp`.

## 3. Lifecycle

The Engine owns start/stop; generated classes only register:

```mermaid
sequenceDiagram
    participant State as EngineState (generated class)
    participant Engine as Engine
    participant Behaviors as 3D/2D behaviors
    participant Logic as Logic thread
    participant Render as Render thread

    Note over State: EngineState construction<br/>Each object: construct → setOwner(this) → registerBehavior(...) (onInit/onStart are not called)<br/>EngineState constructor body: attach const_children, bind pipes
    Engine->>Behaviors: Engine constructor: attachBehaviorsRecursive (3D) / attach2DRecursive (2D)
    Engine->>Behaviors: initBehaviorsRecursive (3D) / init2DRecursive (2D): onInit on each object
    Engine->>Engine: Impl: create window/Vulkan
    Engine->>Behaviors: startBehaviorsRecursive (3D) / start2DRecursive (2D): onStart (before the first frame)
    loop Every frame (forward + reversed)
        Logic->>Behaviors: update(dt): 3D root first, then 2D root<br/>3D DFS: object->onUpdate → stepAnimator(object, AnimatorProp only) → children → object->onReversedUpdate<br/>2D DFS: object->onUpdate → children → object->onReversedUpdate
        Render->>Behaviors: render(), lock held: 3D root first, then 2D root<br/>DFS: object->onRender → children → object->onReversedRender
    end
    Engine->>Behaviors: Engine destructor: destroyBehaviorsRecursive (3D/2D) (onDestroy, engine still valid) → detach
    Note over State: EngineState destruction<br/>Generated class destructor: destroyBehaviors() (idempotent, no duplicate callbacks)
```

Key points:

- `initBehaviors/startBehaviors/destroyBehaviors` are idempotent; objects that
  were never started do not receive `onDestroy` when destroyed;
- `onInit` is called once per behavior: all behaviors are attached and the
  `engine()` reference is valid, but **the window/Vulkan Impl has not been
  created yet**; use it to load/replace meshes, inject clips into `mesh.clips`,
  and prepare data; do not call Engine methods that depend on the Impl, such as
  `window()/render()`;
- `onStart` runs after the window/Vulkan is created and before the first frame,
  with the hierarchy attached and `engine()` valid; input has not been polled
  yet;
- `onDestroy` runs inside the Engine destructor, with the engine still valid and
  the hierarchy intact;
- `destroyBehaviors()` in the generated destructor is only a safety net;
- if init/start throws during `Engine` construction, started behaviors are
  cleaned up before the impl is released; exceptions from `onDestroy` during
  destruction are caught and printed (destructors do not throw);
- the object tree (`EngineState` in generated code) must outlive the `Engine`
  (in the generated main, declare `EngineState` first and `Engine` second);
- the 3D animation step runs after each object's own `onUpdate` and before its
  children; 2D does not run skeletal animation.

### 3.1 Threading

- `Engine::update(dt)` (including the automatic timing of `update()`) locks
  `sceneMutex_` and runs the 3D and 2D `onUpdate` callbacks on the calling
  thread;
- `Engine::render()` runs `onRender` and collection under the lock, then
  releases the lock and records GPU commands;
- generated projects follow `src/test/main.cpp` by default: the logic thread
  calls `update(fixedDelta)` with a fixed 1/60 step, and the render thread calls
  `render()`;
- editor preview is single-threaded (`update` → ImGui → `render`) and does not
  instantiate scripts;
- modifying transforms/properties directly inside script callbacks is safe (the
  callbacks run inside `sceneMutex_`); **`Engine` currently exposes no public
  `updateScene`/locking interface**, so other threads must not modify the
  object tree directly; queue changes and apply them in `onUpdate`;
- `dt` is clamped by the engine to `[0, 0.1]`; the same applies to an explicit
  `update(dt)`.

## 4. API

```cpp
// 3D (the 2D counterpart differs only in types: BasicObject2D / MonoBehavior2D)
class MonoBehavior {
public:
    virtual ~MonoBehavior() = default;

    void setOwner(BasicObject* owner);
    BasicObject* owner() const;          // Base-class pointer

    void setEngine(Engine& engine);
    void clearEngine();
    Engine& engine() const;              // Reference; valid from onInit onward (the Impl may not exist yet during onInit)

    virtual void onInit() {}
    virtual void onStart() {}
    virtual void onUpdate(double deltaSeconds) { (void)deltaSeconds; }
    virtual void onReversedUpdate(double deltaSeconds) { (void)deltaSeconds; }
    virtual void onRender() {}
    virtual void onReversedRender() {}
    virtual void onDestroy() {}

private:
    BasicObject* owner_ = nullptr;
    Engine* engine_ = nullptr;
};
```

`engine()` is guaranteed to be bound during all seven stages:
`onInit/onStart/onUpdate/onReversedUpdate/onRender/onReversedRender/onDestroy`
(a pointer is stored internally to support detach; the accessor returns a
reference and asserts). During `onInit`, the Impl does not exist yet, so only
interfaces that do not depend on the window/Vulkan can be used.

`BasicObject`/`BasicObject2D` (implemented) additionally provide:

```cpp
template <class T> T* getBehavior();     // Query another behavior on the same object
void attachEngine(Engine&); void detachEngine();
void initBehaviors();                    // Calls onInit; idempotent
void startBehaviors(); void destroyBehaviors();
```

Generated classes use
`using BasicObject::onUpdate; using BasicObject::onReversedUpdate; using BasicObject::onRender; using BasicObject::onReversedRender;`
(2D: `using BasicObject2D::...`) to resolve ambiguity with behavior methods of
the same name. Do not `static_cast` a generated class directly to
`MonoBehavior*`/`MonoBehavior2D*` (with multiple behaviors there are multiple
base-class copies); `dynamic_cast` to the concrete script type instead.

### 4.1 Animation control (AnimatorProp)

Skeleton, skinning, and animation clips are engine data; scripts do not sample
animations. The generated class of an object with `props.animator` contains
`AnimatorProp`, so a script can control playback in `onUpdate`:

```cpp
if (auto* animator = dynamic_cast<AnimatorProp*>(owner())) {
    animator->clip = "Run";       // Empty string = rest pose
    animator->speed = 1.5f;       // Negative = reverse playback; 0 = no advance
    animator->loop = true;
    animator->autoplay = true;
}
```

Public interface (`<engine/objects/properties/AnimatorProp.hpp>`, implemented):

```cpp
class AnimatorProp {
public:
    // Writable control fields; generated code and scripts set these
    std::string clip;          // Empty = no clip, shows the bound pose; the first clip is not selected automatically
    float speed = 1.0f;
    bool loop = true;
    bool autoplay = true;

    // Runtime state, read-only
    double time() const;
    double duration() const;
    bool playing() const;
    bool finished() const;

    // Playback control: queues a pending command, applied by the next animation step
    void play(const std::string& clipName = std::string());
    void pause();
    void stop();
    void seek(double seconds);
};
```

- an empty `clip` → rest pose; a nonexistent `clip` → warn once and hold at
  rest, resuming after switching to a valid name;
- switching clips resets the time immediately with no cross-fade; `autoplay`
  decides whether to start playing only on the first bind and on clip switches;
- `play()` resumes from the paused current time; after a stop or reaching the
  end, playback restarts from the appropriate endpoint according to direction;
  `seek()` clamps to `[0, duration]` and does not change `playing`;
- when multiple control methods are called in one frame, a later
  `play/pause/stop` overwrites the earlier one, and `seek` is applied separately
  after them;
- timing: `Engine::update` runs
  `onUpdate → stepAnimator(object) → children → onReversedUpdate` for each 3D
  object; changes in `onUpdate` take effect in the same frame, changes in
  `onReversedUpdate/onRender` take effect on the next step, and changes in
  `onInit/onStart` or the constructor take effect on the first animation step;
- the animator binds lazily by `Mesh*` + `Mesh::revision`: after loading a
  model or modifying `mesh.clips` in `onInit`, the first animation step
  re-resolves the binding;
- if the object with `AnimatorProp` has no `MeshProp`, or the model has no
  skeleton/animation, the engine warns and skips/holds;
- skinning is rendered by the engine: the default shader provides a `skinVertex`
  variant (raster GPU skinning, OIT, ray-traced CPU skinning); the `.egm`
  skeleton/animation block is not implemented yet; see
  [Skeletal Animation System Design (Engine Side)](skeletal-animation-design.md)
  for the detailed engine design.

## 5. Generated code contract

```cpp
class Table final :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp),
    registerProperty(Spin)
{
public:
    using BasicObject::onUpdate;
    using BasicObject::onReversedUpdate;
    using BasicObject::onRender;
    using BasicObject::onReversedRender;

    Table();
    ~Table() override;
};

Table::Table() {
    Spin* spin = static_cast<Spin*>(this);
    spin->setOwner(this);
    registerBehavior(spin);
}

Table::~Table() {
    destroyBehaviors();
}
```

- registration order equals the object's `behavior` array order; array entries
  are project-relative script paths (for example `Scripts/Spin`), and the
  generated class includes the corresponding `.hpp` and inherits its class;
- the `using` declarations and destructor are generated only when scripts are
  attached;
- the generator does not emit `initBehaviors()/startBehaviors()`; the Engine
  calls `onInit/onStart`; the generated class itself does not override
  `onInit`;
- 2D is fully analogous: `BasicObject2D` + `registerProperty(...)` +
  `using BasicObject2D::onUpdate/onReversedUpdate/onRender/onReversedRender`.

## 6. Script files and rules

### 6.1 Directories

| Phase | Location |
| --- | --- |
| Repository root `scripts/` | Python tools (`generate_table_scene.py`); not part of the C++ include path |
| Pre-editor (current) | `src/test/scripts/`; the `engineg_samples` target adds this directory to the include path and its `.cpp` files to the source list |
| Editor phase | `<Project>/Scripts/` (fixed; a project-root directory alongside `Objects/`, `Generated/`, and `Assets/`; compile-time source, not copied into runtime assets) |

Generated code writes `#include "<path>.hpp"` using the object's `behavior` path
(for example `#include "Scripts/CameraOrbit.hpp"`), with the project root as
the include root.

### 6.2 Rules

| Rule | Reason |
| --- | --- |
| Class name = file stem | Scripts can be discovered by scanning or from a behavior path; the object's `behavior` array stores paths, not class names |
| Behaviors are attached via `behavior: ["Scripts/<Name>"]` | Paths are explicit and subdirectories under `Scripts/` are supported; the class name still comes from the file stem |
| Inherit `public MonoBehavior` directly (or `MonoBehavior2D`, **non-virtual**) | One base-class copy per behavior; the generator distinguishes 3D from 2D by the base class |
| Must not be `final` | The generated class inherits from it |
| Global namespace | Generated code writes `registerProperty(<Name>)` |
| Default constructor | The generated class can only call `registerProperty(Name)` |
| Must not inherit from another script | It would change the number of copies and their lifetimes |
| 3D scripts can be attached only to 3D objects; 2D scripts only to 2D objects | The owner/engine types differ |
| `onInit` is for preparation such as loading models or injecting clips; do not call Engine interfaces that depend on the window/Vulkan | `onInit` runs before the Impl is created; the animator rebinds by mesh revision at the first animation step |
| Class/file names must not collide with engine types, 3D/2D object classes, or other scripts | Global namespace |
| No case-only duplicates on Windows | Filesystem collision |

3D/2D script examples:

```cpp
// src/test/scripts/CameraOrbit.hpp
class CameraOrbit : public MonoBehavior {
public:
    CameraOrbit() = default;
    void onStart() override;
    void onUpdate(double deltaSeconds) override;
private:
    double orbitRadius_ = 0.0;
    double orbitHeight_ = 0.0;
    double orbitAngle_ = 0.0;
};
```

```cpp
// 2D script template (editor: "New 2D Script")
#include <engine/objects/MonoBehavior2D.hpp>

class UiHover : public MonoBehavior2D {
public:
    UiHover() = default;
    void onUpdate(double deltaSeconds) override;
};
```

## 7. Validation

| Case | Handling |
| --- | --- |
| File/class name mismatch, namespace, `final`, virtual inheritance, inheriting another script | Reject (where parseable); otherwise a compile-time error |
| A 3D object with a 2D script, or vice versa | Reject |
| Duplicate attachments, case-only name collisions, collisions with reserved names or object classes | Reject |
| A script file that does not exist but is attached | Reject |
| A script without a `.cpp` | Warning (linking may fail) |

## 8. Non-goals / known limitations

- No hot reload; no adding or removing behaviors at runtime;
- script fields do not appear in the Inspector (no reflection/metadata);
- no coroutines, timers, or event system; accumulate `dt` yourself;
- scripts and generated classes share global C++ symbols; a project cannot have
  two classes with the same name;
- editor preview does not run scripts; behaviors take effect only after you
  build and click Start;
- there are no 2D script examples yet; the implementation is fully analogous to
  3D, and the first 2D script can be added during the editor phase.

## 9. Tests

| Case | Assertion |
| --- | --- |
| 3D/2D single-behavior lifecycle | `onInit` once (before window/Vulkan), `onStart` before the first frame, `onUpdate/onRender` every frame, `onDestroy` when the Engine is destroyed |
| Multiple behavior ordering | Registration order; `owner()`/`engine()` correct; `onInit` called after all behaviors are attached |
| Animation control | Changes to `AnimatorProp.clip`/playback control from a script in `onUpdate` take effect in the same frame's animation step; an empty clip is the rest pose |
| Reversed callbacks | `onReversedUpdate/onReversedRender` run after children; 3D and 2D traverse separately |
| No behaviors | Empty implementation; no effect on compilation or performance |
| `getBehavior<T>()` | Hits on the same object; returns null on another object |
| Input | `isKeyPressed` is true for one frame only; `mouseDelta/scroll` are cleared each frame (see `ToggleRendererBehavior` toggling ray tracing with Enter) |
| dt | 0 on the first frame; maximum 0.1 |
| Exceptions | update propagates to main; onDestroy during destruction is caught |

## 10. Open questions

1. Should script fields be editable in the Inspector (this requires
   reflection/metadata)?
2. Is a unified 2D/3D base class or common interface needed (they are
   deliberately kept separate for now to avoid type confusion)?
3. Should the runtime be selectable per project as single-threaded or
   two-threaded (this affects the script threading contract)?
