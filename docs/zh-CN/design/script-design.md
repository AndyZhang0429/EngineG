# EngineG 脚本设计

> 语言：简体中文 · [English (United States)](../../en-US/design/script-design.md)
> 状态：v3（2026-12-22 更新）。取代 v2。
> 相关文档：[编辑器设计](editor-design.md) · [代码生成规范](codegen-spec.md) · [项目结构设计](project-structure.md) · [骨骼动画系统设计（引擎侧）](skeletal-animation-design.md)
> 范围：本文是脚本系统的唯一真源。3D 与 2D 各有一套对偶类型，生命周期与挂载规则相同；项目没有 scene 概念；引擎动画通过 `AnimatorProp` 控制，行为新增 `onInit`。

## 1. 现状（已实现）

| 能力 | 实现 | 状态 |
| --- | --- | --- |
| 3D 行为基类 `MonoBehavior`（`owner()`、`engine()`、`onInit` 及六个钩子，含后序） | `objects/MonoBehavior.hpp` | 已有 |
| 3D 物体 `BasicObject` 的行为聚合、`onUpdate/onReversedUpdate/onRender/onReversedRender`、`attach/init/start/destroy` | `objects/BasicObject.hpp/.cpp` | 已有 |
| 2D 行为基类 `MonoBehavior2D` | `objects/MonoBehavior2D.hpp` | 已有 |
| 2D 物体 `BasicObject2D` 的行为聚合（含后序回调） | `objects/BasicObject2D.hpp/.cpp` | 已有 |
| Engine 构造/析构中的 attach/init/start、destroy/detach（`onInit` 在窗口/Vulkan 创建前） | `Engine.cpp` | 已有（3D 与 2D 两个根） |
| `Engine::update()` / `update(delta)` 驱动先序与后序 `update`；`render()` 驱动先序与后序 `render` | `Engine.cpp` | 已有 |
| 编辑器前脚本目录 `src/test/scripts/` | `CameraOrbit`、`ToggleRendererBehavior`、`LogicFpsBehavior`、`RenderTimeBehavior`、`ArmSwingBehavior`（演示 `onInit` 动画） | 已有 |
| 编辑器、代码生成器、脚本反射 | `src/editor` 仍为空 | 待做 |

## 2. 类型对照

| | 3D | 2D |
| --- | --- | --- |
| 物体基类 | `BasicObject`（`TransformProp`） | `BasicObject2D`（`Transform2DProp`） |
| 行为基类 | `MonoBehavior` | `MonoBehavior2D` |
| `owner()` | `BasicObject*` | `BasicObject2D*` |
| `engine()` | `Engine&` | `Engine&` |
| 属性组合宏 | `registerProperty(X)` | 同 |
| 物体树根 | `BasicObject`（由根类继承） | `Root2D`（由根类继承） |
| 典型属性 | `MeshProp`/`ShaderProp`/`CameraProp`/`LightProp`/`GraphicPipeInputProp` | `Rect2DProp`/`CanvasProp` |
| 脚本基类约束 | 直接继承 `MonoBehavior`（非虚） | 直接继承 `MonoBehavior2D`（非虚） |

3D/2D 的钩子签名一致，但 owner 类型不同；生成类按物体所在的树选择行为基类。钩子包括 `onInit`（一次，在所有行为挂到 Engine 后、`onStart` 之前）、`onStart/onUpdate/onRender/onDestroy`，以及**后序**回调 `onReversedUpdate(double)` / `onReversedRender()`：父物体的前置回调先于子物体执行，后序回调在整棵子树之后执行。`ArmSwingBehavior` 演示在 `onInit` 中加载/添加模型动画 clip 并交给 `AnimatorProp`。

## 3. 生命周期

由 Engine 拥有 start/stop，生成类只负责注册：

