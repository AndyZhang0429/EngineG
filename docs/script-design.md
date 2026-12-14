# EngineG 脚本设计（整理稿）

> 状态：整理稿（2026-12-14）。把散落在[编辑器设计](editor-design.md)、[生成代码规范](codegen-spec.md)、[项目结构](project-structure.md)里的脚本设计收拢为**唯一规格**；冲突时以本文为准。
> 代码基线：`src/engine/Engine.cpp` 5588 行（含光追、输入、`sceneMutex_`）；`BasicObject` 尚无 behavior；本文是待实现设计。
> 名词约定：本文"脚本"= C++ behavior 类。仓库根目录 `scripts/` 是 Python 工具目录（如 `generate_table_scene.py`）；工程内/工程外的 behavior 脚本由 `project.engineg` 的 `scriptDir` 指定，二者无关。

## 1. 目标

脚本系统只做一件事：**让手写的 C++ behavior 类被混入自动生成的物体类，并由引擎在正确时机调用其生命周期函数。**

```text
projects/Demo/scripts/Spin.hpp|.cpp     ← 手写，class Spin : public MonoBehavior
        │ 编辑器挂到物体 Table
        ▼
generated/objects/Table.hpp|.cpp        ← 生成：
        │  class Table : BasicObject, registerProperty(MeshProp), registerProperty(Spin)
        ▼
Engine 构造/update/render/析构           ← 调用 onStart/onUpdate/onRender/onDestroy
```

不涉及：脚本语言解释器、热重载、运行期增删 behavior、脚本字段反射。

## 2. 需求（已确认）

| # | 需求 |
| --- | --- |
| S1 | 物体基类 `BasicObject` 有 `onUpdate`、`onRender`，负责整合所有 behavior |
| S2 | 有 `MonoBehavior` 基类，提供 `onStart/onUpdate/onRender/onDestroy` |
| S3 | 脚本继承 `MonoBehavior` 实现；每个 behavior 持有**一份独立的** `MonoBehavior` 基类副本，**不虚继承** |
| S4 | 挂载脚本时，生成的物体类用 `registerProperty(<Script>)` 继承脚本类 |
| S5 | `onStart` 在首帧前调用，`onUpdate/onRender` 每帧调用，`onDestroy` 在 Engine 析构内调用 |
| S6 | 脚本 `.hpp/.cpp` 成对，类名必须等于文件名词干 |

## 3. 当前引擎现状（实现约束）

| 现状 | 位置 | 对脚本的影响 |
| --- | --- | --- |
| `Engine::update()` 只清瞬态输入 + `glfwPollEvents()` | `Engine.cpp:1018` | 需要补 dt、对象 `onUpdate` 遍历；输入状态已就绪 |
| `Engine::render()` 先处理 resize，再 `collectRenderItems` | `Engine.cpp:4773` | `onRender` 应插在 collect 之前，保证本帧修改生效 |
| `update()/render()` 都持有 `sceneMutex_`（递归锁） | `Engine.hpp` | 脚本回调天然在锁内，直接改场景是安全的 |
| 已有输入 API：`isKeyDown/isKeyPressed/isMouseButtonDown/isMouseButtonPressed/mouseState` | `Engine.hpp` | 脚本需要拿到 `Engine*` 才能读输入 |
| `BasicObject` 只有 Transform + 借用子节点 | `BasicObject.hpp` | 需要加 behavior 聚合与 `onUpdate/onRender` |
| `Engine.hpp` 不包含 Vulkan 头 | `Engine.hpp` | 脚本可以安全包含它读输入，不会拖入图形依赖 |
| 尚无 `MonoBehavior`、无生成器 | `src/` | 本文全部是待实现项 |

## 4. 类模型

### 4.1 `MonoBehavior`

```cpp
// src/engine/objects/MonoBehavior.hpp
class BasicObject;
class Engine;

class MonoBehavior {
public:
    virtual ~MonoBehavior() = default;

    void setOwner(BasicObject* owner);
    BasicObject* owner() const;              // 基类指针

    // 由 Engine 绑定；首帧前到 Engine 析构期间有效（见 §6）
    void setEngine(Engine& engine);
    void clearEngine();
    Engine& engine() const;                  // 引用；未绑定时 assert

    virtual void onStart() {}
    virtual void onUpdate(double deltaSeconds) { (void)deltaSeconds; }
    virtual void onRender() {}
    virtual void onDestroy() {}

private:
    BasicObject* owner_ = nullptr;
    Engine* engine_ = nullptr;
};
```

