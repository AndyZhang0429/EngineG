# EngineG 脚本编写指南

> 语言：简体中文 · [English (United States)](../../../../en-US/help/use/scripting/scripting.md)
> 更新：2026-12-25
> 适用于 EngineG 当前开发构建版本。
> 相关文档：[编辑器用户手册](../editor-manual.md) · [脚本设计](../../../design/details/script.md) · [属性与物品](../../../design/details/properties.md)

## 概述

脚本是放在 `Scripts/` 下的 C++ 行为类。项目构建或点击**开始**后，运行时会把物体 `behavior` 列表中的脚本混入生成的对象类，并调用其生命周期回调。脚本只在生成的运行时中执行；编辑器场景、2D 布局和停止状态的游戏预览不执行脚本。

本指南介绍行为脚本的编写、属性访问，以及如何通过 `dynamic_children` 挂接运行时预制体。在“脚本”面板中创建、附加和删除脚本的界面操作见[脚本面板](scripts-panel.md)。

## 1. 脚本文件与类

- 每个行为脚本由一对同名词干的文件组成：`Scripts/<Name>.hpp` 和 `Scripts/<Name>.cpp`。类名必须等于文件名词干，例如 `Scripts/Tilt.hpp` 定义 `Tilt`。脚本可以位于 `Scripts/` 的子目录中。
- 3D 脚本直接继承 `public MonoBehavior`，2D 脚本直接继承 `public MonoBehavior2D`。应使用非虚继承，不要声明 `final`，也不要从另一个脚本类派生。
- 脚本类定义在全局命名空间，并且能够默认构造。类名和文件名在项目内必须唯一，不能与引擎类型、生成的物体类或其他脚本重名。
- 3D 脚本只能附加到 3D 物体，2D 脚本只能附加到 2D 物体。挂载的脚本必须同时存在 `.hpp` 与 `.cpp`。
- 脚本可以用普通 C++ 成员保存运行期状态。脚本字段不会显示在检视器中；修改脚本后需要重新构建或开始，当前没有运行期热重载。
- 生成器按物体 `behavior` 数组的顺序混入脚本。脚本类和生成的物体类共享全局命名空间。

## 2. MonoBehavior 生命周期

`MonoBehavior`（3D）与 `MonoBehavior2D`（2D）的回调签名相同，只有 `owner()` 的返回类型不同。重写需要的虚函数即可；未重写的回调保持空实现。

| 回调 | 调用时机 | 用途与注意事项 |
| --- | --- | --- |
| `onInit()` | 每个行为一次，先于 `onStart`；此时所有行为都已获得引擎引用 | 准备运行期数据，例如加载或替换模型、注入动画片段。仅保证 `owner()` 和 `engine()` 可用；不要依赖窗口或 Vulkan 是否已经创建。 |
| `onStart()` | 每个行为一次，在窗口/Vulkan 初始化后、首帧之前 | 开始运行逻辑；此时窗口相关接口和输入查询可用。 |
| `onUpdate(double deltaSeconds)` | 每个逻辑步先序调用，先于子物体 | 主要游戏逻辑；可在回调中修改 Transform 和属性。 |
| `onReversedUpdate(double deltaSeconds)` | 每个逻辑步后序调用，在所有后代之后 | 需要等待子物体完成更新后执行的逻辑。 |
| `onRender()` | 每次渲染先序调用，先于子物体 | 渲染相关工作；不要在渲染回调中推进模拟逻辑。 |
| `onReversedRender()` | 每次渲染后序调用，在所有后代之后 | 依赖后代渲染结果的收尾操作。 |
| `onDestroy()` | 引擎停止/销毁时每个行为一次；此时 `engine()` 仍有效，层级尚未拆卸 | 清理外部资源或取消注册；不要抛出异常。 |

- 3D 与 2D 的先序/后序结构相同：父行为的 `onUpdate` → 子物体更新 → 父行为的 `onReversedUpdate`；渲染回调也按相同结构执行。2D 没有骨骼动画步。
- 同一个物体挂有多个行为时，回调按行为列表顺序调用。要访问具体行为，使用具体脚本类型；生成物体类可能有多个行为基类副本，不要用 `static_cast<MonoBehavior*>` 或 `static_cast<MonoBehavior2D*>` 代替具体类型。
- `deltaSeconds` 会被限制在 `[0, 0.1]` 内。玩家输入查询可在 `onStart` 及之后的回调中使用。
- 回调执行期间引擎持有场景锁。可以在回调中安全修改 Transform 和属性，但不要从其他线程直接修改物体树。
- 普通脚本的生命周期由引擎管理，不要在脚本中手动调用 `initBehaviors()` 或 `startBehaviors()`。这些入口仅用于手动挂接动态预制体，详见第 4 节。