```mermaid
sequenceDiagram
    participant State as EngineState（生成类）
    participant Engine as Engine
    participant Behaviors as 3D/2D 行为
    participant Logic as 逻辑线程
    participant Render as 渲染线程

    Note over State: EngineState 构造<br/>每个物体：构造 → setOwner(this) → registerBehavior(...)（不调用 onInit/onStart）<br/>EngineState 构造函数体：挂 const_children、绑定 pipes
    Engine->>Behaviors: Engine 构造：attachBehaviorsRecursive（3D）/ attach2DRecursive（2D）
    Engine->>Behaviors: initBehaviorsRecursive（3D）/ init2DRecursive（2D）：每个物体 onInit
    Engine->>Engine: Impl：创建窗口/Vulkan
    Engine->>Behaviors: startBehaviorsRecursive（3D）/ start2DRecursive（2D）：onStart（首帧前）
    loop 每帧（先序 + 后序）
        Logic->>Behaviors: update(dt)：先 3D 根，再 2D 根<br/>3D DFS：object->onUpdate → stepAnimator(object，仅 AnimatorProp) → 子物体 → object->onReversedUpdate<br/>2D DFS：object->onUpdate → 子物体 → object->onReversedUpdate
        Render->>Behaviors: render() 持锁：先 3D 根，再 2D 根<br/>DFS：object->onRender → 子物体 → object->onReversedRender
    end
    Engine->>Behaviors: Engine 析构：destroyBehaviorsRecursive（3D/2D）（onDestroy，engine 仍有效）→ detach
    Note over State: EngineState 析构<br/>生成类析构函数 destroyBehaviors()（幂等，不重复回调）
```

要点：

- `initBehaviors/startBehaviors/destroyBehaviors` 幂等；未 start 过的物体析构时不回调 `onDestroy`；
- `onInit` 每个行为调用一次：所有行为均已 attach、`engine()` 引用有效，但**窗口/Vulkan Impl 尚未创建**；适合加载/替换网格、向 `mesh.clips` 注入 clip、准备数据；不要调用 `window()/render()` 等依赖 Impl 的 Engine 方法；
- `onStart` 在窗口/Vulkan 创建后、首帧前执行，此时层级已挂接、`engine()` 有效，输入尚未轮询；
- `onDestroy` 在 Engine 析构内执行，此时 engine 仍有效、层级完整；
- 生成类析构中的 `destroyBehaviors()` 只是兜底；
- `Engine` 构造中 init/start 抛出异常时，先清理已启动的行为再释放 impl；析构中的 `onDestroy` 异常会被捕获并打印（析构不抛出）；
- 物体树（生成代码中的 `EngineState`）必须比 `Engine` 活得久（生成的 main 中 `EngineState` 先声明、`Engine` 后声明）；
- 3D 动画步在每个物体自己的 `onUpdate` 之后、子物体之前执行；2D 不做骨骼动画。

### 3.1 线程

- `Engine::update(dt)`（包括 `update()` 的自动计时）锁定 `sceneMutex_`，在调用线程执行 3D 与 2D 的 `onUpdate`；
- `Engine::render()` 在锁内执行 `onRender` 与收集，随后释放锁并记录 GPU 命令；
- 生成项目默认沿用 `src/test/main.cpp`：逻辑线程以固定 1/60 步长调用 `update(fixedDelta)`，渲染线程调用 `render()`；
- 编辑器预览为单线程（`update` → ImGui → `render`），且不实例化脚本；
- 在脚本回调内直接修改 Transform/属性是安全的（回调处于 `sceneMutex_` 内）；**`Engine` 当前没有公开的 `updateScene`/加锁接口**，其他线程不要直接修改物体树，应把改动排入队列，到 `onUpdate` 中再应用；
- `dt` 被引擎钳制在 `[0, 0.1]`；显式传入的 `update(dt)` 同样如此。

## 4. API

