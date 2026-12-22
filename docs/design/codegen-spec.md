# EngineG 生成代码规范（v4）

> 状态：v4 草案（2026-12-22 更新）。取代 v3（[归档](archive/codegen-spec-v3.md)）。
> 配套：[项目属性与引擎组成](project-properties.md) · [项目结构](project-structure.md) · [编辑器设计](editor-design.md) · [脚本设计](script-design.md) · [骨骼动画系统（引擎侧）](skeletal-animation-design.md)
> 本版没有 scene 概念：输入是 `data.json` + `Objects/`（物体 + 引擎状态），输出是 `Generated/`（Classes + EngineState + main）；已对接 `AnimatorProp` 与 `onInit` 生命周期。

## 1. 输入与输出

输入：

```text
<Project>/data.json                 # 项目属性：name / target / engine（graphics.window + audio）
<Project>/Objects/engine.json      # 引擎状态：roots / pipes
<Project>/Objects/<id>.json        # 每个物体一个文件
<Project>/Scripts/**/*.hpp         # 脚本（类名 = 文件名词干；编译期源码，不进运行期）
```

输出：

```text
<Project>/Generated/
├─ Classes/<Class>.hpp|.cpp        # 每个物体一个类（3D + 2D）
├─ EngineState.hpp|.cpp            # 所有物体实例、层级装配、pipe 绑定
├─ EngineProperties.hpp            # data.json.engine → EngineProperties
├─ main.cpp
└─ .manifest.json
```

不生成：`CMakeLists.txt`、`.gitignore`、脚本、资产。

## 2. 输入格式

### 2.1 根目录 `data.json`

```json
{
  "format": "engineg.data",
  "version": 2,
  "name": "Demo",
  "target": "Demo",
  "engine": {
    "graphics": {
      "window": {
        "x": null,
        "y": null,
        "width": 1600,
        "height": 900,
        "title": "Demo",
        "resizable": true
      }
    },
    "audio": {
      "pipeline": "Audio/pipeline.json",
      "masterVolume": 0.85,
      "muted": false
    }
  }
}
```

- `version` 当前为 2；v1 的顶层 `window` 读取时迁移到 `engine.graphics.window`（x/y=null、resizable=true），`engine.audio` 取默认值；保存/生成统一使用 v2；
- `engine.graphics.window`：`x`/`y` 为 null 或整数（null = 主显示器工作区居中），`width`/`height` > 0，`title` 为字符串，`resizable` 为布尔；
- `engine.audio`：`pipeline` 为相对 `Assets/` 的路径（默认 `"Audio/pipeline.json"`），`masterVolume ∈ [0,1]`，`muted` 为布尔；`pipeline.json` 描述混音图，输出总音量初值在项目属性中；
- 生成器不把项目属性散落到 `main.cpp` 的构造实参，而是生成 `EngineProperties.hpp`；细节见[项目属性与引擎组成](project-properties.md)。

### 2.2 `Objects/engine.json`（引擎状态）

```json
{
  "format": "engineg.engine",
  "version": 1,
  "roots": { "world3D": 1, "ui2D": 2 },
  "pipes": [
    { "id": 1 }
  ],
  "propertyPipes": [
    { "id": 2, "sourceObject": 4, "sourcePort": "actualWidth",
      "targetObject": 3, "targetPort": "targetWidth" },
    { "id": 3, "sourceObject": 4, "sourcePort": "actualHeight",
      "targetObject": 3, "targetPort": "targetHeight" }
  ]
}
```

- `data.json` 接受 `version` 1（自动迁移）与 2，高于 2 拒绝；`Objects/engine.json` 高于 1 拒绝；
- `roots.world3D` / `roots.ui2D` 必须指向对应世界的根物体；
- `pipes` 只定义图像 `GraphicPipe`（id）；图像管道没有固定尺寸，**没有名字、不存相机/Canvas 绑定**；
- `propertyPipes` 定义整数属性管道（id、源物体/端口、目标物体/端口）；当前用于把 Canvas 的实际宽高送到相机的目标宽高；
- `pipelineTools` / `pipelineLinks` 可选，定义图像工具与固定输入源节点及其类型化连线；工具节点使用负 id，连线可引用物体 id 或工具 id；
- 绑定存在物体 props 上：3D camera 的 `props.graphicPipeInput.pipe`、2D canvas 的 `props.canvas.pipe` 指向 `pipes[].id`；
- 每个相机/Canvas 最多一个 pipe；每个 pipe 最多被一个相机和一个 Canvas 引用（GraphicPipe 单 input/output）。