## 3. 访问属性和行为

- `owner()` 返回拥有该行为的物体：3D 为 `BasicObject*`，2D 为 `BasicObject2D*`。
- 3D 物体始终具有 `owner()->transform`，字段为 `translate`、`rotate`（四元数 `[x,y,z,w]`）和 `scale`；2D 物体始终具有 `owner()->transform2D`，字段为 `position`、`width` 和 `height`。
- 可选属性组件通过 `dynamic_cast` 访问，并且必须先判断是否为空。组件与字段参考见[属性与物品](../../../design/details/properties.md)。C++ 成员名有时与 JSON 字段名不同，例如 `Mesh::sourcePath` 对应 JSON 的 `source`，`Camera::nearPlane` 对应 `near`。
- `engine()` 提供运行时服务。例如输入可分别用 `isKeyDown(Engine::Key::W)`、`isKeyPressed(Engine::Key::Space)`、`isMouseButtonDown(...)`、`isMouseButtonPressed(...)` 和 `mouseState()` 查询。
- 要访问同一物体上的其他行为，可使用 `owner()->getBehavior<OtherBehavior>()`，或在已知具体类型时使用 `dynamic_cast<OtherBehavior*>(owner())`。

### 示例：Tilt 行为

`Scripts/Tilt.hpp`：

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

`Scripts/Tilt.cpp`：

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

3D `BasicObject` 内置 `TransformProp`，因此可以直接访问 `owner()->transform`。`MeshProp` 等可选组件需要类型转换并判空。2D 脚本使用 `MonoBehavior2D` 和 `BasicObject2D`，访问 `owner()->transform2D` 与 `Rect2DProp`/`CanvasProp`。

## 4. 预制体与 dynamic_children

在 EngineG 中，预制体是可重复实例化的 C++ 物体类。3D 预制体继承 `BasicObject`，2D 预制体继承 `BasicObject2D`，并通过 `registerProperty(...)` 组合属性组件；需要自身行为时，也可以像生成的物体类一样混入 `MonoBehavior`/`MonoBehavior2D`。

脚本创建预制体实例后，把实例指针加入父物体的 `dynamic_children`。引擎会把 `dynamic_children` 纳入行为生命周期、更新、渲染和销毁遍历，并像处理项目生成的 `const_children` 一样处理它们。动态子物体不会显示在编辑器的对象面板中，也不会写入 `Objects/` 或保存到项目数据。

- 使用 `dynamic_children` 挂接运行时预制体；`const_children` 由生成代码根据项目物体的父子关系装配，不要修改。
- 3D 动态子物体继承父物体的世界变换；2D 动态子物体使用自身相对于画布的归一化坐标。
- 引擎只借用 `dynamic_children` 中的指针，不创建、也不销毁这些对象。所有权由脚本或其它拥有者负责。
- 编辑器为 `Objects/` 中物体生成的 `Generated/Classes/<Class>.hpp` 类也可以直接实例化并加入 `dynamic_children`；但生成类不会自动装配原物体在编辑器中的子物体关系和管线绑定。

### 4.1 示例：子弹预制体

下面的 `Bullet` 类定义在 `Spawner.cpp` 中。项目构建会编译 `Scripts/` 下的 `.cpp`，不需要为它创建 `Objects/` 条目。`bullet.obj` 应替换为 `Assets/Models/` 下实际存在的模型。

`Scripts/Spawner.hpp`：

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

`Scripts/Spawner.cpp`：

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

`Bullet` 通过继承 `MeshProp` 和 `ShaderProp` 获得网格与着色器组件；`Spawner` 是挂载在场景物体上的 `MonoBehavior`。`ownedPrefabs_` 持有预制体实例，`owner()->dynamic_children` 只借用指针。这里的 `Bullet` 没有自己的行为，因此不需要在创建后手动调用行为生命周期入口；它仍会被引擎渲染，父脚本也可以在 `onUpdate` 中通过 `ownedPrefabs_` 更新它们的位置或属性。

`engine().reloadSceneAssets()` 让运行时在新网格和纹理加入后重建场景资源缓存。它也会清空动画运行时状态，因此应在一次批量创建后调用，不要每帧调用。

### 4.2 创建时机与生命周期

预制体可以带有自己的 `MonoBehavior`。这种情况下，创建后必须补齐引擎绑定和生命周期：