```cpp
// 3D（2D 对偶仅类型不同：BasicObject2D / MonoBehavior2D）
class MonoBehavior {
public:
    virtual ~MonoBehavior() = default;

    void setOwner(BasicObject* owner);
    BasicObject* owner() const;          // 基类指针

    void setEngine(Engine& engine);
    void clearEngine();
    Engine& engine() const;              // 引用；onInit 起有效（onInit 时 Impl 可能尚未创建）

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

`engine()` 在 `onInit/onStart/onUpdate/onReversedUpdate/onRender/onReversedRender/onDestroy` 七个阶段都保证已绑定（内部以指针存储以支持 detach，访问器返回引用并 assert）。`onInit` 阶段 Impl 尚未创建，只能使用不依赖窗口/Vulkan 的接口。

`BasicObject`/`BasicObject2D`（已实现）额外提供：

```cpp
template <class T> T* getBehavior();     // 同物体脚本互查
void attachEngine(Engine&); void detachEngine();
void initBehaviors();                    // 调 onInit，幂等
void startBehaviors(); void destroyBehaviors();
```

生成类使用 `using BasicObject::onUpdate; using BasicObject::onReversedUpdate; using BasicObject::onRender; using BasicObject::onReversedRender;`（2D：`using BasicObject2D::...`）消除与行为方法同名的二义性。不要对生成类直接 `static_cast<MonoBehavior*>`/`static_cast<MonoBehavior2D*>`（存在多个行为时会有多个基类副本）；应按具体脚本类型使用 `dynamic_cast`。

### 4.1 动画控制（AnimatorProp）

骨骼/蒙皮/动画 clip 是引擎数据；脚本不负责采样动画。带 `props.animator` 的物体，其生成类会包含 `AnimatorProp`，脚本可以在 `onUpdate` 中控制播放：

```cpp
if (auto* animator = dynamic_cast<AnimatorProp*>(owner())) {
    animator->clip = "Run";       // 空字符串 = 静止姿态
    animator->speed = 1.5f;       // 负值倒放；0 不推进
    animator->loop = true;
    animator->autoplay = true;
}
```

公共接口（`<engine/objects/properties/AnimatorProp.hpp>`，已实现）：

```cpp
class AnimatorProp {
public:
    // 可写控制字段；生成代码/脚本按此设置
    std::string clip;          // 空 = 无 clip，显示绑定姿态；不自动选第一个 clip
    float speed = 1.0f;
    bool loop = true;
    bool autoplay = true;

    // 运行态，只读
    double time() const;
    double duration() const;
    bool playing() const;
    bool finished() const;

    // 播放控制：登记待处理命令，由下一个动画步执行
    void play(const std::string& clipName = std::string());
    void pause();
    void stop();
    void seek(double seconds);
};
```

- `clip` 为空 → 静止姿态；`clip` 不存在 → 告警一次并静止，改到有效名字后恢复；
- 切换 clip 直接重置时间，不做交叉淡化；`autoplay` 只在首次绑定/切换 clip 时决定是否开始播放；
- `play()` 从暂停时的当前时间继续；停止/播完后按方向从相应起点重新起播；`seek()` 夹到 `[0, duration]`，不改变 `playing`；
- 同一帧调用多个控制方法时，`play/pause/stop` 后一次覆盖前一次，`seek` 独立在其后应用；
- 推进时机：`Engine::update` 对每个 3D 物体执行 `onUpdate → stepAnimator(该物体) → 子物体 → onReversedUpdate`；`onUpdate` 中的修改当帧生效，`onReversedUpdate/onRender` 中的修改下一步生效；`onInit/onStart`/构造函数中的修改在首个动画步生效；
- 动画器按 `Mesh*` + `Mesh::revision` 懒绑定：在 `onInit` 中加载模型或修改 `mesh.clips` 后，首个动画步会重新解析；
- `AnimatorProp` 所在物体没有 `MeshProp`，或模型没有骨骼/动画时，引擎告警并跳过/保持静止；
- 蒙皮渲染由引擎完成：默认 shader 提供 `skinVertex` 变体（光栅 GPU 蒙皮、OIT、光追 CPU 蒙皮）；`.egm` 的骨骼/动画块尚未实现；详细引擎设计见[骨骼动画系统设计（引擎侧）](skeletal-animation-design.md)。

## 5. 生成代码契约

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

- 注册顺序 = 物体 `behavior` 数组顺序；数组项是项目相对脚本路径（如 `Scripts/Spin`），生成类按路径包含对应的 `.hpp` 并继承其类；
- 只有挂了脚本才生成 `using` 与析构函数；
- 生成器不写 `initBehaviors()/startBehaviors()`；`onInit/onStart` 由 Engine 调用；生成类本身不 override `onInit`；
- 2D 完全对偶：`BasicObject2D` + `registerProperty(...)` + `using BasicObject2D::onUpdate/onReversedUpdate/onRender/onReversedRender`。

## 6. 脚本文件与规则

### 6.1 目录

| 阶段 | 位置 |
| --- | --- |
| 仓库根 `scripts/` | Python 工具（`generate_table_scene.py`），不参与 C++ include |
| 编辑器前（现在） | `src/test/scripts/`；`engineg_samples` 目标把该目录加入 include，并把其中的 `.cpp` 加入源列表 |
| 编辑器阶段 | `<Project>/Scripts/`（固定；与 `Objects/`、`Generated/`、`Assets/` 同级的项目根目录；编译期源码，不进运行期资产/拷贝） |

生成代码按物体 `behavior` 路径写 `#include "<path>.hpp"`（例 `#include "Scripts/CameraOrbit.hpp"`），以项目根作为 include 根。