- 四个钩子都是 `virtual`，默认空实现；脚本按需重写。
- `onUpdate` 参数只有 `dt`（秒），保证签名稳定；输入通过 `engine()` 获取（§7）。
- `onRender` 无参数：它是 CPU 侧"渲染前回调"，不是绘制 API。
- `engine()` 返回引用而不是指针：`onStart/onUpdate/onRender/onDestroy` 期间保证已绑定（`onStart` 在首帧前、`onDestroy` 在 Engine 析构内，见 §6）；内部仍存指针以支持 detach。

### 4.2 `BasicObject` 聚合

```cpp
// src/engine/objects/BasicObject.hpp（增补）
class MonoBehavior;
class Engine;

class BasicObject : registerProperty(TransformProp) {
public:
    virtual ~BasicObject() = default;

    virtual void onUpdate(double deltaSeconds);   // 遍历 behaviors_，按注册顺序
    virtual void onRender();                      // 遍历 behaviors_，按注册顺序

    void attachEngine(Engine& engine);            // 由 Engine 递归调用，注入到每个 behavior
    void detachEngine();                          // Engine 析构时清空，引用不再有效

    // 由 Engine 在首帧前/析构时调用；幂等
    void startBehaviors();                        // 按注册顺序 onStart
    void destroyBehaviors();                      // 按注册顺序 onDestroy

    // 可选：脚本间通信
    template <class T>
    T* getBehavior(){
        for(MonoBehavior* behavior : behaviors_){
            if(T* typed = dynamic_cast<T*>(behavior)){
                return typed;
            }
        }
        return nullptr;
    }

    std::vector<BasicObject*> const_children;
    std::vector<BasicObject*> dynamic_children;

    BasicObject(const BasicObject&) = delete;
    BasicObject& operator=(const BasicObject&) = delete;

protected:
    void registerBehavior(MonoBehavior* behavior);

private:
    std::vector<MonoBehavior*> behaviors_;
    bool behaviorsStarted_ = false;
    bool behaviorsDestroyed_ = false;
};
```

- `behaviors_` 存的是指向**对象自身基类子对象**的指针，不拥有 behavior；
- 删除拷贝/移动：拷贝后指针会指向原对象，必然悬空；
- `getBehavior<T>()` 让脚本拿到同一物体上的另一个 behavior（`dynamic_cast` 跨各副本，安全）；
- `startBehaviors()/destroyBehaviors()` 幂等：正常退出时 Engine 已调用过，生成类析构函数里的调用只是兜底；未 start 过的对象析构时不会回调 `onDestroy`。

### 4.3 对象布局

`Table` 挂 `Spin` + `Bob`：

```text
Table
├─ BasicObject        transform、children、behaviors_ = [&spinMB, &bobMB]
├─ virtual MeshProp
├─ virtual ShaderProp
├─ virtual Spin   ──► MonoBehavior #1（Spin 的副本，owner/engine 指向本 Table）
└─ virtual Bob    ──► MonoBehavior #2（Bob 的副本）
```

- 脚本类**非虚**继承 `MonoBehavior`，因此每个 behavior 有自己的 `MonoBehavior` 子对象；
- 生成类通过 `registerProperty(Spin)`（即 `virtual public Spin`）混入 behavior，所以 `Spin` 是生成类的虚基类，但 `Spin → MonoBehavior` 不是虚继承；
- 多个 behavior 之间没有菱形，也没有"多个 `override` 争同一个 final overrider"的问题。

### 4.4 为什么不用共享虚基 `Script`

曾尝试"所有脚本虚继承一个 `Script`，虚钩子统一分发"，GCC 直接报 `no unique final overrider`：两个脚本都 `override onUpdate` 时，生成类有两个最终覆盖者。

也尝试过"生成类重写 `startScripts/updateScripts/destroyScripts` 并限定调用"，虽然能编译，但引入三个额外虚函数与生成样板。最终采用当前模型：**非虚副本 + `BasicObject` 聚合**，更简单，也符合"每个 behavior 持有一份基类副本"的要求。

## 5. 生成代码契约

### 5.1 头文件

```cpp
class Table final :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp),
    registerProperty(Spin)
{
public:
    // behavior 基类也带 onUpdate/onRender；using 消除同名二义性
    using BasicObject::onUpdate;
    using BasicObject::onRender;

    Table();
    ~Table() override;
};
```

