# EngineG 编辑器设计（v2）

> 状态：v2 草案（2026-12-12；脚本部分 2026-12-14 更新）。取代 v1；v1 归档于 [`docs/archive/editor-design-v1.md`](archive/editor-design-v1.md)。
> 配套文档：[项目结构设计](project-structure.md) · [生成代码规范](codegen-spec.md) · [脚本设计](script-design.md)
> 代码基线：`src/engine/Engine.cpp` 5588 行（2026-12-14，含光追/输入/`sceneMutex_`）；脚本系统以[脚本设计](script-design.md)为准。
> **硬约束：不下载任何依赖。** 本文所有方案只使用仓库内已有内容；ImGui 源码由使用者手工放入 `external/imgui/`。

## 1. 一句话架构

EngineG 编辑器不是"在编辑器里播放场景"，而是**把工程编译成 C++ 再运行**：

```text
project.engineg
scenes/*.scene.json          ← 编辑器编辑的真源（JSON）
scriptDir/<Name>.hpp/.cpp    ← 手写脚本（behavior，类名 = 文件名词干；目录可在工程外）
        │
        │  CodeGenerator（纯文件、无 ImGui / 无 Vulkan 依赖）
        ▼
generated/objects/<Class>.hpp|.cpp   ← 场景里每个物体一个类
generated/<Scene>.hpp|.cpp           ← 层级装配
generated/main.cpp                   ← 工程主函数
        │
        │  CMake（顶层构建树，现有依赖缓存）
        ▼
bin/<Project>.exe  ← Engine + 生成的类 + 脚本，直接运行
```

编辑器内的 3D 视口只是一个**预览镜像**（通用物体、不跑脚本）；脚本的真实行为只在 `Build & Run` 之后出现。这是"代码即运行时"架构的直接结果，不是缺陷。

## 2. 需求（已确认）

| # | 需求 | 设计落点 |
| --- | --- | --- |
| R1 | 场景中每个物体自动生成一个类，编译运行 | `generated/objects/<Class>.hpp/.cpp`，类名 = 文件名，继承 `BasicObject` 与所需属性类 |
| R2 | 每个工程自动生成主函数 | `generated/main.cpp`：构造场景 → `Engine` → 主循环 |
| R3 | 外挂脚本以 `.hpp/.cpp` 对加入，作为 behavior 类，类名 = 文件名 | `scriptDir/<Name>.hpp/.cpp`（可在工程外）；脚本继承 `MonoBehavior`；扫描目录即可列出脚本，无需解析 C++ |
| R4 | 挂载脚本时生成的类继承该脚本 | 生成 `registerProperty(<Name>)`；脚本非虚继承 `MonoBehavior`，生成类只负责注册；`Engine` 在首帧前/析构时触发 `onStart/onDestroy`，`BasicObject` 遍历 `onUpdate/onRender` |
| R5 | 编辑器使用 ImGui | 编辑器宿主窗口 + 停靠面板；引擎只提供接缝，不链接 ImGui |
| R6 | 不下载依赖 | ImGui 手工放入；字体用系统回退；构建复用本地包缓存 |

由 R1–R4 推出的三个基本事实：

1. **生成代码是构建产物，不是真源。** 真源是 JSON + 脚本源码；重新生成可以完全覆盖 `generated/`，绝不覆盖 `scripts/`。
2. **类名与文件名是接口。** 脚本靠"文件名 = 类名"被免解析地发现；物体类也遵守同一规则，生成器只需做字符串处理。
3. **编辑器不能预览脚本。** 脚本是编译期混入的 C++ 类型，编辑器进程无法在运行期凭空实例化它们；要看到脚本行为必须重新编译运行。

## 3. 现状与约束

### 3.1 与代码生成直接相关的现状

| 现状 | 位置 | 影响 |
| --- | --- | --- |
| `registerProperty(prop)` 展开为 `virtual public prop` | `objects/BasicObject.hpp` | R4 可直接复用；脚本天然是虚基类混入 |
| `BasicObject` 固定虚继承 `TransformProp`，子节点为借用指针 | 同上 | 生成的类只需追加属性基类；层级装配就是填 `const_children` |
| `Engine` 只接收 `BasicObject* root`，无场景加载器 | `Engine.hpp` | 生成 `main` 直接构造对象树即可运行，不需要运行时序列化 |
| `Engine::update()` 只处理输入/事件，没有 dt 与对象回调 | `Engine::update` | 需要引擎补 dt 与对象的 `onUpdate/onRender` 遍历（behavior 生命周期在生成类里） |
| 已有输入 API 与 `sceneMutex_` | `Engine.hpp` | 脚本通过 `engine()` 读输入；`onUpdate/onRender` 回调天然在场景锁内 |
| `Mesh` 无源文件路径，`loadModel` 只填几何 | `properties/Mesh.hpp` | 生成代码无法记录/重放资产引用；需补 `sourcePath` |
| 网格缓存按 `BasicObject*` 只上传一次，材质烘焙进 GPU 数据 | `ensureMesh` | 编辑材质/换模型不会生效；预览需要失效机制 |
| 纹理在启动时一次性加载，最多 16 张 | `loadTextures` | 打开另一个工程/重建预览需要资源重载接口 |
| 着色器索引在渲染时惰性解析 | `resolveShaderIndex` | 生成代码只写 `shader.configFile` 即可，天然适配 |
| 多相机按顺序全视口渲染，重叠未定义 | `recordCommandBuffer` | 预览里只能有一个相机（编辑器相机），场景相机不参与预览 |
| `Camera::screenPosition` 未被使用 | `Camera.hpp` | 不能做分屏；本设计不依赖它 |