### 2.3 `Objects/<id>.json`

公共字段：`id`（与文件名一致、工程内唯一）、`name`、`class`（物品类名，必须保留）、`world`（`3d`/`2d`）、`parent`、`children`（顺序）、`props`（属性对象）、`behavior`（脚本路径数组，顺序）。

```json
{
  "id": 3,
  "name": "Table",
  "class": "Table",
  "world": "3d",
  "parent": 1,
  "children": [],
  "transform": { "translate": [0, 0, 0], "rotate": [0, 0, 0, 1], "scale": [1, 1, 1] },
  "props": {
    "mesh": { "source": "table_scene/table_scene.egm", "color": [1, 1, 1] },
    "shader": { "config": "mesh.json" }
  },
  "behavior": ["Scripts/Spin"]
}
```

**没有 `kind`。** 物体能力完全由 `props` 决定，可以同时有多个：

| props 键 | 世界 | C++ 属性 | 字段 |
| --- | --- | --- | --- |
| `mesh` | 3D | `MeshProp` | `source`（相对 `Assets/Models/`）、`color:[r,g,b]` |
| `shader` | 3D | `ShaderProp` | `config`（相对 `Assets/Shaders/`） |
| `camera` | 3D | `CameraProp` | `fov, near, far, rayTracing, rayTracingSupersampling, raytracingShader, skyboxMode, skybox, skyboxTime, skyboxVariant, clearColor`（超采样为正整数，1=关闭，2=2×2；`raytracingShader` 可省略，空=内置 `rt.comp`，否则是 `Assets/Shaders/` 下含 `shader` 计算 spv 字段的 JSON；`skyboxMode` 为 `solidColor`/`cubemap`/`shader`，`skybox` 相对 `Assets/Skyboxes/`，`skyboxTime`/`skyboxVariant` 为有符号 32 位整数，`clearColor` 为 RGBA） |
| `light` | 3D | `LightProp` | `type, color, intensity, range` |
| `graphicPipeInput` | 3D | `GraphicPipeInputProp` | `pipe`（pipe id） |
| `animator` | 3D | `AnimatorProp` | `clip, speed, loop, autoplay`（默认 `""/1.0f/true/true`） |
| `rect` | 2D | `Rect2DProp` | `color:[r,g,b,a]` |
| `canvas` | 2D | `CanvasProp` | `pipe`（pipe id） |

- `transform`（3D）/`transform2D`（2D）不是 props，是物体固有字段（由 `BasicObject`/`BasicObject2D` 的 Transform 基类提供）；
- 任何 props 或 behavior 组合都允许（生成时按固定顺序组合基类）；`graphicPipeInput` 没有 `camera`、`animator` 没有 `mesh`、`mesh` 没有 `shader` 等组合一般无效，生成器警告；
- `behavior` 是工程相对脚本路径数组：每项是根目录 `Scripts/` 下的头文件词干（不带扩展名或 `.hpp`，编辑器存不带扩展名），例如 `"Scripts/CameraOrbit"`；对应 `<path>.hpp` 与 `<path>.cpp` 必须存在，类名 = 文件名；
- `props.mesh.source` 支持 `.egm` 与非 egm（glTF/GLB、FBX、OBJ、PMX/PMD 等）；`props.mesh.source` 相对 `Assets/Models/`；骨骼/蒙皮/动画当前由 Assimp 路径支持，`.egm` 骨骼/动画块尚未实现；
- `props.animator`：`clip` 可为空（静止姿态）；非空 clip 对应模型内嵌片段，可能由脚本 `onInit` 注入；`speed` 是 float（负值倒放）；`loop/autoplay` 是 bool；生成器不自动选第一个 clip；
- 图像 pipe 绑定：`props.graphicPipeInput.pipe`（相机）与 `props.canvas.pipe`（Canvas）引用 `engine.json.pipes[].id`。每个 pipe 最多一个相机输入和一个 Canvas 输出；
- 相机 IO 的 `targetWidth` / `targetHeight` 是必需输入，通过 `propertyPipes` 从 Canvas 的 `actualWidth` / `actualHeight` 属性输出接入；未连接时校验报错。