- 基类顺序：`BasicObject` → `Mesh/Shader/Camera/Light` → 按 JSON `scripts` 顺序的 behavior；
- 有脚本才生成 `using` 与析构函数；无脚本不生成任何 behavior 代码；
- `include "Spin.hpp"`：`scriptDir` 本身作为 include 目录（允许工程外独立目录，见 §8.1），按类名字母序排列。

### 5.2 实现文件

```cpp
Table::Table() {
    // ...属性赋值...

    Spin* spin = static_cast<Spin*>(this);
    spin->setOwner(this);
    registerBehavior(spin);

    // 不在这里调用 onStart：由 Engine 在首帧前统一 startBehaviors()
}

Table::~Table() {
    destroyBehaviors();        // 幂等；正常退出时 Engine 已调用过
}
```

- 多脚本按 JSON 顺序重复 `setOwner` / `registerBehavior`；
- `static_cast<Spin*>(this)` 后再隐式转 `MonoBehavior*` 无歧义；**不要**对生成类直接 `static_cast<MonoBehavior*>`（多副本时歧义）；
- 引擎不会替生成类注册 behavior；注册是生成代码的职责；
- `onStart/onDestroy` 的调度权在 Engine（§6），生成类只负责注册与兜底析构。

## 6. 生命周期与调度

### 6.1 时间线

| 阶段 | 发生什么 | 脚本可见状态 |
| --- | --- | --- |
| `Scene_Main` 成员构造 | 每个物体构造 → `setOwner` → `registerBehavior`；**不调用** `onStart` | `owner()` 有效；`engine()` 未绑定 |
| `Scene_Main` 构造函数体 | 填 `const_children` | 层级就绪 |
| `Engine` 构造 | Vulkan/交换链初始化 → 递归 `attachEngine(engine)` → 递归 `startBehaviors()` → `onStart` | `engine()` 有效；层级完整；**首帧之前** |
| 每帧 `Engine::update()` | 清瞬态输入 → `glfwPollEvents` → 计算 dt → DFS `onUpdate(dt)` | 输入可用；`sceneMutex_` 已持有 |
| 每帧 `Engine::render()` | 检查关闭/最小化/resize → DFS `onRender()` → `collectRenderItems` | 可改 Transform；不可提交 Vulkan 命令 |
| `Engine` 析构 | 递归 `destroyBehaviors()` → `onDestroy` → 递归 `detachEngine()` → 释放 Vulkan | `engine()` 有效；层级完整 |
| 场景析构 | 每个物体析构 → `destroyBehaviors()`（幂等，不重复回调） | 正常退出时已回调过 |

### 6.2 调用点

`Engine` 构造（**首帧前**）：

```cpp
// Engine::Engine(...)
impl = new Impl(rootObject, width, height, title, &rayTracing, ...);

attachEngineRecursive(rootObject, *this);   // 注入 Engine&
startBehaviorsRecursive(rootObject);        // DFS：object->startBehaviors() → onStart
```

`Engine` 析构：

```cpp
// Engine::~Engine()
destroyBehaviorsRecursive(rootObject);      // DFS：onDestroy（engine 仍有效）
detachEngineRecursive(rootObject);          // 之后 engine() 不再有效
delete impl;                                // 释放 Vulkan
```

`Engine::Impl::update()`：

```cpp
clearTransientInput();
glfwPollEvents();

const double now = glfwGetTime();
const double dt = lastTime_ > 0.0 ? std::min(now - lastTime_, 0.1) : 0.0;
lastTime_ = now;

updateObjectsRecursive(rootObject_, dt);   // 父→子：object->onUpdate(dt)
```

`Engine::Impl::render()`：

```cpp
if(shouldClose()) return;
// ...framebuffer/resize 检查...
renderObjectsRecursive(rootObject_);       // 父→子：object->onRender()
collectRenderItems(...);
```

### 6.3 顺序规则

- **onStart**：`Engine` 构造里 DFS 父→子，同一物体内按 `scripts` 数组顺序；
- **每帧**：DFS 父→子，同一物体内按注册顺序；
- **onDestroy**：`Engine` 析构里 DFS 父→子，同一物体内按注册顺序（不反转）；
- 场景对象析构时 `destroyBehaviors()` 幂等，正常退出不会二次回调。

### 6.4 `engine` 的绑定与清除

- `Engine` 构造：递归 `attachEngine(*this)`，随后递归 `startBehaviors()`；
- `Engine` 析构：先递归 `destroyBehaviors()`（此时 `engine()` 仍有效），再递归 `detachEngine()`，最后释放 Vulkan；
- 未来 `Engine::setSceneRoot`：旧树先 stop + detach，新树 attach + start；
- 生成 `main` 中 `Scene_Main` 先于 `Engine` 声明：析构顺序为 Engine → Scene，正好保证 `onDestroy` 时 Engine 还活着。