### 3.2 编辑器缺什么

- 没有工程/场景概念，没有稳定 ID、名称、显示层级；
- 没有"物体类型"的注册机制（属性是编译期固定的虚基类）；
- 没有构建、运行、日志捕获能力；
- 没有 ImGui，也没有任何 UI 宿主；
- 没有生成代码的命名、模板、校验与原子写入机制。

### 3.3 可复用

- `registerProperty` 的虚继承组合模型：脚本类按 `virtual public` 混入生成类，而脚本内部**非虚**继承 `MonoBehavior`，正好满足"每个 behavior 一份基类副本"；
- LibraryLoader 的本地包缓存（Vulkan/GLFW/glm/assimp/nlohmann_json 均已在 `3rdparty/`）；
- 现有 CMake 的着色器构建、`bin/` 输出、DLL 拷贝；
- `Engine` 的帧循环与场景遍历。

## 4. 总体架构

### 4.1 分层

```text
┌──────────────────────────────────────────────────────────────┐
│ engineg_editor（ImGui 宿主）                                  │
│  EditorApp · Panels · PreviewScene · CommandStack · Builder   │
└───────────────┬──────────────────────────────┬───────────────┘
                │ 只读工程模型 / 触发生成        │ 复用引擎渲染
┌───────────────▼──────────────┐   ┌───────────▼───────────────┐
│ engineg_codegen（静态库）     │   │ engineg（引擎）            │
│  ProjectModel · SceneModel   │   │  Engine · BasicObject      │
│  NameMangler · CodeGenerator │   │  properties · MonoBehavior │
│  无 ImGui / 无 Vulkan         │   │  （不链接 ImGui）          │
└──────────────────────────────┘   └───────────────────────────┘
```

### 4.2 依赖规则

1. `engineg_codegen` 只依赖标准库与 `nlohmann_json`；**不依赖引擎、ImGui、Vulkan**，因此可以独立编译、独立测试，也可以在无 GPU 的机器上跑；
2. `engineg` 不出现 `#include <imgui.h>`，不出现 `editor/` 头文件；
3. `engineg_editor` 依赖 `engineg` + `engineg_codegen` + ImGui 后端；
4. 生成的工程目标只依赖 `engineg`，**不依赖编辑器，也不依赖 codegen**（生成物已落盘）；
5. 脚本只依赖 `engineg` 的公共头（`MonoBehavior.hpp`、`Engine.hpp`、属性头），不得包含编辑器/ImGui 头，也不得使用 Vulkan 类型。

### 4.3 进程模型

| 动作 | 进程 | 说明 |
| --- | --- | --- |
| 编辑/预览 | 编辑器进程 | 内嵌一个 `Engine` 实例显示预览 |
| 生成 | 编辑器进程内 | 纯文件写入，无外部进程 |
| 构建 | 子进程 `cmake --build` | 同一构建树，复用已配置的依赖 |
| 运行 | 子进程 `bin/<Project>.exe` | 独立窗口；编辑器继续运行，可随时停止 |
| 代码生成校验（CI） | `engineg_codegen --check` | 不启动编辑器 |

### 4.4 真源与产物边界

| 路径 | 归属 | 是否手改 | 是否入库 |
| --- | --- | --- | --- |
| `projects/<P>/project.engineg` | 编辑器保存 | 可读，不建议手改 | 是 |
| `projects/<P>/scenes/*.scene.json` | 编辑器保存 | 可读，不建议手改 | 是 |
| `projects/<P>/<scriptDir>/*.hpp/.cpp` | 用户 | **是** | 是 |
| `projects/<P>/generated/**` | 生成器 | **否**（会被覆盖） | 否（`.gitignore`） |
| `projects/<P>/CMakeLists.txt` | 新建工程时生成一次 | 可改 | 是 |
| `bin/<Project>.exe` | 构建 | — | 否 |

## 5. 代码生成模型（核心）

> 模板、命名算法、JSON 字段与逐行示例见[生成代码规范](codegen-spec.md)。本节只讲模型与决策。

### 5.1 输入

- `project.engineg`：工程名、目标名、起始场景、窗口参数；
- `scenes/<name>.scene.json`：物体数组（`id/name/parent/class/kind/transform/属性/scripts`）；
- `scriptDir/*.hpp`：已存在脚本的文件名（= 类名），用于校验挂载引用。

### 5.2 输出

```text
generated/
├─ objects/
│  ├─ SceneRoot.hpp/.cpp
│  ├─ Table.hpp/.cpp
│  ├─ MainCamera.hpp/.cpp
│  └─ Sun.hpp/.cpp
├─ Scene_Main.hpp/.cpp
├─ main.cpp
└─ .manifest.json          # 生成器拥有的文件清单（用于清理陈旧文件）
```

- 每个物体一个 `.hpp/.cpp`，类名 = 文件名（与脚本规则一致，降低认知负担）；
- 每个场景一个装配类 `Scene_<Name>`；
- 每个工程一个 `main.cpp`（R2）；
- 文件头固定 `// AUTO-GENERATED ... DO NOT EDIT`，不含时间戳/机器路径，保证可复现。

### 5.3 物体类：按 `kind` 组合基类