## 3. 命名

1. 物体类名来自 `class` 字段；必须为合法标识符，工程内唯一（含脚本与生成的 `EngineState`）、非保留名；
2. 根物体类：3D 根继承 `BasicObject`，2D 根继承 `Root2D`；其余 3D 继承 `BasicObject`，2D 继承 `BasicObject2D`；
3. `EngineState` 成员名 = 类名 lowerCamel + `_`；冲突/关键字时追加后缀；3D/2D 根成员在 `root3D()`/`root2D()` 中返回；
4. 生成文件路径：`Generated/Classes/<Class>.hpp|.cpp`；
5. 保留名（大小写不敏感）：C++ 关键字 + `EngineState` + 引擎公开类型：

```text
Engine BasicObject BasicObject2D Transform TransformProp Transform2D Transform2DProp
Mesh MeshProp Camera CameraProp Light LightProp Shader ShaderProp
MonoBehavior MonoBehavior2D Canvas CanvasProp Canvas2D Root2D GraphicPipe
GraphicPipeInputProp Rect2DProp AnimatorProp Face SubMesh MeshMaterial MeshTexture AlphaMode LightType
```

6. behavior 路径规则见[脚本设计](script-design.md)：`behavior` 数组项为工程相对头文件词干（如 `Scripts/CameraOrbit`），类名 = 文件名；生成类写 `#include "<path>.hpp"`，工程根加入 include path。

## 4. 模板

文件头：

```cpp
// AUTO-GENERATED by engineg_codegen. DO NOT EDIT.
// Source: Objects/<id>.json
```

仅写工程相对路径，不写盘符/绝对路径；UTF-8 无 BOM、LF、4 空格。

### 4.1 3D 物体类

`mesh + Spin`：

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
```

```cpp
Table::Table() {
    transform.translate = {0.0, 0.0, 0.0};
    transform.rotate = {0.0, 0.0, 0.0, 1.0};
    transform.scale = {1.0, 1.0, 1.0};

    mesh.sourcePath = "table_scene/table_scene.egm";
    mesh.loadModel(mesh.sourcePath);
    mesh.color = {1.0, 1.0, 1.0};

    shader.configFile = "mesh.json";

    Spin* spin = static_cast<Spin*>(this);
    spin->setOwner(this);
    registerBehavior(spin);
}