### 6.5 约束与边界

- `onStart` 在首帧前、`Engine` 构造末尾执行：层级已挂接、`engine()` 有效，但**还没有轮询过输入**（输入状态为空），也不应调用 `render/update`；
- `onDestroy` 在 `Engine` 析构内执行：`engine()` 有效、层级完整；只有在"场景先于 Engine 销毁"的误用时才可能看到部分析构的树，这种用法不受支持；
- 脚本抛异常：`onStart`/`onUpdate`/`onRender` 的异常从 `Engine` 构造/`update()/render()` 传播到生成 `main` 的 `try/catch`，程序退出；`onDestroy` 的异常在 `Engine`/对象析构里捕获并记录，不向外抛（析构函数不得抛异常）；
- `Engine` 构造中 `attachEngine/startBehaviors` 抛异常时必须先释放已创建的 `impl` 再重抛，避免泄漏；
- 脚本不得调用 `Engine::update()/render()`（递归）、不得阻塞等待 GPU；
- 脚本不得持有 Vulkan 对象；`Engine.hpp` 目前也不暴露这些类型。

## 7. 输入、时间与线程

### 7.1 输入

脚本通过 `engine()` 读取当前帧输入：

```cpp
void Spin::onUpdate(double deltaSeconds){
    Engine& e = engine();

    if(e.isKeyDown(Engine::Key::W)){
        // ...
    }
    if(e.isMouseButtonPressed(Engine::MouseButton::Left)){
        const MouseState& mouse = e.mouseState();
        // mouse.x/y/deltaX/deltaY/scrollX/scrollY
    }
}
```

- `engine()` 在 `onStart/onUpdate/onRender/onDestroy` 里都可直接使用（§6.4）；`onStart` 阶段输入还没轮询，不要读按键；
- `isKeyPressed` / `isMouseButtonPressed` 只在按下那一帧为真；`mouseState()` 的 delta/scroll 每帧在 `Engine::update()` 开头清零；
- `Engine::Key` 目前只有 `Enter/Escape/Space/Left/Right/Up/Down/W/A/S/D/R/F1`，不够时按需扩展枚举（脚本不直接使用 GLFW 键码）；
- `onRender` 里也能读输入，但输入状态在 `update()` 已确定，渲染期不应"边渲染边改输入逻辑"。

### 7.2 时间

- `dt` 由引擎计算，单位秒，上限 `0.1`（避免断点/卡顿造成大跳）；
- 第一帧 `dt = 0`；
- 脚本不要自己调用 `glfwGetTime()`，否则会与引擎时间线不一致。

### 7.3 线程与场景修改

- `Engine::update()/render()` 已持有 `sceneMutex_`；脚本回调里直接改 Transform、材质、children 是安全的；
- 如果脚本自己起线程修改场景，必须用 `engine().updateScene([&]{ ... })`（同一把递归锁）；
- 不要在两个脚本之间用全局变量传状态；用 `owner()->getBehavior<T>()` 或对象成员。

## 8. 脚本文件、命名与模板

### 8.1 文件

**编辑器阶段之前（`src/test` 手写场景）**：

```text
src/test/
├─ scripts/          # 手写 behavior 脚本
│  ├─ Spin.hpp
│  └─ Spin.cpp
└─ objects/          # 手写物体类：registerProperty(Spin)
```

`test` 目标的 include 路径包含 `src/test/scripts`，物体类写 `#include "Spin.hpp"`；CMake 还需把 `src/test/scripts/*.cpp` 加入 `test` 的源列表。

**编辑器阶段（工程可把脚本放在外部独立目录）**：

```text
projects/Demo/
├─ project.engineg        # "scriptDir": "scripts" 或 "../SharedScripts"
├─ scenes/main.scene.json
├─ scripts/               # 默认；也可指向工程外
│  ├─ Spin.hpp
│  └─ Spin.cpp
└─ generated/             # 生成物
```

`project.engineg` 的 `scriptDir` 相对工程根解析，允许 `../SharedScripts` 这种工程外目录；生成器把它作为脚本 include 根，生成代码写 `#include "Spin.hpp"`。工程 CMake 把同一个目录加入 include path 并 glob 其中的 `.cpp`。

> 仓库根 `scripts/` 是 Python 工具目录，不参与 C++ 脚本 include；三者互不冲突。