| `kind` | 生成基类 | 说明 |
| --- | --- | --- |
| `group` | 仅 `BasicObject` | 空节点/容器 |
| `mesh` | `+ registerProperty(MeshProp)`, `+ registerProperty(ShaderProp)` | 网格 + 着色器配置 |
| `camera` | `+ registerProperty(CameraProp)` | 相机 |
| `light` | `+ registerProperty(LightProp)` | 方向光/点光 |

属性值**写进构造函数**，不写进 `main`：类名与数值一一对应，生成文件可读、可 diff；场景装配类只负责挂父子关系。

```cpp
// generated/objects/Table.hpp（节选）
#pragma once
#include <engine/objects/BasicObject.hpp>
#include <engine/objects/properties/Mesh.hpp>
#include <engine/objects/properties/Shader.hpp>
#include "Spin.hpp"

class Table final :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp),
    registerProperty(Spin)          // R4：挂载脚本 = 继承脚本类
{
public:
    // behavior 基类也带 onUpdate/onRender；using 让类上的调用指向 BasicObject 的聚合实现
    using BasicObject::onUpdate;
    using BasicObject::onRender;

    Table();
    ~Table() override;
};
```

```cpp
// generated/objects/Table.cpp（节选）
#include "objects/Table.hpp"

Table::Table() {
    transform.translate = {0.0, 0.0, 0.0};
    transform.rotate    = {0.0, 0.0, 0.0, 1.0};
    transform.scale     = {1.0, 1.0, 1.0};

    mesh.sourcePath = "table_scene/table_scene.obj";
    mesh.loadModel(mesh.sourcePath);
    mesh.color = {1.0, 1.0, 1.0};

    shader.configFile = "mesh.json";

    // 注册 behavior：按 JSON 中的挂载顺序
    Spin* spin = static_cast<Spin*>(this);
    spin->setOwner(this);
    registerBehavior(spin);

    // 不在这里调用 onStart：Engine 在首帧前统一 startBehaviors()
}

Table::~Table() {
    destroyBehaviors();             // 幂等兜底；正常退出时 Engine 已调用过
}
```

**为什么这样设计（关键是"每个 behavior 持有一份基类副本"）：**

- 脚本以**非虚继承**方式派生 `MonoBehavior`，因此 `Table` 混入 `Spin`、`Bob` 时会有两份独立的 `MonoBehavior` 子对象；不存在菱形，也不存在多个 `override` 争同一个 final overrider 的问题——每个脚本的虚函数在自己的副本上独立生效。
- `registerBehavior` 保存的是每个副本的 `MonoBehavior*`；`BasicObject::onUpdate/onRender` 按注册顺序遍历它们，这就是"在物体基类中整合所有 behavior"。
- `static_cast<Spin*>(this)` 后再隐式转成 `MonoBehavior*` 是唯一的（`Spin` 只有一个 `MonoBehavior` 基类）；**不要**对生成类直接转 `MonoBehavior*`，多 behavior 时会歧义。
- `onStart` 由 `Engine` 在首帧前调用（此时层级已挂接、`engine()` 有效）；`onDestroy` 由 `Engine` 析构调用（engine 仍有效）。生成类的析构函数只做幂等兜底。
- `onUpdate/onRender` 与 behavior 同名造成的二义性，由生成类的 `using BasicObject::onUpdate/onRender` 消除；引擎始终通过 `BasicObject*` 调这两个聚合函数。

对象布局（`Table` 挂 `Spin` + `Bob`）：

```text
Table
├─ BasicObject        transform、children、behaviors_ = [&spinMB, &bobMB]
├─ virtual MeshProp
├─ virtual ShaderProp
├─ virtual Spin   ──► MonoBehavior #1（Spin 的副本）
└─ virtual Bob    ──► MonoBehavior #2（Bob 的副本）
```

两个 `MonoBehavior` 副本彼此独立：`Spin::onUpdate` 只作用于 #1，`Bob::onUpdate` 只作用于 #2；`BasicObject::onUpdate` 按 `behaviors_` 顺序调用两者。

> 已用本机 `g++ 15.2 -std=c++17` 验证：两个 behavior 各自持有独立 `MonoBehavior` 副本、`owner()` 正确、`onStart` 在 Engine 绑定后触发、`onUpdate`/`onRender` 按注册顺序执行、`onDestroy` 在 Engine 析构内触发且不重复，`dynamic_cast` 属性基类正常。

### 5.4 场景装配类

```cpp
// generated/Scene_Main.hpp
#pragma once
#include <engine/objects/BasicObject.hpp>
#include "objects/SceneRoot.hpp"
#include "objects/Table.hpp"
#include "objects/MainCamera.hpp"
#include "objects/Sun.hpp"

class Scene_Main {
public:
    Scene_Main();
    BasicObject* root() { return &root_; }
private:
    SceneRoot root_;
    MainCamera mainCamera_;
    Sun sun_;
    Table table_;
};
```

```cpp
// generated/Scene_Main.cpp
#include "Scene_Main.hpp"

Scene_Main::Scene_Main(){
    root_.const_children.push_back(&mainCamera_);
    root_.const_children.push_back(&sun_);
    root_.const_children.push_back(&table_);
}
```

成员声明顺序 = 场景 DFS 顺序；`const_children` 的追加顺序 = 同一层级的显示/渲染顺序。

### 5.5 生成的 main（R2）