Table::~Table() {
    destroyBehaviors();
}
```

带 `animator` 的网格（模型可含骨骼/蒙皮/动画；`mesh.source` 也可为非 egm，如 `.glb`）：

```cpp
class Character final :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp),
    registerProperty(AnimatorProp)
{
public:
    Character();
};
```

```cpp
Character::Character() {
    mesh.sourcePath = "character/character.glb";
    mesh.loadModel(mesh.sourcePath);
    mesh.color = {1.0, 1.0, 1.0};
    shader.configFile = "mesh.json";

    clip = "Walk";
    speed = 1.0f;
    loop = true;
    autoplay = true;
}
```

- 有 `animator` 才包含 `<engine/objects/properties/AnimatorProp.hpp>` 与 `registerProperty(AnimatorProp)`；没有时不生成该属性；
- `AnimatorProp` 作为基类混入，生成构造函数中直接给 `clip/speed/loop/autoplay` 赋值（没有 `animator.` 前缀）；
- 生成代码只写 `clip/speed/loop/autoplay` 四个控制字段，字段缺省值 `""/1.0f/true/true`；不写 `time()/duration()/playing()/finished()` 等运行态（只读）；
- 动画是引擎属性：`Engine::update` 在**该物体 behavior 的 `onUpdate` 之后、子物体之前**推进动画并更新 palette；`onInit`/`onStart`/构造函数中的设置首次动画步生效，`onReversedUpdate`/`onRender` 中的修改下一步生效；脚本可通过 `dynamic_cast<AnimatorProp*>(owner())` 控制播放（`play/pause/stop/seek` 命令下一动画步消费）；
- clip 切换直接重置时间、无交叉淡化；根运动不提取；`clip` 为空或不存在时回退静止姿态；模型无骨骼时 `AnimatorProp` 告警并跳过；
- 骨骼/蒙皮/动画 clip 由引擎从模型加载；默认 shader（`mesh.json`）带 `skinVertex: mesh_skin.vert.spv`，覆盖光栅 GPU 蒙皮、OIT 与光追 CPU 蒙皮；自定义 shader 需在配置中声明 `skinVertex`，否则蒙皮网格回退绑定姿态并告警；
- 当前只支持模型内嵌动画片段、LBS（每顶点影响不设上限）；外部动画文件、混合树/状态机、IK、morph、重定向后续再做；

相机（物体 props 含 `graphicPipeInput` 时增加 `GraphicPipeInputProp`）：

```cpp
class MainCamera final :
    public BasicObject,
    registerProperty(CameraProp),
    registerProperty(GraphicPipeInputProp),
    registerProperty(CameraOrbit)
{
public:
    using BasicObject::onUpdate;
    using BasicObject::onReversedUpdate;
    using BasicObject::onRender;
    using BasicObject::onReversedRender;

    MainCamera();
    ~MainCamera() override;
};
```

```cpp
MainCamera::MainCamera() {
    transform.translate = {2.4, 2.1, 3.6};
    transform.rotate = {0.0, 0.0, 0.0, 1.0};
    transform.scale = {1.0, 1.0, 1.0};

    camera.fov = 1.0471975511965976;
    camera.nearPlane = 0.1;
    camera.farPlane = 1000.0;
    camera.rayTracing = false;
    camera.rayTracingSupersampling = 1;
    // 仅当 raytracingShader 非空时生成：
    camera.raytracingShader = "rt_custom.json";
    camera.skyboxMode = SkyboxMode::Cubemap;
    camera.skybox = "studio/studio.json";
    camera.skyboxTime = 1234;
    camera.skyboxVariant = 3;
    camera.clearColor = Vec4{0.04, 0.05, 0.08, 1};

    // camera.pipe 由 EngineState 构造时绑定
    CameraOrbit* cameraOrbit = static_cast<CameraOrbit*>(this);
    cameraOrbit->setOwner(this);
    registerBehavior(cameraOrbit);
}
```

- 基类顺序：`BasicObject`/`Root2D` → 按固定顺序的 props 基类（`mesh`→`MeshProp`，`shader`→`ShaderProp`，`camera`→`CameraProp`，`light`→`LightProp`，`graphicPipeInput`→`GraphicPipeInputProp`，`animator`→`AnimatorProp`）→ 按 `behavior` 数组顺序的 behavior；
- 没有 `kind`；物体类名由 `class` 决定，2D 根类继承 `Root2D`，其余 3D 继承 `BasicObject`、2D 继承 `BasicObject2D`；无 props 的物体是空节点；
- 只有 `behavior` 非空才生成四个 `using` 与析构函数；无 behavior 不生成 behavior 相关代码；`onInit` 不是聚合方法，生成类无需为它生成 `using`，脚本可自行 override；

### 4.2 2D 物体类

`rect + UiHover`：

```cpp
class Panel final :
    public BasicObject2D,
    registerProperty(Rect2DProp),
    registerProperty(UiHover)
{
public:
    using BasicObject2D::onUpdate;
    using BasicObject2D::onReversedUpdate;
    using BasicObject2D::onRender;
    using BasicObject2D::onReversedRender;

    Panel();
    ~Panel() override;
};
```

```cpp
Panel::Panel() {
    transform2D.position = {0.62, 0.10, 1.0};
    transform2D.width = 0.28;
    transform2D.height = 0.28;

    color = {0.95, 0.55, 0.15, 0.85};

    UiHover* uiHover = static_cast<UiHover*>(this);
    uiHover->setOwner(this);
    registerBehavior(uiHover);
}
```

Canvas：

```cpp
class GameCanvas final :
    public BasicObject2D,
    registerProperty(CanvasProp)
{
    // canvas.pipe 由 EngineState 绑定
};
```

- 2D 根类继承 `Root2D`；其余继承 `BasicObject2D`；
- props 基类：`rect` = `Rect2DProp`；`canvas` = `CanvasProp`；
- 脚本只能是 `MonoBehavior2D` 派生；
- 有脚本才生成四个 `using` 与析构函数；`onInit` 不需生成。

### 4.3 `EngineState`

```cpp
class EngineState {
public:
    EngineState();

