# EngineG 脚本编写指南

> 语言：简体中文 · [English (United States)](../../../../en-US/help/use/scripting/scripting.md)
> 更新：2026-12-25
> 适用于 EngineG 当前开发构建版本。
> 相关文档：[编辑器用户手册](../editor-manual.md) · [脚本设计](../../../design/details/script.md) · [属性与物品](../../../design/details/properties.md)

## 概述

脚本是放在 `Scripts/` 下的 C++ 行为类。项目构建或点击**开始**后，运行时会把物体 `behavior` 列表中的脚本混入生成的对象类，并调用其生命周期回调。脚本只在生成的运行时中执行；编辑器场景、2D 布局和停止状态的游戏预览不执行脚本。

本指南介绍行为脚本的编写和属性访问。通过 `dynamic_children` 挂接运行时预制体见[预制体与 dynamic_children](prefab.md)；鼠标和键盘输入见[鼠标与键盘输入](input.md)。在“脚本”面板中创建、附加和删除脚本的界面操作见[脚本面板](scripts-panel.md)。

## 脚本文件与类

- 每个行为脚本由一对同名词干的文件组成：`Scripts/<Name>.hpp` 和 `Scripts/<Name>.cpp`。类名必须等于文件名词干，例如 `Scripts/Tilt.hpp` 定义 `Tilt`。脚本可以位于 `Scripts/` 的子目录中。
- 3D 脚本直接继承 `public MonoBehavior`，2D 脚本直接继承 `public MonoBehavior2D`。应使用非虚继承，不要声明 `final`，也不要从另一个脚本类派生。
- 脚本类定义在全局命名空间，并且能够默认构造。类名和文件名在项目内必须唯一，不能与引擎类型、生成的物体类或其他脚本重名。
- 3D 脚本只能附加到 3D 物体，2D 脚本只能附加到 2D 物体。挂载的脚本必须同时存在 `.hpp` 与 `.cpp`。
- 脚本可以用普通 C++ 成员保存运行期状态。脚本字段不会显示在检视器中；修改脚本后需要重新构建或开始，当前没有运行期热重载。
- 生成器按物体 `behavior` 数组的顺序混入脚本。脚本类和生成的物体类共享全局命名空间。

## MonoBehavior 生命周期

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
- 普通脚本的生命周期由引擎管理，不要在脚本中手动调用 `initBehaviors()` 或 `startBehaviors()`。这些入口仅用于手动挂接动态预制体，详见[预制体与 dynamic_children](prefab.md)。

## 访问属性和行为

- `owner()` 返回拥有该行为的物体：3D 为 `BasicObject*`，2D 为 `BasicObject2D*`。
- 3D 物体始终具有 `owner()->transform`，字段为 `translate`、`rotate`（四元数 `[x,y,z,w]`）和 `scale`；2D 物体始终具有 `owner()->transform2D`，字段为 `position`、`width` 和 `height`。
- 可选属性组件通过 `dynamic_cast` 访问，并且必须先判断是否为空。组件与字段参考见[属性与物品](../../../design/details/properties.md)。C++ 成员名有时与 JSON 字段名不同，例如 `Mesh::sourcePath` 对应 JSON 的 `source`，`Camera::nearPlane` 对应 `near`。
- `engine()` 提供运行时服务。例如输入可分别用 `isKeyDown(Engine::Key::W)`、`isKeyPressed(Engine::Key::Space)`、`isMouseButtonDown(...)`、`isMouseButtonPressed(...)` 和 `mouseState()` 查询；支持的完整键名、鼠标按键和示例见[鼠标与键盘输入](input.md)。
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

## 限制与注意事项

- 脚本只在生成运行时中执行；场景视图、2D 布局和停止状态的游戏预览不会运行脚本。动态子物体不写入项目数据，重新启动运行时后会由脚本重建。
- 为兼容独立运行，不要在 `onInit` 中依赖窗口或 Vulkan 接口；需要这些功能时放到 `onStart` 及之后的回调。
- 脚本没有检视器反射，也没有运行期热重载。修改脚本后要重新构建并开始项目。
- 不要对带有多个行为的生成物体使用 `static_cast<MonoBehavior*>` 或 `static_cast<MonoBehavior2D*>`；使用具体脚本类型的 `dynamic_cast` 或 `getBehavior<T>()`。

## 相关文档

- [编辑器用户手册](../editor-manual.md)
- [脚本面板](scripts-panel.md)
- [预制体与 dynamic_children](prefab.md)
- [鼠标与键盘输入](input.md)
- [脚本设计](../../../design/details/script.md)
- [属性与物品](../../../design/details/properties.md)
- [MonoBehavior 代码文档](../../develop/src/engine/objects/MonoBehavior.md)
- [BasicObject 代码文档](../../develop/src/engine/objects/BasicObject.md)
- [Engine 代码文档](../../develop/src/engine/Engine.md)