| 创建位置 | 挂接步骤 |
| --- | --- |
| `onInit`，加入当前对象的 `dynamic_children` | 加入后调用 `attachEngine(engine())`。引擎当前初始化遍历会调用它的 `initBehaviors()`，随后的启动遍历会调用 `startBehaviors()`；不要在这个阶段提前手动调用 `startBehaviors()`。 |
| `onStart` 或之后的回调 | 加入后依次调用 `attachEngine(engine())`、`initBehaviors()`、`startBehaviors()`。 |
| 预制体只包含属性、没有行为 | 无需调用上述行为生命周期入口；只需加入 `dynamic_children`。 |

在 `onStart` 或之后创建带网格/纹理的预制体时，应在一批实例加入后调用 `engine().reloadSceneAssets()`。在 `onInit` 中加入当前对象的 `dynamic_children` 时，引擎随后的资源初始化会包含这些实例，不需要单独调用。

### 4.3 预制体自带行为

要给预制体附加行为，可像生成的物体类那样，把行为脚本类通过 `registerProperty(...)` 混入预制体类，并在构造函数中设置 owner 和注册行为。`BulletSpin` 必须是一个 `MonoBehavior` 派生类：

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

这类预制体必须按 4.2 的时机补齐行为生命周期。在 `onStart` 或之后的回调中挂接时，需要显式调用 `attachEngine`、`initBehaviors` 和 `startBehaviors`；在 `onInit` 中加入当前对象的 `dynamic_children` 时，只需调用 `attachEngine`，其余阶段由引擎的遍历完成。缺少对应的挂接调用时，行为虽然对象存在，却不会获得有效的 `engine()` 引用，也不会收到应有的生命周期回调。

### 4.4 所有权与删除

- `dynamic_children` 只借用指针。示例用 `std::unique_ptr` 持有预制体；持有者必须在引擎不再遍历这些物体之后再销毁它们。
- 正常停止运行时，引擎会先对动态子物体执行行为销毁和分离，然后运行时状态及脚本成员才会析构，因此示例不需要手动删除预制体。
- 如果要在运行期间移除预制体，先从 `dynamic_children` 中移除指针，再按其行为状态调用 `destroyBehaviors()` 和 `detachEngine()`，然后释放对象；带动态子树的预制体还需要先处理其子树。不要直接删除仍留在 `dynamic_children` 中的对象。
- 运行时增删应在行为回调中完成；不要从其他线程修改 `dynamic_children`。

### 4.5 2D 预制体

2D 预制体继承 `BasicObject2D`，通过 `registerProperty(Rect2DProp)` 获得矩形属性，并由 `MonoBehavior2D` 挂接。示例：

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

- 2D 父物体的 `dynamic_children` 类型是 `std::vector<BasicObject2D*>`，不要把 3D 预制体加进去，反之亦然。
- 2D 子物体使用自身相对于画布的归一化坐标；父物体的 `transform2D` 不会叠加到它上面。
- `CanvasProp` 需要有效的 `GraphicPipe*` 绑定。运行期新建的画布不会自动进入生成器创建的项目管线图，因此相机和画布节点应继续使用编辑器中的项目物体。

## 5. 限制与注意事项

- 脚本只在生成运行时中执行；场景视图、2D 布局和停止状态的游戏预览不会运行脚本。动态子物体不写入项目数据，重新启动运行时后会由脚本重建。
- 预制体的对象类不会自动出现在编辑器中，也不能像生成物体那样直接附加行为脚本列表；请使用 `registerProperty(...)` 组合属性或行为。
- 运行期新实例不会自动加入生成的项目管线映射图。动态预制体适合网格、光源等场景内容；相机、画布与管线节点应继续由项目物体管理。
- 为兼容独立运行，不要在 `onInit` 中依赖窗口或 Vulkan 接口；需要这些功能时放到 `onStart` 及之后的回调。
- `reloadSceneAssets()` 会重建场景资源缓存并清空动画运行时状态。只在新增或修改网格/纹理等资源后调用，并尽量批量处理。
- 脚本没有检视器反射，也没有运行期热重载。修改脚本后要重新构建并开始项目。
- 不要对带有多个行为的生成物体使用 `static_cast<MonoBehavior*>` 或 `static_cast<MonoBehavior2D*>`；使用具体脚本类型的 `dynamic_cast` 或 `getBehavior<T>()`。

## 相关文档

- [编辑器用户手册](../editor-manual.md)
- [脚本设计](../../../design/details/script.md)
- [属性与物品](../../../design/details/properties.md)
- [MonoBehavior 代码文档](../../develop/src/engine/objects/MonoBehavior.md)
- [BasicObject 代码文档](../../develop/src/engine/objects/BasicObject.md)
- [Engine 代码文档](../../develop/src/engine/Engine.md)