```cpp
// generated/main.cpp
#include "Scene_Main.hpp"
#include <engine/Engine.hpp>
#include <cstdio>
#include <exception>

int main(){
    try{
        Scene_Main scene;
        Engine engine(scene.root(), 1600, 900, "Demo");
        while(!engine.shouldClose()){
            engine.update();
            engine.render();
        }
    }catch(const std::exception& exception){
        std::fprintf(stderr, "Demo: %s\n", exception.what());
        return 1;
    }
    return 0;
}
```

- 窗口参数来自 `project.engineg`；
- 异常照现有 `src/test/main.cpp` 的风格捕获并返回非 0；
- 只生成一个 `main.cpp`；多场景时生成多个 `Scene_*`，`main` 只实例化 `startScene`。

### 5.6 脚本模型（R3/R4）

> 完整规格（输入、线程、校验、编辑器工作流、测试）见[脚本设计](script-design.md)；本节只保留生成器需要的摘要。

```cpp
// src/engine/objects/MonoBehavior.hpp（新增）
class BasicObject;
class Engine;

class MonoBehavior {
public:
    virtual ~MonoBehavior() = default;

    void setOwner(BasicObject* owner);          // 生成类在构造时调用
    BasicObject* owner() const;

    void setEngine(Engine& engine);             // Engine 绑定时注入
    void clearEngine();
    Engine& engine() const;                     // 引用；onStart/onUpdate/onRender/onDestroy 期间有效

    virtual void onStart() {}
    virtual void onUpdate(double deltaSeconds) { (void)deltaSeconds; }
    virtual void onRender() {}
    virtual void onDestroy() {}

private:
    BasicObject* owner_ = nullptr;
    Engine* engine_ = nullptr;
};
```

用户脚本（类名必须 = 文件名）：

```cpp
// projects/Demo/scripts/Spin.hpp
#pragma once
#include <engine/objects/MonoBehavior.hpp>

class Spin : public MonoBehavior {   // 非虚继承：每个 behavior 一份 MonoBehavior 副本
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

#include <engine/objects/BasicObject.hpp>

void Spin::onStart() {}

void Spin::onRender() {}

void Spin::onDestroy() {}

void Spin::onUpdate(double deltaSeconds){
    auto* host = dynamic_cast<TransformProp*>(owner());
    if(host == nullptr){
        return;
    }

    // 占位示例：让宿主物体缓慢上升
    host->transform.translate.y += deltaSeconds * 0.1;
}
```

规则与理由：

| 规则 | 理由 |
| --- | --- |
| 类名 = 文件名词干 | 编辑器只扫目录、不解析 C++，挂载列表 = 文件列表 |
| **非虚**继承 `public MonoBehavior` | 每个 behavior 各自持有一份基类副本；多 behavior 不形成菱形，也没有 final overrider 冲突 |
| 不得 `final` | 生成类还要继承脚本类 |
| 必须有默认构造函数 | 生成类只写 `registerProperty(Name)`，无法传参（v2） |
| 必须在全局命名空间 | 生成代码直接写 `registerProperty(Spin)`；带命名空间会拼不出合法基类名 |
| 不重名、不得与物体类同名 | 避免 C++ 名字查找歧义与文件冲突 |
| 脚本不得包含编辑器/ImGui 头 | 生成工程只链接引擎 |
| v2 只支持 `scriptDir/*.hpp` 平铺 | 头文件统一 `#include "<Name>.hpp"`；`scriptDir` 本身是 include 根 |
| `onRender` 是 CPU 回调 | 每帧渲染前调用，不允许提交 Vulkan 命令；脚本没有设备上下文 |

### 5.7 behavior 生命周期与调度（引擎侧）