    BasicObject* root3D() { return &root3D_; }
    BasicObject2D* root2D() { return &root2D_; }

private:
    Root3D root3D_;
    MainCamera mainCamera_;
    Sun sun_;
    Table table_;
    Root2D root2D_;
    GameCanvas gameCanvas_;
    Panel panel_;
    GraphicPipe pipe1_;
};
```

```cpp
EngineState::EngineState() {
    // 3D 层级
    root3D_.const_children.push_back(&mainCamera_);
    root3D_.const_children.push_back(&sun_);
    root3D_.const_children.push_back(&table_);

    // 2D 层级
    root2D_.const_children.push_back(&gameCanvas_);
    root2D_.const_children.push_back(&panel_);

    // pipes
    mainCamera_.pipe = &pipe1_;
    gameCanvas_.gameCanvas.pipe = &pipe1_;
}
```

- 成员顺序：3D 根 DFS 先序 → 2D 根 DFS 先序 → pipes（`engine.json` 顺序）；
- 成员名由类名 lowerCamel 生成；根类名示例为 `Root3D` / `Root2D`；
- `const_children` 按 `children` 数组顺序装配；
- 绑定方向：相机/Canvas 的 props 中 `graphicPipeInput.pipe` / `canvas.pipe` 指向 pipe id；EngineState 按此查找对应 `pipe<id>_` 成员并赋 `GraphicPipeInputProp::pipe` / `CanvasProp::canvas.pipe`；
- 没有 `pipe` 的相机不加 `GraphicPipeInputProp`，没有 `pipe` 的 Canvas 不写指针赋值；
- `EngineState::pipelineMappingGraph()` 生成与编辑器相同的类型化映射图（图像 + 整数管道）；`main.cpp` 在创建 `Engine` 后调用 `engine.setPipelineMappingGraph(...)`，编辑器内运行时通过动态库的 `engineg_runtime_configure_pipeline` 导出完成同样的事。
- 没有 `Scene`/`Scene_Main` 类。

### 4.4 `main.cpp`

```cpp
#include "EngineProperties.hpp"
#include "EngineState.hpp"

#include <engine/Engine.hpp>
#include <engine/AssetRoot.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <thread>

#ifdef _WIN32
#include <windows.h>

namespace {

std::filesystem::path executablePath() {
    wchar_t buffer[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);

    if (length == 0 || length == MAX_PATH) {
        throw std::runtime_error("Executable path is unavailable");
    }

    return std::filesystem::path(buffer);
}

} // namespace
#endif

namespace {

std::atomic<bool> stopRequested{false};
std::atomic<bool> renderFailed{false};
std::exception_ptr renderError;

void logicFrameLoop(Engine& engine) {
    constexpr double fixedDelta = 1.0 / 60.0;
    constexpr int maxCatchUpSteps = 8;

    auto previous = std::chrono::steady_clock::now();
    double accumulator = 0.0;

    while (!engine.shouldClose()) {
        if (renderFailed.load(std::memory_order_acquire)) {
            break;
        }

        const auto now = std::chrono::steady_clock::now();
        double frameSeconds = std::min(
            std::chrono::duration<double>(now - previous).count(), 0.25);
        previous = now;
        accumulator += frameSeconds;

        int steps = 0;
        while (accumulator >= fixedDelta && steps < maxCatchUpSteps) {
            engine.update(fixedDelta);
            accumulator -= fixedDelta;
            ++steps;
        }
        if (steps == maxCatchUpSteps) {
            accumulator = 0.0;
        }

        std::this_thread::sleep_for(
            std::chrono::duration<double>(std::max(0.0, fixedDelta - accumulator)));
    }
}

void renderFrameLoop(Engine& engine) {
    try {
        while (!engine.shouldClose() &&
               !stopRequested.load(std::memory_order_acquire)) {
            engine.render();
        }
    } catch (...) {
        renderError = std::current_exception();
        renderFailed.store(true, std::memory_order_release);
    }
}

} // namespace