### 8.2 命名规则

| 规则 | 原因 |
| --- | --- |
| 类名 = 文件名词干 | 编辑器/生成器只扫目录即可发现脚本，无需解析 C++ |
| 必须 `class <Name> : public MonoBehavior`（**非虚**） | 每个 behavior 一份基类副本；虚继承会改变所有权模型 |
| 不得 `final` | 生成类要继承它 |
| 必须在全局命名空间 | 生成代码写 `registerProperty(<Name>)`，带命名空间拼不出合法基类名 |
| 必须有默认构造函数 | 生成类只写 `registerProperty(Name)`，无法传参 |
| 不得继承另一个脚本 | 会改变副本数量与生命周期，生成器无法校验 |
| 不得与物体类/保留名冲突 | 避免 C++ 名字查找与文件冲突 |
| Windows 下大小写不重复 | `Spin.hpp` 与 `spin.hpp` 在磁盘上冲突 |

保留名：C++ 关键字 + `Engine/BasicObject/MonoBehavior/Transform/Mesh/MeshProp/Camera/CameraProp/Light/LightProp/Shader/ShaderProp/Vec2/Vec3/Vec4` 等引擎公开类型。

### 8.3 模板

```cpp
// projects/Demo/scripts/Spin.hpp
#pragma once

#include <engine/objects/MonoBehavior.hpp>

class Spin : public MonoBehavior {
public:
    Spin() = default;

    void onStart() override;
    void onUpdate(double deltaSeconds) override;
    void onRender() override;
    void onDestroy() override;
};
```

```cpp
// projects/Demo/scripts/Spin.cpp
#include "Spin.hpp"

#include <engine/Engine.hpp>
#include <engine/objects/BasicObject.hpp>

void Spin::onStart() {}

void Spin::onRender() {}

void Spin::onDestroy() {}

void Spin::onUpdate(double deltaSeconds){
    auto* host = dynamic_cast<TransformProp*>(owner());
    if(host == nullptr) return;

    host->transform.translate.y += deltaSeconds * 0.1;
}
```

"新建脚本"由编辑器从 `templates/script/behavior.hpp.in/.cpp.in` 复制并替换 `@NAME@`；已存在同名文件时拒绝覆盖。

## 9. 校验规则

生成器在写盘前校验；编辑器在"新建/挂载"时给同样的提示。

| 情况 | 处理 |
| --- | --- |
| 文件名与类名不一致 | 拒绝，提示期望 `class <Name>` |
| 未直接 `public MonoBehavior`（含 `virtual public`、间接继承） | 拒绝 |
| 类为 `final` | 拒绝 |
| 类在命名空间中 | 拒绝 |
| 缺少默认构造函数 | 生成阶段无法可靠校验；编译期报错，文档声明 |
| 脚本文件不存在但被挂载 | 拒绝，列出引用它的物体 |
| 同一物体重复挂载同一脚本 | 拒绝 |
| 脚本名大小写重复 | 拒绝 |
| 脚本名与物体类名/保留名冲突 | 拒绝 |
| 脚本没有 `.cpp` | 警告（只有头文件时链接可能失败） |

## 10. 编辑器工作流

| 操作 | 行为 |
| --- | --- |
| Scripts 面板 | 列出 `scriptDir/*.hpp`，显示校验状态；双击可打开（外部编辑器/后续内置） |
| New Script | 输入名字 → 在 `scriptDir` 生成 `.hpp/.cpp` 模板 → 刷新列表；名字非法直接拒绝 |
| Attach | 物体检视器里添加脚本 → 写入 `scene.json` 的 `scripts` 数组 → 下次生成时加基类；可撤销 |
| Detach | 从数组移除 → 重新生成去掉基类与注册代码；脚本文件保留 |
| Reorder | 调整数组顺序 → 改变 `onStart/onUpdate/onRender` 调用顺序；可撤销 |
| Delete Script | 若仍被挂载则拒绝，提示先 Detach |
| Build & Run | Generate → CMake configure/build → 启动 `bin/<Project>.exe`；脚本行为在这里才可见 |

**预览限制**：编辑器内视口使用通用原型物体，不实例化脚本；脚本只在 `Build & Run` 后运行。视口角标需明示 "Preview（脚本不运行）"。

## 11. 示例：完整链路

场景 `Table` 挂 `Spin`：

