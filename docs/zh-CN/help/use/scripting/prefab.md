# 预制体与 dynamic_children

> 语言：简体中文 · [English (United States)](../../../../en-US/help/use/scripting/prefab.md)
> 更新：2026-12-30
> 所属手册：[编辑器用户手册](../editor-manual.md)
> 相关文档：[脚本编写指南](scripting.md) · [脚本面板](scripts-panel.md)

在 EngineG 中，预制体是可重复实例化的 C++ 物体类。3D 预制体继承 `BasicObject`，2D 预制体继承 `BasicObject2D`，并通过 `registerProperty(...)` 组合属性组件；需要自身行为时，也可以像生成的物体类一样混入 `MonoBehavior`/`MonoBehavior2D`。

脚本创建预制体实例后，把实例指针加入父物体的 `dynamic_children`。引擎会把 `dynamic_children` 纳入行为生命周期、更新、渲染和销毁遍历，并像处理项目生成的 `const_children` 一样处理它们。动态子物体不会显示在编辑器的对象面板中，也不会写入 `Objects/` 或保存到项目数据。

- 使用 `dynamic_children` 挂接运行时预制体；`const_children` 由生成代码根据项目物体的父子关系装配，不要修改。
- 3D 动态子物体继承父物体的世界变换；2D 动态子物体使用自身相对于画布的归一化坐标。
- 引擎只借用 `dynamic_children` 中的指针，不创建、也不销毁这些对象。所有权由脚本或其它拥有者负责。
- 编辑器为 `Objects/` 中物体生成的 `Generated/Classes/<Class>.hpp` 类也可以直接实例化并加入 `dynamic_children`；但生成类不会自动装配原物体在编辑器中的子物体关系和管线绑定。

## 示例：子弹预制体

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

## 创建时机与生命周期

预制体可以带有自己的 `MonoBehavior`。这种情况下，创建后必须补齐引擎绑定和生命周期：

| 创建位置 | 挂接步骤 |
| --- | --- |
| `onInit`，加入当前对象的 `dynamic_children` | 加入后调用 `attachEngine(engine())`。引擎当前初始化遍历会调用它的 `initBehaviors()`，随后的启动遍历会调用 `startBehaviors()`；不要在这个阶段提前手动调用 `startBehaviors()`。 |
| `onStart` 或之后的回调 | 加入后依次调用 `attachEngine(engine())`、`initBehaviors()`、`startBehaviors()`。 |
| 预制体只包含属性、没有行为 | 无需调用上述行为生命周期入口；只需加入 `dynamic_children`。 |

在 `onStart` 或之后创建带网格/纹理的预制体时，应在一批实例加入后调用 `engine().reloadSceneAssets()`。在 `onInit` 中加入当前对象的 `dynamic_children` 时，引擎随后的资源初始化会包含这些实例，不需要单独调用。

## 预制体自带行为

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

这类预制体必须按[创建时机与生命周期](#创建时机与生命周期)补齐行为生命周期。在 `onStart` 或之后的回调中挂接时，需要显式调用 `attachEngine`、`initBehaviors` 和 `startBehaviors`；在 `onInit` 中加入当前对象的 `dynamic_children` 时，只需调用 `attachEngine`，其余阶段由引擎的遍历完成。缺少对应的挂接调用时，行为虽然对象存在，却不会获得有效的 `engine()` 引用，也不会收到应有的生命周期回调。

## 所有权与删除

- `dynamic_children` 只借用指针。示例用 `std::unique_ptr` 持有预制体；持有者必须在引擎不再遍历这些物体之后再销毁它们。
- 正常停止运行时，引擎会先对动态子物体执行行为销毁和分离，然后运行时状态及脚本成员才会析构，因此示例不需要手动删除预制体。
- 如果要在运行期间移除预制体，先从 `dynamic_children` 中移除指针，再按其行为状态调用 `destroyBehaviors()` 和 `detachEngine()`，然后释放对象；带动态子树的预制体还需要先处理其子树。不要直接删除仍留在 `dynamic_children` 中的对象。
- 运行时增删应在行为回调中完成；不要从其他线程修改 `dynamic_children`。

## 2D 预制体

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

## 限制与注意事项

- 动态子物体不写入项目数据，重新启动运行时后会由脚本重建。
- 预制体的对象类不会自动出现在编辑器中，也不能像生成物体那样直接附加行为脚本列表；请使用 `registerProperty(...)` 组合属性或行为。
- 运行期新实例不会自动加入生成的项目管线映射图。动态预制体适合网格、光源等场景内容；相机、画布与管线节点应继续由项目物体管理。
- `reloadSceneAssets()` 会重建场景资源缓存并清空动画运行时状态。只在新增或修改网格/纹理等资源后调用，并尽量批量处理。

## 相关文档

- [脚本编写指南](scripting.md)
- [脚本面板](scripts-panel.md)
- [鼠标与键盘输入](input.md)
- [脚本设计](../../../design/details/script.md)
- [属性与物品](../../../design/details/properties.md)
- [MonoBehavior 代码文档](../../develop/src/engine/objects/MonoBehavior.md)
- [BasicObject 代码文档](../../develop/src/engine/objects/BasicObject.md)