### 6.2 规则

| 规则 | 原因 |
| --- | --- |
| 类名 = 文件名词干 | 扫描/behavior 路径即可发现脚本；物体 `behavior` 数组存路径，不单独存类名 |
| 行为通过 `behavior: ["Scripts/<Name>"]` 挂载 | 路径明确、支持 `Scripts/` 下的子目录；类名仍由文件名词干决定 |
| 直接继承 `public MonoBehavior`（或 `MonoBehavior2D`，**非虚**） | 每个行为一份基类副本；生成器靠基类区分 3D/2D |
| 不得声明为 `final` | 生成类要继承它 |
| 全局命名空间 | 生成代码写 `registerProperty(<Name>)` |
| 默认构造函数 | 生成类只能 `registerProperty(Name)` |
| 不得继承另一个脚本 | 会改变副本数量与生命周期 |
| 3D 脚本只能挂 3D 物体；2D 脚本只能挂 2D 物体 | owner/engine 类型不同 |
| `onInit` 用于加载模型/注入 clip 等准备；不要调用依赖窗口/Vulkan 的 Engine 接口 | `onInit` 在 Impl 创建前执行；动画器会在首个动画步按 Mesh revision 重新绑定 |
| 类名/文件名不与引擎类型、3D/2D 物体类、其他脚本冲突 | 全局名字空间 |
| Windows 下文件名大小写不得重复 | 磁盘冲突 |

3D/2D 脚本示例：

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
// 2D 脚本模板（编辑器“新建 2D 脚本”）
#include <engine/objects/MonoBehavior2D.hpp>

class UiHover : public MonoBehavior2D {
public:
    UiHover() = default;
    void onUpdate(double deltaSeconds) override;
};
```

## 7. 校验

| 情况 | 处理 |
| --- | --- |
| 文件/类名不匹配、命名空间、`final`、虚继承、继承脚本 | 拒绝（能解析的部分）；否则编译期报错 |
| 3D 物体挂 2D 脚本或反向 | 拒绝 |
| 重复挂载、大小写重名、保留名/物体类重名 | 拒绝 |
| 脚本文件不存在但被挂载 | 拒绝 |
| 脚本没有 `.cpp` | 警告（链接时可能失败） |

## 8. 非目标 / 已知限制

- 无热重载、无运行期增删行为；
- 脚本字段不进检视器（无反射/元数据）；
- 无协程/定时器/事件系统；累计 `dt` 需自行维护；
- 脚本与生成类之间共享全局 C++ 符号；同一项目不能有两个同名类；
- 编辑器预览不运行脚本，行为只在构建并点击“开始”后生效；
- 2D 脚本目前没有示例；实现与 3D 完全对偶，首个 2D 脚本可在编辑器阶段补充。

## 9. 测试

| 用例 | 断言 |
| --- | --- |
| 3D/2D 单行为生命周期 | `onInit` 一次（窗口/Vulkan 前）、首帧前 `onStart`、每帧 `onUpdate/onRender`、Engine 析构时 `onDestroy` |
| 多行为顺序 | 注册顺序；`owner()`/`engine()` 正确；`onInit` 在所有行为 attach 后调用 |
| 动画控制 | 脚本在 `onUpdate` 中改 `AnimatorProp.clip`/调用播放控制，在同一帧的动画步生效；空 clip 为静止姿态 |
| 后序回调 | `onReversedUpdate/onReversedRender` 在子物体之后执行；3D/2D 各自遍历 |
| 无行为 | 空实现，不影响编译/性能 |
| `getBehavior<T>()` | 同物体命中，异物体返回 null |
| 输入 | `isKeyPressed` 只在一帧为真；`mouseDelta/scroll` 每帧清零（见 `ToggleRendererBehavior` 用 Enter 切换光追） |
| dt | 第一帧 0；最大 0.1 |
| 异常 | update 传播到 main；析构中的 onDestroy 被捕获 |

## 10. 待确认

1. 脚本字段是否需要在检视器中可编辑（需要反射/元数据）？
2. 是否需要 2D/3D 统一基类或公共接口（目前刻意分开，避免类型混淆）？
3. 是否支持按项目选择单线程/双线程运行时（影响脚本线程约定）？