1. `scene.json`：`"scripts": ["Spin"]`；
2. 生成 `Table.hpp`：`registerProperty(Spin)`；
3. 生成 `Table.cpp`：注册 `Spin`；析构 `destroyBehaviors()`（幂等兜底）；
4. `Scene_Main` 构造 `Table`：只注册，不触发 `onStart`；
5. `Engine` 构造：`attachEngine` → `startBehaviors()` → `onStart`（首帧前，层级已就绪）；
6. 每帧 `update` → `Spin::onUpdate(dt)` 修改 `transform`；
7. 每帧 `render` → `onRender` → `collectRenderItems` 使用修改后的矩阵；
8. 退出 → `Engine` 析构：`onDestroy`（engine 有效）→ detach；`Scene_Main` 析构时不再回调。

## 12. 实现清单

| 步骤 | 内容 | 验收 |
| --- | --- | --- |
| 1 | 新增 `MonoBehavior.hpp`（owner/engine reference + 四钩子） | 单元测试可实例化、可多副本 |
| 2 | `BasicObject` 增补 `behaviors_`、`onUpdate/onRender`、幂等 `start/destroy`、`attachEngine/detachEngine`、删除拷贝 | 两 behavior 的 `owner()` 正确、顺序正确 |
| 3 | `Engine`：`lastTime_`/dt、构造时 attach + start、`updateObjectsRecursive`、`renderObjectsRecursive`、析构时 destroy + detach | `onStart` 首帧前；`onDestroy` engine 有效；输入可用 |
| 4 | 生成器：脚本扫描/校验/模板/基类与注册代码 | `projects/demo` 生成并编译通过 |
| 5 | 编辑器：Scripts 面板、Attach/Detach/Reorder、New Script、`scriptDir` | 挂载后生成、构建、运行可见 |
| 6 | 示例与测试：`Spin`、输入脚本、生命周期测试 | 见 §13 |

## 13. 测试计划

| 用例 | 断言 |
| --- | --- |
| 单 behavior 生命周期 | `onStart`（Engine 构造）→ update `onUpdate` → render `onRender` → `onDestroy`（Engine 析构），各一次/每帧 |
| 双 behavior | 调用顺序 = 注册顺序；`owner()` 分别指向宿主；`engine()` 相同 |
| 无 behavior | 空实现，不影响性能/编译 |
| `getBehavior<T>()` | 同物体跨脚本获取成功，异物体返回 null |
| `onStart` 时机 | 首帧前：`engine()` 有效、`children` 已挂接、输入状态为空 |
| `onDestroy` 时机 | `engine()` 仍有效；场景析构时不重复回调 |
| 输入 | `isKeyPressed` 只一帧；`mouseState` delta 每帧清零 |
| dt | 第一帧 0；上限 0.1 |
| 异常 | 脚本抛异常从 `Engine::update` 传播，锁已释放 |
| 生成契约 | `demo` 生成 golden 比对；`--check` 通过 |
| 构建 | `Demo` 目标编译；脚本改动后增量构建 |

## 14. 非目标 / 已知限制

- 无热重载：改脚本必须重新构建运行；
- 无运行期增删 behavior：挂载关系在生成期固定；
- 脚本字段不出现在检视器（无反射/元数据）；
- 一个物体同一脚本只能挂一次；
- 无协程/定时器/事件系统；需要时在脚本里自己累计 `dt`；
- 无脚本间自动依赖注入；用 `getBehavior<T>()` 或 `owner()`；
- 脚本不能提交绘制命令；`onRender` 只做 CPU 侧逻辑。

## 15. 已定与待确认

已定（按 2026-12-14 反馈）：

- `engine()` 返回 `Engine&`，`owner()` 返回 `BasicObject*`；
- `onStart` 在首帧前、`Engine` 构造末尾调用；`onDestroy` 在 `Engine` 析构内调用；
- 仓库根 `scripts/` 只放 Python 工具；编辑器前脚本放 `src/test/scripts/`，编辑器阶段用工程 `scriptDir`（可在工程外），互不冲突。

待确认：

1. **`scriptDir` 的路径形式**：建议项目内用相对路径（允许 `../SharedScripts`）；绝对路径可用，但只写进工程 CMake、不写进生成代码，便于换机器。
2. **键位枚举**：当前 `Engine::Key` 很少，脚本需要更多键时扩展枚举（不暴露 GLFW 键码）。
3. **脚本字段检视**：v2 不做；后续可加 `MY_PROPERTY` 宏 + 生成元数据。
4. **外部脚本目录的版本管理**：共享目录建议独立仓库/只读，编辑器只新建、不覆盖已有文件。