int main() {
    try {
        const std::filesystem::path projectRoot =
            executablePath().parent_path().parent_path();

        engineg::setAssetRoot(projectRoot / "Assets");

        EngineState state;
        Engine engine(state.root3D(), state.root2D(), projectEngineProperties());

        std::thread renderThread(renderFrameLoop, std::ref(engine));

        std::exception_ptr logicError;
        try {
            logicFrameLoop(engine);
        } catch (...) {
            logicError = std::current_exception();
        }

        stopRequested.store(true, std::memory_order_release);
        renderThread.join();

        if (logicError != nullptr) {
            std::rethrow_exception(logicError);
        }
        if (renderError != nullptr) {
            std::rethrow_exception(renderError);
        }
    } catch (const std::exception& exception) {
        std::fprintf(stderr, "Demo: %s\n", exception.what());
        return 1;
    }

    return 0;
}
```

- 初始窗口位置/尺寸/标题/可调整大小来自 `data.json.engine.graphics.window`，初始音频配置来自 `data.json.engine.audio`；它们由生成的 `projectEngineProperties()` 传入 `Engine`，由图像部分与音频部分分别消费；
- `x`/`y` 为 `null` 时由图像部分在主显示器工作区内居中；`masterVolume`/`muted` 是启动默认值，运行期可通过 `engine.audio()` 修改但不回写工程；
- 资产根 = `<exe 所在 Bin 的父目录>/Assets`；设置后再构造 `EngineState`（模型的 `loadModel` 需要它）；
- `EngineState` 必须先于 `Engine` 声明（Engine 先析构，触发 behavior 的 `onDestroy`）；
- 逻辑线程固定 1/60，渲染线程 `render()`；异常处理同 `src/test/main.cpp`；
- 需要 `Threads::Threads`，并链接 SDK 的 `engineg.dll`（MinGW 可直接把 DLL 作为链接输入；SDK 不提供导入库）；

### 4.5 `EngineProperties.hpp`

由 `data.json.engine` 生成、由 `main.cpp` 包含的只读配置头（完全由生成器重建）：

```cpp
#pragma once

#include <engine/EngineProperties.hpp>