> 完整时间线、输入/线程规则见[脚本设计 §6–§7](script-design.md#6-生命周期与调度)。

`BasicObject` 持有并整合所有 behavior：

```cpp
class BasicObject : registerProperty(TransformProp) {
public:
    virtual ~BasicObject() = default;

    virtual void onUpdate(double deltaSeconds);   // 遍历 behaviors_，按注册顺序
    virtual void onRender();                      // 遍历 behaviors_，按注册顺序

    void attachEngine(Engine& engine);            // Engine 绑定时注入到每个 behavior
    void detachEngine();

    void startBehaviors();                        // 首帧前由 Engine 调用
    void destroyBehaviors();                      // 幂等；Engine 析构/对象析构都可调

    template <class T> T* getBehavior();          // 同物体上的脚本互查

    std::vector<BasicObject*> const_children;
    std::vector<BasicObject*> dynamic_children;

protected:
    void registerBehavior(MonoBehavior* behavior);

private:
    std::vector<MonoBehavior*> behaviors_;
    bool behaviorsStarted_ = false;
    bool behaviorsDestroyed_ = false;
};
```

生成类只做注册（不触发 `onStart`）：

```text
构造：setOwner(this) → registerBehavior(...)（按 JSON 顺序）
析构：destroyBehaviors()（幂等兜底）
```

引擎在生命周期边界统一 start/stop：

```text
Engine::Engine:
    attachEngineRecursive(root) → startBehaviorsRecursive(root)   // onStart，首帧前

Engine::~Engine:
    destroyBehaviorsRecursive(root)   // onDestroy，engine 仍有效
    detachEngineRecursive(root)
    delete impl

update():
    clearTransientInput()
    glfwPollEvents()
    dt = clamp(now - lastTime, 0, 0.1)
    updateObjects(root, dt)      // 父→子，object->onUpdate(dt)

render():
    renderObjects(root)          // 父→子，object->onRender()
    collectRenderItems(...)      // 之后才收集，保证本帧修改生效
    ...
```

为什么这样拆分：

- `onStart` 需要"层级已挂接 + `engine()` 已绑定"，只能由 `Engine` 在构造末尾触发，物体构造函数做不到；
- `onDestroy` 必须在 Engine 还活着时执行，所以由 `Engine` 析构统一触发；生成类析构只做幂等兜底；
- `onUpdate/onRender` 放在 `BasicObject` 里统一遍历，生成类不需要重复写调度代码——这就是"在物体基类中整合所有 behavior"。

补充约束：

- 引擎对每个物体只调用 `BasicObject::onUpdate/onRender`，**不直接接触** `MonoBehavior`；
- 生成类用 `using BasicObject::onUpdate; using BasicObject::onRender;` 消除与 behavior 成员的同名二义性；引擎始终通过 `BasicObject*` 调用；
- 不要对生成类做 `static_cast<MonoBehavior*>(obj)`：多 behavior 时会有多个基类副本，转换歧义；按具体脚本类型转换（`dynamic_cast<Spin*>`）才是正确用法；
- `setSceneRoot`（未来）：旧树先 `destroyBehaviors` + detach，新树再 attach + start——生命周期由 Engine 拥有，不依赖对象构造/析构顺序；
- `onStart` 在首帧前执行：层级已就绪、`engine()` 有效，但尚未轮询输入；
- `onDestroy` 在 `Engine` 析构内执行：`engine()` 有效、层级完整；场景对象析构时不再回调；
- `BasicObject` 删除拷贝/移动构造：`behaviors_` 存的是指向自身基类子对象的指针，拷贝后必然悬空；场景对象只能由容器原地持有；
- 场景对象树必须比 `Engine` 活得久（生成的 `main` 中 `Scene_Main` 先于 `Engine` 声明，析构顺序天然正确）。

> 该模型已用本机 `g++ 15.2 -std=c++17` 验证：`onStart` 在 Engine 绑定后、首帧前触发，`engine()` 引用有效；`onDestroy` 在 Engine 析构内触发且引擎仍有效；对象析构不重复回调。

### 5.8 生成策略

- **覆盖式**：`generated/` 是生成器独占目录，头部写明 `DO NOT EDIT`；
- **原子化**：先写 `<file>.tmp`，再替换；随后按 `.manifest.json` 删除不再生成的文件；
- **可复现**：固定换行（LF）、固定缩进（4 空格）、固定浮点格式（`%.9g`，整数补 `.0`）、无时间戳；
- **不碰脚本**：生成器只读 `scriptDir/`，任何情况下不写入；
- **校验先行**：命名冲突、脚本缺失、未知 `kind`、重复挂载在写盘前全部报错，避免产出半截工程；
- **`--check` 模式**：生成到内存并与磁盘比对，供 CI/命令行使用。

### 5.9 生成器不做什么

- 不解析用户脚本的内部结构（只校验文件名/类名/`class` 关键字）；
- 不生成脚本的属性反射，因此脚本字段在检视器里**不可编辑**（v2 限制）；
- 不生成 `CMakeLists.txt`（工程创建时生成一次，之后由用户/模板维护）；
- 不修改 `project.engineg` 与 `scene.json`（只读）。

## 6. 编辑器应用

### 6.1 启动流程

```text
main(argc, argv)
 └─ EditorApp::run()
     ├─ 解析参数：--project <dir> --build-dir <dir>
     ├─ 加载全局设置（最近工程、窗口位置）
     ├─ Engine engine(&emptyRoot, w, h, "EngineG Editor")   // 引擎创建窗口/Vulkan
     ├─ ImGuiLayer::init(engine.window(), engine.renderContext())
     ├─ engine.setUiOverlay(drawImGui)                     // 合成 pass 内绘制 UI
     ├─ 打开工程（参数 > 最近 > 欢迎页）
     ├─ 主循环
     └─ 关闭：ImGui shutdown → Engine 析构
```

顺序要点：ImGui 必须在引擎之后初始化（需要 `VkDevice/RenderPass`），必须在引擎之前销毁（设备还活着）。

### 6.2 主循环

```cpp
while (!engine.shouldClose()) {
    engine.update();                 // 轮询事件 + 脚本 tick（预览场景没有脚本）
    imgui.beginFrame();              // ImGui_ImplGlfw_NewFrame + ImGui::NewFrame
    drawDockSpace();
    for (Panel& panel : panels) panel.draw(context);
    imgui.endFrame();                // ImGui::Render
    engine.render();                 // 场景 → 合成 → UiOverlay（ImGui DrawData）
}
```

### 6.3 面板

| 面板 | 职责 | 关键点 |
| --- | --- | --- |
| `HierarchyPanel` | 场景树、选择、拖拽重父级、创建/删除、重命名 | 显示名与类名分开；拖拽只改 `parent` |
| `InspectorPanel` | Transform、`kind` 对应属性、已挂脚本列表 | 脚本只显示"已挂载"，不显示字段 |
| `ScriptsPanel` | `scriptDir/*.hpp` 列表、校验状态、新建脚本 | 类名=文件名；新建同时生成 `.hpp/.cpp` |
| `ProjectPanel` | 工程信息、场景列表、生成/构建/运行按钮 | 生成结果计数、最近构建状态 |
| `ConsolePanel` | 构建输出、生成器日志、运行 stdout/stderr | 按级别着色，错误可复制 |
| `CodePanel` | 生成文件预览（只读） | 选中物体可跳到其类文件 |
| `StatsPanel` | 帧时间、物体数、三角数 | 复用引擎统计需后续加 |
| `WelcomePanel` | 新建/打开工程 | 无工程时显示 |

### 6.4 预览场景（编辑器视口）

预览是**通用物体的镜像**，与生成代码一一对应但不含脚本：

```cpp
class PreviewScene {
public:
    void rebuild(const SceneModel& scene);   // 结构变化时重建
    BasicObject* root() const;
    BasicObject* find(ObjectId id) const;
private:
    std::unique_ptr<BasicObject> root_;
    std::vector<std::unique_ptr<BasicObject>> objects_;
    std::unordered_map<ObjectId, BasicObject*> byId_;
};
```

- `group/mesh/camera/light` 分别用引擎里的通用原型类（见 §7 引擎改动）；
- 编辑 Transform/材质颜色时直接改预览对象，下一帧可见；
- 结构变化（增删/重父级）重建树并调用 `engine.setSceneRoot(preview.root())`；
- **相机**：预览树只放编辑器自由相机，场景里的 `camera` 物体不进预览树——否则引擎会按多相机依次全视口渲染，互相覆盖；
- **脚本**：预览不实例化脚本，行为需 `Build & Run` 后观察；
- **生存期**：`PreviewScene` 必须比 `Engine` 活得久（`Engine` 持有根指针）；重建预览时先构造新树、`setSceneRoot`、再销毁旧树。

### 6.5 选择与撤销

```cpp
class Selection {
    std::vector<ObjectId> items_;
    ObjectId active_ = 0;
};
```

命令（只改模型，不直接改预览；应用后同步预览）：

| 命令 | 快照内容 |
| --- | --- |
| `SetTransformCommand` | `ObjectId` + 前后 `Transform` |
| `SetPropertyCommand` | `ObjectId` + 属性路径 + 前后 JSON |
| `CreateObjectCommand` | 父 ID、索引、子树 JSON（含 ID/类名） |
| `DestroyObjectCommand` | 子树 JSON、父 ID、索引 |
| `ReparentCommand` | 对象 ID、旧/新父、索引 |
| `RenameCommand` | 对象 ID、旧/新显示名（不改类名） |
| `SetClassCommand` | 对象 ID、旧/新类名（生成文件改名） |
| `AttachScriptCommand` / `DetachScriptCommand` | 对象 ID、脚本名、位置 |
| `ReorderScriptsCommand` | 对象 ID、旧/新顺序 |

- 拖拽合并：`ImGui::IsItemDeactivatedAfterEdit` 时提交一次；
- 保存点：`CommandStack::index() == savedIndex_` 判断脏标记；
- 撤销只重放模型，生成/构建不自动触发（避免每次撤销都编译）。

### 6.6 构建与运行

```cpp
struct BuildRequest {
    std::filesystem::path projectDir;
    std::string target;
    bool configureFirst = true;
};

class Builder {
public:
    void build(const BuildRequest&, std::function<void(std::string_view)> onOutput);
    void run(const std::filesystem::path& exe, const std::filesystem::path& workingDir, ...);
    void stop();
    bool busy() const;
};
```

流程：

1. **Generate**：校验 → 写 `generated/` → 更新 `.manifest.json`；
2. **Configure**（每次构建前都做，代价 1–2 秒）：`cmake -S <repo> -B <build>`；新工程首次需要，之后增量；
3. **Build**：`cmake --build <build> --target <Project> --parallel`；
4. **Run**：`bin/<Project>.exe`，工作目录 = 仓库根（这样 `assets/shaders`、`assets/models` 的向上查找逻辑直接可用）；
5. **Stop**：终止子进程（Windows Job Object，保证子孙进程一起结束）。

约束与细节：

- 构建目标名来自 `project.engineg` 的 `target`，必须匹配 `[A-Za-z_][A-Za-z0-9_]*`；
- 构建输出合并 stdout/stderr，按行投递到 `ConsolePanel`；编辑器不阻塞 UI；
- 构建失败时保留生成文件，方便用户对照错误行；
- 运行中的程序是独立窗口，编辑器不嵌入、不渲染它的画面；
- 如果 `cmake` 不在 PATH，设置里提供显式路径；默认从 `PATH` 查找。

### 6.7 设置

- 全局：`%APPDATA%/EngineG/editor.json`（最近工程、窗口位置、cmake 路径、默认构建目录）；
- 工程级：`projects/<P>/settings/editor.json`（布局 ini、预览相机、面板显隐）；
- 字体：见 §8.5。

## 7. 引擎侧改动清单

| 改动 | 文件 | 目的 | 风险 |
| --- | --- | --- | --- |
| `MonoBehavior` + `BasicObject` 聚合 | 新增 `objects/MonoBehavior.hpp`；`BasicObject` 增加 `behaviors_`/`onUpdate`/`onRender` | R3/R4 的生命周期、`owner()` 与调度 | 中（改基类布局与主循环） |
| `BasicObject` 生命周期虚函数 | `objects/BasicObject.hpp` | 生成类按顺序调用脚本钩子 | 低（默认空实现） |
| `Engine` 脚本生命周期 + 调度 | `Engine` 构造/析构、`Engine::update/render` | `attach/start`、`onUpdate/onRender`、`destroy/detach` | 中（改主循环与构造/析构） |
| `Mesh::sourcePath` | `properties/Mesh.hpp/.cpp` | 生成代码可记录/重放资产 | 低（加载时写入） |
| 通用原型类 | 新增 `objects/archetypes/*.hpp` | 预览用 `Group/Mesh/Camera/Light` | 低 |
| `Engine::setSceneRoot` | `Engine.hpp/.cpp` | 切换工程/重建预览时重载纹理、清网格缓存 | 中（需 `vkDeviceWaitIdle` + 重建描述符集） |
| `Engine` 渲染接缝 | `Engine.hpp/.cpp` | `window()`、`renderContext()`、`setUiOverlay()` | 低（3 个函数 + 合成 pass 内回调） |

### 7.1 渲染接缝（编辑器 UI 的前提）

```cpp
struct EngineRenderContext {
    VkInstance instance;
    VkPhysicalDevice physicalDevice;
    VkDevice device;
    std::uint32_t graphicsFamily;
    VkQueue graphicsQueue;
    VkFormat swapchainFormat;
    VkFormat depthFormat;
    VkExtent2D swapchainExtent;
    std::uint32_t swapchainImageCount;
    std::uint32_t minImageCount;    // 交换链 minImageCount，ImGui 初始化需要
    VkRenderPass uiRenderPass;      // 合成 pass：颜色 LOAD、最终 PRESENT_SRC
    std::uint32_t uiSubpass;
};

GLFWwindow* window() const;
const EngineRenderContext& renderContext() const;

using UiOverlay = void(*)(VkCommandBuffer, std::uint32_t imageIndex, const EngineRenderContext&, void*);
void setUiOverlay(UiOverlay fn, void* user);
```

调用点：`recordOitComposite` 画完全屏三角形后、`vkCmdEndRenderPass` 之前。这样 ImGui 与场景共享同一个 render pass，不增加 pass、不改同步；验证层应保持干净（ImGui 管线在该 pass 上创建，颜色格式/采样数一致，深度附件 `DONT_CARE`）。

### 7.2 预览与真实运行的区别

| 方面 | 编辑器预览 | 生成工程运行 |
| --- | --- | --- |
| 物体类 | 通用原型类 | `generated/objects/*` |
| 脚本 | 不加载 | 通过 `registerProperty` 混入并调度 |
| 相机 | 编辑器自由相机 | 场景相机（生成的类） |
| 场景来源 | `scene.json` | 生成代码构造 |
| 资源加载 | `setSceneRoot` 时重载 | 启动时正常加载 |
| 目的 | 摆位/取景/查属性 | 最终行为 |

## 8. ImGui 集成（离线）

### 8.1 依赖来源（不下载）

ImGui 不在 `3rdparty/` 缓存里，且本机 HTTPS 出网不可用。因此：

1. 由使用者把 Dear ImGui 源码（含 `backends/`）放到 `external/imgui/`；版本锁定在该目录的 `imgui.h` 的 `IMGUI_VERSION`；
2. CMake 只在 `ENGINEG_BUILD_EDITOR=ON` 且目录存在时构建编辑器；默认 OFF，现有 `test` 目标不受影响；
3. **不要**调用 `load_package(imgui ...)`，否则 configure 会尝试下载；
4. 生成器与 `engineg_codegen` 不依赖 ImGui，可以先实现、先验证。

CMake 目标形态见[项目结构 §5](project-structure.md#5-构建系统)。

### 8.2 初始化顺序

```text
Engine 构造（窗口 + instance/device/swapchain/render pass）
  → ImGui::CreateContext()
  → ImGui_ImplGlfw_InitForVulkan(window, true)
  → 编辑器创建 DescriptorPool（COMBINED_IMAGE_SAMPLER）
  → ImGui_ImplVulkan_Init({ Instance, PhysicalDevice, Device, QueueFamily, Queue,
                            DescriptorPool, RenderPass = ctx.uiRenderPass,
                            Subpass = 0, MinImageCount, ImageCount,
                            MSAASamples = VK_SAMPLE_COUNT_1_BIT })
  → 字体纹理上传（按 ImGui 版本：1.91 需 CreateFontsTexture；1.92+ 按头文件）
```

### 8.3 每帧顺序

```text
engine.update()                      // glfwPollEvents，ImGui 回调已挂上
ImGui_ImplGlfw_NewFrame(); ImGui::NewFrame()
DockSpace + 面板（读取/修改模型）
ImGui::Render() → ImDrawData*
engine.render()                      // 场景 pass + OIT + 合成 pass + UiOverlay(RenderDrawData)
```

### 8.4 停靠布局

```cpp
ImGuiID dockspace = ImGui::DockSpaceOverViewport(
    0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_PassthruCentralNode);
```

- `PassthruCentralNode`：中央节点透明，直接透出引擎渲染的预览画面——M0/M2 不需要离屏 RT 就能有视口；
- 首次运行用 `ImGui::DockBuilder*` 生成默认布局：左 Hierarchy/Assets，右 Inspector/Scripts，下 Console/Code，中央 Viewport；
- 布局保存在 `io.IniFilename`（工程 `settings/layout.ini`），提供"恢复默认布局"；
- 关闭面板不销毁面板状态。

### 8.5 字体与中文

- 优先加载 `src/editor/resources/fonts/*.ttf|otf`（由使用者自行放入，遵守字体许可）；
- 没有内置字体时回退 Windows 系统字体 `C:/Windows/Fonts/msyh.ttc`（微软雅黑，仅本机开发用，**不随仓库分发**）；
- 再失败则用 ImGui 默认字体，并在控制台警告"中文可能显示为 ?"；
- 1.91：`GetGlyphRangesChineseSimplifiedCommon()`；1.92+：动态字体按需加载，按头文件走；
- 字号随 DPI：`glfwGetWindowContentScale` → `style.ScaleAllSizes(scale)`，字体大小 `16 * scale`；`glfwSetWindowContentScaleCallback` 时重建字体图集；
- 编辑器 UI 文案先中文；生成代码注释保持 ASCII，避免源文件编码差异。

### 8.6 输入

- ImGui 捕获鼠标/键盘时，编辑器相机与快捷键让位（`io.WantCaptureMouse` / `io.WantCaptureKeyboard` / `io.WantTextInput`）；
- 视口右键拖拽：`glfwSetInputMode(window, GLFW_CURSOR_DISABLED)`，用 `io.MouseDelta` 转 yaw/pitch；松开恢复；
- 快捷键统一用 `ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)` 之类，避免与输入法冲突；
- IME：GLFW 后端只提供已提交字符，候选窗/组合串预览不支持；中文输入可输入到 ImGui 输入框，但体验有限（v2 接受）。

### 8.7 已知限制

- 关闭 ImGui multi-viewport（需要平台窗口管理，收益低）；
- 不使用 dynamic rendering（引擎是 Vulkan 1.0 + 经典 render pass）；
- ImGui 版本由 `external/imgui` 决定；升级要单独验证 `ImGui_ImplVulkan_InitInfo` 字段与字体接口；
- ImGui 管线复用引擎合成 pass：若以后给该 pass 加 MSAA 或改格式，必须同步改 ImGui 初始化。

## 9. 里程碑

| 里程碑 | 内容 | 验收 | 依赖 |
| --- | --- | --- | --- |
| M0 生成器 | `engineg_codegen`：模型、命名、模板、校验、`--check`；示例工程 `projects/demo` | 生成代码通过编译；`codegen --check` 在 CI 通过 | 无 ImGui |
| M1 引擎 behavior/接缝 | `MonoBehavior`、`BasicObject` 的 `onUpdate/onRender` 与 behavior 注册、`update(dt)`、`setSceneRoot`、渲染接缝、预览原型类 | `demo` 的 `Spin` 脚本运行时生效；预览可切换工程 | 无 ImGui |
| M2 编辑器骨架 | ImGui 宿主、停靠布局、Hierarchy/Inspector/Project/Console | 打开 `demo`、改 Transform、保存 JSON | 需 ImGui 源码 |
| M3 生成闭环 | Save → Generate → Build → Run/Stop，控制台流式输出 | 编辑器里一键构建并启动 `Demo.exe` | M0–M2 |
| M4 编辑体验 | 撤销/重做、脚本挂载 UI、新建脚本、代码预览、类名管理 | 连续编辑可撤销；挂载脚本后构建生效 | M3 |
| M5 视口增强 | 视口拾取、Gizmo、离屏 RT（可选） | 点选/拖动准确 | M4 + ImGuizmo（可选） |

M0/M1 不依赖 ImGui，是当前环境下可以先做的事；M2 起才需要手工放入 ImGui 源码。

## 10. 风险

| 风险 | 影响 | 缓解 |
| --- | --- | --- |
| 每物体一个类，物体多时编译变慢/文件多 | 构建时间上升 | 只生成声明+构造，避免模板；`generated/` 不入库；必要时按场景分目标 |
| 每个物体各自 `loadModel`，模型重复加载 | 启动慢/内存高 | 后续在引擎加 `ModelCache`（路径 → 共享几何），生成代码不变 |
| 脚本无热重载 | 改脚本必须重新编译运行 | v2 明确接受；构建是增量，通常几秒 |
| 生成类成员名与脚本成员冲突 | C++ 歧义/编译错 | 脚本保持小；生成器预留成员名（`transform/mesh/shader/...`）；文档声明 |
| 生成文件被手改后覆盖 | 工作丢失 | 文件头警告；`generated/` 加入 `.gitignore`；生成器不碰 `scriptDir/` |
| 类名随显示名变化 | 引用/文件 churn | 类名显式存 JSON；重命名物体不改类名，单独"重命名类"命令 |
| 预览与运行时不一致（脚本） | 认知偏差 | 视口角标"Preview（脚本仅在 Build & Run 生效）" |
| ImGui 源码缺失 | 编辑器无法构建 | 默认关闭编辑器目标；codegen/CLI 先行；构建报错信息给出目录要求 |
| 构建环境差异（cmake/generator） | Build 按钮失败 | 设置里可配 cmake 路径；构建前统一 configure；错误原文进控制台 |

## 11. 待确认（建议值）

1. **生成文件是否入库？** 建议不入库（`.gitignore`），构建前自动生成；若希望审查生成代码，可加 `--check` 到 CI。
2. **类名是否跟随物体重命名？** 建议不跟随；提供显式"重命名类"操作，避免文件与引用大规模变动。
3. **脚本是否允许构造参数/字段检视？** v2 建议不允许（默认构造）；字段检视需要脚本元数据/反射，放到 v3。
4. **预览是否需要跑脚本？** v2 建议不跑；若必须，需要 DLL 热加载与 ABI 设计，成本高。
5. **工程是否都放在仓库 `projects/` 下？** 建议是，这样构建树、包缓存、`assets/` 查找都简单；外部工程需要额外的资源根配置。
6. **多场景**：v2 建议一个工程一个起始场景；`Scene_*` 已按场景命名，多场景可作为后续扩展。