inline EngineProperties projectEngineProperties() {
    EngineProperties properties;
    properties.graphics.window.x = std::nullopt;   // 或整数桌面坐标
    properties.graphics.window.y = std::nullopt;
    properties.graphics.window.width = 1600;
    properties.graphics.window.height = 900;
    properties.graphics.window.title = "Demo";
    properties.graphics.window.resizable = true;
    properties.audio.pipeline = "Audio/pipeline.json";
    properties.audio.masterVolume = 0.85f;
    properties.audio.muted = false;
    return properties;
}
```

- `EngineProperties` 定义在 SDK 公共头 `<engine/EngineProperties.hpp>`；生成头只填值，不重复声明结构体；
- `Engine` 构造签名扩展为 `Engine(BasicObject* root3D, BasicObject2D* root2D, const EngineProperties& properties)`；旧的宽高/标题构造作为过渡重载保留给样例与编辑器预览；
- 字段、默认值、v1 迁移与 `Engine` 两部件结构以[项目属性与引擎组成](project-properties.md)为准；

## 5. 再生成策略

1. 读取并完整校验 `Objects/`（失败不写盘）；
2. 生成全部文件到内存；
3. 写 `Generated/**`：每个文件 `.tmp` → 替换；重建后按 `.manifest.json` 删除旧类文件（物体改名/删除/换类）；
4. `.manifest.json` 记录 `generator`、`version=1`、文件列表（相对 `Generated/`）；
5. 生成器永不写 `Objects/`、`Assets/`、`CMakeLists.txt`、`.gitignore`；
6. `--check` 模式只比较，不写盘。

## 6. 校验

| 情况 | 处理 |
| --- | --- |
| `data.json` / `Objects/engine.json` 缺失/格式/版本过高 | 拒绝；`data.json` 接受 v1（迁移）与 v2，更高版本拒绝 |
| `engine.graphics.window` 的 `width/height <= 0`、`x/y` 不是整数或 null、`resizable` 不是布尔 | 拒绝 |
| `engine.audio.pipeline` 为绝对路径或逃出 `Assets/`；`masterVolume` 不在 `[0,1]`；`muted` 不是布尔 | 拒绝 |
| `engine.audio.pipeline` 指向的管线文件缺失/不可读/无法映射到 OpenAL EFX | 缺失给警告（运行期回退内置管线）；存在但非法时校验报错 |
| `Objects` 文件 id 与文件名不符、缺字段 | 拒绝 |
| 根 id 不存在/不是根/多个根/不可达物体 | 拒绝 |
| `parent`/`children` 不一致、成环 | 拒绝 |
| `world` 与 props 不匹配（如 3D 物体出现 `rect`/`canvas`，2D 出现 `mesh`/`camera`）；未知 props 键 | 拒绝 |
| 类名非法/保留/重复（含脚本、`EngineState`） | 拒绝 |
| `mesh` 缺 `source`；`camera` 参数非法；`light` 字段缺失；`shader` 缺 `config` | 拒绝 |
| `animator` 所在物体没有 `mesh` prop | 警告（引擎告警一次并跳过） |
| `animator.clip` 非空但模型无对应 clip；模型无骨骼/动画；`.egm` 使用 `animator` | 警告（clip 可能由脚本 `onInit` 注入；引擎静止回退；`.egm` 骨骼/动画尚未实现） |
| `props` 里出现未知键、`props` 不是对象、`behavior` 不是路径数组 | 拒绝 |
| 蒙皮网格使用的 shader 缺少可用的 `skinVertex` | 警告（默认 shader 含蒙皮变体；否则回退绑定姿态） |
| 2D `width/height <= 0`；rect 缺 color | 拒绝 |
| `props.graphicPipeInput.pipe` / `props.canvas.pipe` 指向不存在的 pipe；同一 pipe 被多个相机或多个 Canvas 引用 | 拒绝 |
| Canvas 的 `image` 输入、相机的 `targetWidth`/`targetHeight` 输入未连接 | 拒绝 |
| `propertyPipes` 指向不存在的物体/端口，或端口类型不匹配；同一端口被多根管道连接；动态 image 连接有环 | 拒绝 |
| `graphicPipeInput` 所在物体没有 `camera` prop；`canvas` prop 所在物体不是 2D | 拒绝/警告（见上） |
| behavior 路径对应脚本不存在/类名不匹配/基类与 world 不符/重复挂载/不在 `Scripts/` 下 | 拒绝 |
| `mesh` 没有 `shader` prop | 警告（引擎不会渲染网格） |
| 物体挂多个重复脚本、大小写重名 | 拒绝 |
| `rayTracingSupersampling` 不是 ≥1 的整数 | 拒绝 |
| 相机 `raytracingShader` 配置不存在、不是 JSON、缺少 `shader` 字段或计算 spv 不存在 | 警告 |
| `skyboxMode` 不是已知值；`skyboxTime`/`skyboxVariant` 不是 int32；`clearColor` 不是四个有限数；`clearColor.a` 不在 `[0,1]`；`skybox` 是绝对路径或逃出 `Assets/Skyboxes/` | 拒绝 |
| `cubemap`/`shader` 模式下 `skybox` 为空；JSON 不存在/不可读/格式不匹配；cubemap 面路径无效或非空但缺失；shader JSON 缺少 `fragment` 或引用的 SPV 缺失 | 警告（渲染器回退） |
| 相机没有 `graphicPipeInput`/pipe 为空 / Canvas 没有 `canvas.pipe` | 警告 |
| 2D 同一组（rect / canvas）z 重复 | 警告（行为未定义） |
| 无 3D camera | 警告（引擎默认相机） |
| 灯光 > 8、纹理 > 16 | 警告（引擎上限） |
| 模型/shader 文件不存在 | 警告（构建/运行可能失败） |
| `Assets/Images` 为空/不存在 | 不出错；生成器只用 `Scripts/`，不读取 Images |
| `pipes` 旧版 `imageWidth/imageHeight` | 读取时接受并忽略；图像大小由 Canvas/相机端口在运行时决定 |

## 7. 与引擎/SDK 的契约

| 生成代码依赖 | 提供者 |
| --- | --- |
| 引擎公共头（`<engine/...>`）、`EngineG::engineg` 导入目标 | 编辑器自带 SDK（`engineg.dll`） |
| `BasicObject`/`BasicObject2D`/`Root2D`、属性类型、`MonoBehavior`/`MonoBehavior2D`、`GraphicPipe`/`Canvas` | engineg.dll（已 SHARED；导出/SDK 打包待完成） |
| `onReversedUpdate/onReversedRender` 四个聚合方法与 `using` 消歧 | 已有 |
| `onInit` + 六钩子 behavior 生命周期（含后序回调） | 已有（`onInit` 在窗口/Vulkan 创建前） |
| `AnimatorProp`、`Skeleton`、`Mesh` 骨骼/影响/clip、`AnimationRuntime`、光栅/光追蒙皮 | 已有（Assimp 路径）；`.egm` 骨骼/动画待实现 |
| `EngineProperties`/`EngineWindowProperties`/`EngineGraphicsProperties`/`EngineAudioProperties`（`<engine/EngineProperties.hpp>`） | 规划新增（见[项目属性与引擎组成](project-properties.md)） |
| `Engine(BasicObject*, BasicObject2D*, const EngineProperties&)`、`properties()`、`graphics()`、`audio()`、`update(dt)`、`render()` | 构造与两部件接口规划新增；旧的 `(w,h,title)` 构造保留为过渡重载 |
| `engineg::setAssetRoot(path)` | 新增（SDK 导出的自由函数） |
| 工具链一致：C++17、同一 MinGW 运行库、engineg.dll 与生成工程 ABI 匹配 | SDK `toolchain.json` |

生成工程用 `find_package(EngineG CONFIG REQUIRED)` + `engineg_add_project(Demo)`；不访问 EngineG 源码树。

## 8. 示例

根目录 `data.json`：`name=Demo, target=Demo`，`engine.graphics.window` 默认 1600x900、位置居中、可调整大小，`engine.audio` 使用默认管线与音量/静音。

`Objects/`：

```text
Objects/
├─ engine.json       # roots{world3D:1, ui2D:2}, pipes[{id:1, ...}]
├─ 1.json            # Root3D（group）
├─ 2.json            # Root2D（group）
├─ 3.json            # MainCamera（camera, script CameraOrbit）
├─ 4.json            # Sun（light）
├─ 5.json            # Table（mesh, script Spin）
├─ 6.json            # GameCanvas（props.canvas.pipe=1）
└─ 7.json            # Panel（rect, script UiHover）
```

输出：

```text
Generated/
├─ Classes/Root3D.hpp|.cpp
├─ Classes/Root2D.hpp|.cpp
├─ Classes/MainCamera.hpp|.cpp
├─ Classes/Sun.hpp|.cpp
├─ Classes/Table.hpp|.cpp
├─ Classes/GameCanvas.hpp|.cpp
├─ Classes/Panel.hpp|.cpp
├─ EngineState.hpp|.cpp
├─ EngineProperties.hpp
├─ main.cpp
└─ .manifest.json
```

## 9. 扩展点（不在 v4）

- 生成代码单线程选项；
- 图片资产属性（`Assets/Images` 的引擎侧消费）；
- 代码生成对 `Objects` 文件变更的增量输出（当前全量重写）；
- 通过 SDK 版本协商的 ABI 检查/运行时版本查询。
