# EngineG 编辑器设计（v3）

> 状态：v3 草案（2026-12-15）。取代 v2（[归档](archive/editor-design-v2.md)）。
> 配套：[项目结构设计](project-structure.md) · [生成代码规范](codegen-spec.md) · [脚本设计](script-design.md)
> 代码基线：`Engine.cpp` 6321 行；引擎已实现 3D/2D 双根、behavior 生命周期（含后序回调）、`GraphicPipe`/`Canvas`、光追开关。
> 硬约束：不下载依赖；ImGui 源码手工放入 `external/imgui/`。

## 1. 结论摘要

编辑器仍是**代码生成型**：JSON 是源，C++（每物体一个类 + 场景装配 + main）是产物。v3 的核心变化是**一个工程对应一对根**：

```text
Scene_Main
├─ Scene3D_Main   ← BasicObject 树：物体类（group/mesh/camera/light）
│    └─ Root3D
├─ Scene2D_Main   ← BasicObject2D 树：物体类（group/rect/canvas）
│    └─ Root2D
└─ GraphicPipe 成员  ← 绑定 3D 相机（GraphicPipeInputProp）与 2D Canvas（CanvasProp）

main: Engine engine(scene.root3D(), scene.root2D(), ...);
```

脚本按所在树分两类：3D 物体挂 `MonoBehavior`，2D 物体挂 `MonoBehavior2D`；编辑器内预览不跑脚本，`Build & Run` 才运行。

## 2. 当前引擎现状（设计约束）

| 现状 | 位置 | 对编辑器的影响 |
| --- | --- | --- |
| 引擎有两个根：`BasicObject*` 与 `BasicObject2D*` | `Engine.hpp` | 工程模型必须同时描述 3D 场景、2D 场景 |
| `Engine(BasicObject*, BasicObject2D*, ...)` | `Engine.hpp` | 生成 main 必须同时构造两个根 |
| 2D 对象：`Transform2D`（x/y/z/宽/高，归一化）、`Rect2DProp`、`CanvasProp` | `objects/` | 2D 层级需要自己的属性与 Inspector |
| `CanvasProp` 持 `GraphicPipe*`；相机用 `GraphicPipeInputProp` 绑定同一 pipe | `Canvas.hpp`、`GraphicPipeInputProp.hpp` | pipe 是跨两个根的独立资源，要成为一等编辑对象 |
| `GraphicPipe` 含 `imageWidth/Height`，`input()/output()` | `GraphicPipe.hpp` | pipe 需要有独立面板和校验；当前引擎尚未使用图像尺寸，仅作元数据 |
| `Canvas` 把相机视图限制到 2D 矩形并按矩形算宽高比 | `Engine::Impl::render`、`collectCanvases` | 画布矩形、z 顺序是 2D 编辑的关键 |
| `Rect2D` 在合成阶段最后绘制，始终盖在所有 Canvas 之上 | `drawUiRects` / `recordOitComposite` | 2D 的层叠规则是"Canvas 一组、Rect 一组"，不能交错 |
| `Camera` 新增 `rayTracing`、`rayTracingSupersampling` | `properties/Camera.hpp` | Inspector 要暴露；引擎按首个相机决定全局模式，混合设置要警告 |
| behavior 已实现：`MonoBehavior`/`MonoBehavior2D`、`BasicObject`/`BasicObject2D` 聚合 | `objects/` | 生成类按树选择基类，编辑器只负责挂载关系 |
| `Engine` 构造时 `attach+start`，析构时 `destroy+detach` | `Engine` 构造/析构（3D、2D 两条路径） | 预览没有 behavior 时无副作用；生成工程要保证 `Engine` 后析构 |
| `Engine::update()` / `update(dt)` 驱动 3D+2D 的 `onUpdate`/`onReversedUpdate`；`render()` 驱动 `onRender`/`onReversedRender` | `Engine.cpp` | 编辑器单线程调用；生成工程可沿用 `src/test` 的双线程 |
| `Engine::render()` 在记录 GPU 命令前释放场景锁 | `Engine::Impl::render`（`sceneLock`） | 编辑器 UI 与预览的单线程顺序安全；脚本 `onRender` 在锁内 |
| 每次 `update` 都 `glfwPollEvents()` | `Engine::Impl::update` | 编辑器不能另起线程轮询；单线程即可满足 ImGui 后端 |
| 没有 `root2D()`、`window()`、render context、资源重载接口 | `Engine.hpp` | 编辑器需要补少量公开接缝（§12） |
| 引擎按窗口全幅渲染 2D，不提供离屏视口 | `Engine.cpp` | v3 预览仍是"面板覆盖全窗口"，不是离屏视口 |

### 2.1 2D 渲染规则（编辑器必须体现）

1. `Canvas` 的矩形来自 `Transform2DProp`：`x/y` 原点（左上）、`width/height` 归一化到窗口；`position.z` 是层序。
2. 相机的宽高比来自 Canvas 矩形的实际像素尺寸；没有 Canvas 绑定的相机按全窗口渲染。
3. Canvas 按 z 排序后渲染；`Rect2D` 按 z 排序后绘制，且**全部在 Canvas 之后**（在合成 pass 里）。
4. 同一组内相同 z 的行为未定义（`Transform2D.hpp` 注释）；编辑器校验重复 z。
5. pipe 的绑定是**每次收集时**完成的：相机侧读 `GraphicPipeInputProp::pipe`，Canvas 侧读 `Canvas::pipe`；生成代码必须把两侧的指针都指向同一个 `GraphicPipe`。
6. 生成代码里的 `GraphicPipe` 必须比 `Engine` 活得久（`Scene_Main` 先于 `Engine` 声明）。

### 2.2 相机与渲染器选择

- `Camera.rayTracing` 是每相机字段，但 `Engine::Impl::render` 只用排序后第一个相机的值决定本帧模式；
- `Camera.screenPosition` 仍未参与渲染，v3 不暴露/不依赖；
- 编辑器校验：**所有相机 `rayTracing`/`rayTracingSupersampling` 必须一致**，否则警告（避免切换排序后模式跳变）。

## 3. 范围

### 3.1 v3 P0

| 能力 | 说明 |
| --- | --- |
| 工程/场景 | 新建/打开/保存工程；一个工程含一对 3D/2D 根和一个场景文件 |
| 3D 编辑 | group / mesh / camera / light；Transform、mesh.color、shader、光源、相机（含光追开关） |
| 2D 编辑 | group / rect / canvas；Transform2D、Rect2D 颜色、Canvas 与 pipe 绑定 |
| 管道 | GraphicPipe 列表：名称、图像尺寸、输入相机、输出 Canvas；一对一双向绑定 |
| 脚本 | 扫描 3D/2D 两类脚本；挂载/卸载/排序；新建脚本；脚本行为需 Build & Run |
| 预览 | Scene 模式（编辑器相机）与 Game 模式（工程相机 + 2D + 管道），不跑脚本 |
| 代码生成 | 每物体一个类（3D/2D）、Scene3D/Scene2D、Scene_Main、main |
| 构建运行 | 外部工程目录；Generate → cmake configure/build → 运行 exe → Stop |
| 编辑体验 | 撤销/重做、脏标记、控制台、代码预览、校验清单 |
| ImGui | 停靠面板、中文字体回退、输入捕获 |

### 3.2 非目标（v3）

- 运行期新增/删除 behavior、脚本热重载、在编辑器里执行脚本；
- 多场景/多工程并行编辑（一次一个工程）；多窗口；
- 离屏视口、多相机分屏编辑、3D 拾取与 Gizmo（P1）；
- 材质图、动画、资产导入器、缩略图、`.meta`/GUID（P2）；
- 工程私有资产根（v3 继续使用 EngineG 全局 `assets/`，见 §9.4）；
- 编辑器内 GUI 构建器（2D 只做数值与预览，拖拽手柄后续）。

## 4. 工程模型（真源）

### 4.1 目录

工程目录可在仓库外；编辑器只依赖 `project.engineg` 里的路径。

```text
<Project>/
├─ project.engineg
├─ scenes/main.scene.json        # 3D + 2D + pipes 同一个场景文件
├─ scripts/                      # 默认 scriptDir，可在工程外
├─ generated/                    # 生成物（.gitignore）
├─ CMakeLists.txt                # 新建时生成一次
└─ settings/layout.ini
```

`project.engineg`：

```json
{
  "format": "engineg.project",
  "version": 2,
  "name": "Demo",
  "target": "Demo",
  "window": { "width": 1600, "height": 900, "title": "Demo" },
  "startScene": "scenes/main.scene.json",
  "scriptDir": "scripts",
  "generatedDir": "generated"
}
```

- `scriptDir` 相对工程根解析，允许 `../SharedScripts` 这类工程外目录；也允许绝对路径（只写入工程 CMake，不写进生成代码）；
- `target` 为 CMake 目标名，校验 `[A-Za-z_][A-Za-z0-9_]*` 且不与 `engineg`/`engineg_editor`/`test` 等冲突；
- `version` 高于当前则拒绝打开。

### 4.2 场景文件（v2）

```json
{
  "format": "engineg.scene",
  "version": 2,
  "name": "main",
  "world3D": { "objects": [] },
  "ui2D": { "objects": [] },
  "pipes": []
}
```

对象公共字段：`id`（工程内唯一）、`name`、`parent`（各自根内为 0）、`class`（C++ 类名，显式存储）、`kind`、`scripts`（按调用顺序）。

3D `kind`：`group` / `mesh` / `camera` / `light`。

| kind | 字段 |
| --- | --- |
| `group` | `transform`（translate/rotate/scale） |
| `mesh` | `transform`、`mesh: {source, shader, color}`（属性编辑见 §6.3） |
| `camera` | `transform`、`camera: {fov, near, far, rayTracing, rayTracingSupersampling}` |
| `light` | `transform`、`light: {type, color, intensity, range}` |

2D `kind`：`group` / `rect` / `canvas`。

| kind | 字段 |
| --- | --- |
| `group` | `transform2D: {position:[x,y,z], width, height}` |
| `rect` | `transform2D`、`rect: {color:[r,g,b,a]}` |
| `canvas` | `transform2D`（pipe 绑定在 `pipes` 里，不重复存） |

`pipes`：

```json
{ "id": 1, "name": "GameView", "imageWidth": 1280, "imageHeight": 720,
  "camera": 2, "canvas": 12 }
```

- `camera` 必须是 3D 的 `camera` 对象 id；`canvas` 必须是 2D 的 `canvas` 对象 id；
- 一个相机、一个 Canvas 最多绑定一个 pipe（引擎的 `GraphicPipe*` 是单指针）；
- 生成器根据 pipes 决定是否给相机类加 `GraphicPipeInputProp`；
- Canvas 类始终有 `CanvasProp`，未绑定 pipe 时指针为空（引擎忽略该 Canvas）。

### 4.3 脚本与资产

- 3D 脚本继承 `MonoBehavior`，只能挂 3D 物体；2D 脚本继承 `MonoBehavior2D`，只能挂 2D 物体；
- `scriptDir` 一视同仁扫描，生成器按基类区分；3D/2D 同名冲突拒绝；
- 脚本规则详见[脚本设计](script-design.md)；编辑器阶段前脚本放在 `src/test/scripts/`，与仓库根 `scripts/`（Python 工具）无关；
- 资产继续使用 EngineG 的全局 `assets/`（模型、着色器、纹理）；工程内 `assets/` 是 P2。

## 5. 编辑器架构

### 5.1 宿主与模块

```text
engineg_editor (ImGui)
├─ EditorApp          单线程主循环、Engine 预览宿主
├─ ProjectSession     打开/保存/生成/构建/运行
├─ preview/           PreviewWorld（两个预览根 + 通用原型 + EditorCamera + 预览 pipes）
├─ panels/            Hierarchy3D/Hierarchy2D、Inspector、Pipes、Scripts、Project、Console、Code
├─ commands/          CommandStack + 可撤销命令
└─ build/             Process + Builder（cmake / exe）
```

编辑器是唯一同时依赖 `engineg`、`engineg_codegen`、ImGui 的目标；生成工程只依赖 `engineg`。

### 5.2 线程

- **编辑器进程：单线程**。每帧顺序：
  ```text
  engine.update(dt)      // 轮询事件 + 预览 onUpdate（预览无脚本）
  ImGui NewFrame → 面板 → ImGui::Render
  engine.render()        // 场景 + Canvas + UI Rect + UiOverlay(ImGui)
  ```
  编辑器不启动渲染线程，UI 对预览根的修改发生在 `update` 与 `render` 之间，没有并发；
- **生成工程：默认沿用 `src/test/main.cpp` 的双线程**：逻辑线程固定步长 `engine.update(fixedDelta)`，渲染线程 `engine.render()`；`Engine` 的 `sceneMutex_` 保护两边；
- 脚本回调线程：先序 `onUpdate` 在逻辑线程、`onRender` 在渲染线程、后序 `onReversedUpdate/onReversedRender` 紧随对应先序遍历之后；`onStart/onDestroy` 在构造/析构线程；详见脚本设计。

### 5.3 真源与产物

| 路径 | 所有者 | 手改 | 入库 |
| --- | --- | --- | --- |
| `project.engineg`、`scenes/*.json` | 编辑器 | 不建议 | 是 |
| `scriptDir/*.hpp/.cpp` | 用户 | **是** | 是 |
| `generated/**` | 生成器 | **否** | 否 |
| `CMakeLists.txt` | 编辑器一次性生成 | 可改 | 是 |
| `bin/<target>.exe` | 构建 | — | 否 |

## 6. 编辑器界面

### 6.1 面板

| 面板 | 职责 |
| --- | --- |
| `HierarchyPanel` | 顶部切 3D/2D 两个树；创建 group/mesh/camera/light 或 group/rect/canvas；拖拽重父级、重命名、删除、复制 |
| `InspectorPanel` | 名称/类名/Transform（或 Transform2D）/kind 属性/已挂脚本列表；`Mesh` 的 source/shader/color 与材质只读预览先做；相机包含光追开关 |
| `PipesPanel` | GraphicPipe 表格：名称、图像尺寸、输入相机（3D 相机下拉）、输出 Canvas（2D canvas 下拉）、校验状态；新建/删除 |
| `ScriptsPanel` | 扫描 `scriptDir`，按 3D/2D 分类显示；新建脚本（两类模板）、删除（被引用时拒绝） |
| `ProjectPanel` | 工程信息、Generate/Build/Run/Stop、目标名、构建状态、校验清单 |
| `ConsolePanel` | 生成器、CMake、运行进程的 stdout/stderr |
| `CodePanel` | 选中物体对应生成类/场景/`main.cpp` 的只读预览 |
| `WelcomePanel` | 新建/打开工程、最近工程 |
| `StatsPanel` | 物体数（3D/2D）、相机/Canvas/pipe 数、帧时间 |

### 6.2 选择与层级

- 对象 id 工程内唯一（3D/2D 共用 id 空间，便于管道引用与撤销）；
- 3D/2D 各自一个根（`parent == 0`），根不可删除；
- 删除对象时：先解除 pipe 引用（若为相机/Canvas）、从父 children 移除、子树一起删除（可撤销）；
- 取消 script 引用？脚本是挂载关系，删物体不影响脚本文件。

### 6.3 检视器属性

| 类型 | 可编辑 |
| --- | --- |
| 3D group/mesh/camera/light | Transform：translate/rotate/scale |
| mesh | mesh source（模型路径）、shader（`assets/shaders/*.json` 文件名）、mesh.color；材质覆盖（baseColor/反射色/金属度/粗糙度/maps）列 P1，v3 可只读 |
| camera | fov/near/far、rayTracing、rayTracingSupersampling |
| light | type/color/intensity/range |
| 2D 全部 | Transform2D：position x/y/z、width、height（归一化；显示像素换算） |
| rect | color RGBA |
| canvas | 绑定的 pipe（只读显示，从 Pipes 面板改） |
| 任意 | 脚本列表、类名（显式"重命名类"）、kind 不允许原地更改（删除重建或 P1） |

约束：

- `Mesh` 的 `sourcePath` 位于模型路径查找根（`assets/models/`），引擎在加载时自动写入；
- `shader.configFile` 只写配置文件名，索引在渲染时惰性解析；
- 相机/Canvas 的 pipe 绑定**不能**在 Inspector 直接改指针，必须在 Pipes 面板保持一对一关系。

### 6.4 Pipes 面板

- 新建 pipe：名称 + 图像尺寸（默认窗口大小）+ 可选相机/Canvas；
- 绑定修改是单步命令：解除旧绑定 → 设置新绑定；若目标已有 pipe，先解绑旧 pipe（或提示交换）；
- 一对多/多对一由校验阻止；
- `GraphicPipe` 不进入生成的"物体类"，而是 `Scene_Main` 的成员；绑定在 `Scene_Main` 构造时完成；
- 当前引擎只在收集阶段读取 input/output 指针；`imageWidth/Height` 尚未被渲染器使用，UI 标注"元数据"。

### 6.5 撤销

命令（快照式，统一作用于工程模型，应用后重建/同步预览）：

| 命令 | 快照 |
| --- | --- |
| `SetTransformCommand` | 3D 或 2D 对象的 Transform / Transform2D |
| `SetPropertyCommand` | 单个属性（mesh/camera/light/rect/transform2D 字段）前后 JSON |
| `CreateObjectCommand` / `DestroyObjectCommand` | 子树 JSON + 父/索引（含 id/class） |
| `ReparentCommand` / `RenameCommand` / `SetClassCommand` | 前后值 |
| `AttachScriptCommand` / `DetachScriptCommand` / `ReorderScriptsCommand` | 脚本名与顺序 |
| `CreatePipeCommand` / `DeletePipeCommand` / `SetPipeCommand` | 整条 pipe 记录 |

- 拖拽数值在 `IsItemDeactivatedAfterEdit` 提交一次；
- 撤销/重做不自动生成/构建；
- 保存点用 `CommandStack` 游标与 `savedIndex_` 比较。

## 7. 预览

### 7.1 两个模式

| 模式 | 内容 | 相机 |
| --- | --- | --- |
| **Scene** | 工程 3D 物体（mesh/light/group，排除工程相机）+ 编辑器自由相机 | 编辑器相机 |
| **Game** | 工程 3D 全部物体（相机按绑定进入 Canvas）+ 工程 2D 全部物体（group/rect/canvas）+ pipes | 工程相机 |

- 两个模式都**不实例化脚本**；需要脚本行为的画面只在 `Build & Run` 的独立进程里；
- Scene 模式用于摆 3D 物体；Game 模式用于看 3D/2D/管道组合与 UI 布局；
- `2D` 的 rect/canvas 在全窗口坐标系里绘制，Dock 面板会遮住部分画面；这是"全窗口预览"的已知限制，不是离屏视口；
- 视口左上角显示模式与 "Preview (scripts off)" 标识。

### 7.2 预览世界

- 编辑器启动时创建**稳定的两个根**（`Root3D`：空 `BasicObject`；`Root2D`：`Root2D`）和一个持久的 `EditorCamera`（`BasicObject + CameraProp`）；
- `Engine` 在构造时接收这两个根；之后不换根，只重建根的孩子：
  - 打开工程/切换模式/重建预览时，清空并重新创建通用原型物体、 pipes、相机/Canvas 绑定；
  - 重建后调用 `Engine::reloadSceneAssets()`（清理网格缓存、重载纹理、重建描述符集）；
- 通用原型（编辑器侧，不进引擎库）：
  - 3D：`PreviewGroup3D`、`PreviewMesh3D`（`MeshProp + ShaderProp`）、`PreviewCamera3D`（`CameraProp`，Game 模式再加 `GraphicPipeInputProp`）、`PreviewLight3D`（`LightProp`）；
  - 2D：`PreviewGroup2D`、`PreviewRect2D`（`Rect2DProp`）、`PreviewCanvas2D`（`CanvasProp`）；
  - 编辑器相机：`EditorCamera`（`BasicObject + CameraProp`）。
- Game 模式的 pipe 绑定与生成代码一致：`camera.pipe = &pipe`、`canvas.pipe = &pipe`、`pipe.imageWidth/Height`；
- Scene 模式下 2D 根为空、工程相机不加入树，避免多相机互相覆盖；
- 预览对象（含 pipes、相机）必须比 `Engine` 活得久。

### 7.3 输入与相机

- 右键拖拽视角、WASD/QE 移动、中键平移、滚轮推拉、F 聚焦（聚焦依赖 3D 选择/包围盒，P1）；
- ImGui 捕获鼠标/键盘（`io.WantCaptureMouse/Keyboard`）时编辑器相机不动；
- 编辑器相机只影响 Scene 模式；Game 模式不提供自由相机（由工程相机/pipe 决定）；
- `onRender` 不参与预览（无脚本）。

### 7.4 预览与真实运行的差异

| 方面 | 编辑器预览 | 生成工程 |
| --- | --- | --- |
| 物体类 | 通用原型 | 生成的逐物体类 |
| 脚本 | 不加载 | 按树混入并运行 |
| 双线程 | 单线程 | 逻辑线程 + 渲染线程（默认） |
| 相机 | Scene：编辑器相机；Game：工程相机 | 工程相机 |
| 资源 | `reloadSceneAssets` 重载 | 启动时加载 |

## 8. 代码生成

完整契约见[生成代码规范](codegen-spec.md)。要点：

- 3D 物体类：`class <Name> final : public BasicObject, registerProperty(...), ...`；kind 决定属性基类，pipes 决定相机是否带 `GraphicPipeInputProp`，脚本按 `MonoBehavior` 混入；
- 2D 物体类：`class <Name> final : public BasicObject2D`（2D 根使用 `Root2D`），`registerProperty(CanvasProp/Rect2DProp/脚本)`；
- 构造函数只设值和注册 behavior（`setOwner` + `registerBehavior`），不触发 `onStart`；
- 有脚本的类生成 `using` 消歧四个聚合方法（`onUpdate/onReversedUpdate/onRender/onReversedRender`），析构函数调用幂等的 `destroyBehaviors()`；
- 场景类：`Scene3D_Main`、`Scene2D_Main` 负责 `const_children` 装配；`Scene_Main` 持有两个场景 + `GraphicPipe` 成员并完成两侧绑定；
- 每个 kind 只生成一个类；同工程内 3D/2D/脚本类名唯一；
- `main.cpp` 构造 `Scene_Main`、`Engine(scene.root3D(), scene.root2D(), W, H, title)`，再运行逻辑/渲染循环；
- 生成文件头 `AUTO-GENERATED ... DO NOT EDIT`，不含时间戳/绝对路径；`generated/` 可整体重建。

## 9. 构建与运行

### 9.1 外部工程构建

工程目录可在仓库外，因此顶层 CMake 不 glob 固定目录，而是包含构建目录里由编辑器维护的清单：

```cmake
# 写入 <engineRoot>/build/projects.cmake（机器本地，绝对路径）
add_subdirectory("D:/Games/Demo" "${CMAKE_BINARY_DIR}/projects/Demo")
```

顶层 `CMakeLists.txt` 在定义 `engineg` 后：

```cmake
include("${CMAKE_BINARY_DIR}/projects.cmake" OPTIONAL)
```

流程：编辑器保存 `projects.cmake` → `cmake -S <engineRoot> -B <engineRoot>/build` → `cmake --build ... --target <target>`。修改工程清单/目标/脚本目录后必须重新 configure，编辑器每次构建前都执行 configure（1–2 秒）。

### 9.2 工程 CMakeLists

```cmake
set(DEMO_SCRIPT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/scripts")
engineg_define_project(Demo "${DEMO_SCRIPT_DIR}")
```

`engineg_define_project`（详见项目结构）负责：

- glob `generated/**/*.cpp` 与 `<scriptDir>/*.cpp`；
- include：`scriptDir`、`generated`、工程根；
- 链接 `engineg`、`Threads::Threads`（生成 main 的渲染线程需要）；
- 依赖 `shaders` 目标；`copy_package_dlls`；运行产物进入 EngineG 的 `bin/`。

### 9.3 运行

- 运行 `bin/<target>.exe`，工作目录 = EngineG 仓库根（着色器/模型/纹理的查找依赖 `assets/`）；
- 编辑器用 Job Object/进程句柄管理子进程，Stop 时连同子进程一起结束；
- 构建/运行输出按行进入 `ConsolePanel`。

### 9.4 资产

- v3 继续使用 EngineG 的全局 `assets/`：模型（`.obj/.gltf/.fbx/.egm` 等）、着色器 `.json` 配置、纹理；
- 工程内 `assets/` 暂不参与查找；若需要工程私有资产，后续增加 `Engine` 资产根配置（P2）；
- `.egm` 是自包含模型（内嵌纹理）；OBJ/glTF 通过 assimp 加载，纹理按材质相对路径查找。

## 10. 脚本（摘要）

- 3D 用 `MonoBehavior`，2D 用 `MonoBehavior2D`；两者 `owner()` 与 `engine()` 对应各自树/引擎，`engine()` 是引用；
- `onStart` 首帧前（Engine 构造）、`onDestroy` Engine 析构内；每帧先序遍历 `onUpdate/onRender`，子树之后调用 `onReversedUpdate/onReversedRender`；
- 生成类在构造里 `setOwner` + `registerBehavior`，析构里 `destroyBehaviors()` 兜底；`onStart/onDestroy` 由 Engine 统一调度；
- 脚本文件/命名/基类/线程/生命周期细节以[脚本设计](script-design.md)为准；
- 编辑器阶段前脚本位于 `src/test/scripts/`，编辑器阶段由 `scriptDir` 指向工程/外部目录。

## 11. ImGui 集成（离线）

- ImGui 源码手工放 `external/imgui/`；`ENGINEG_BUILD_EDITOR` 默认 OFF，检测不到源码就报错，不触发下载；
- 初始化顺序：预览世界根 → `Engine`（建窗口/Vulkan）→ `ImGui::CreateContext` → `ImGui_ImplGlfw_InitForVulkan` → 创建独立描述符池 → `ImGui_ImplVulkan_Init(RenderPass = 引擎合成 pass)`；
- 每帧：`engine.update(dt)` → NewFrame → 停靠面板 → `ImGui::Render` → `engine.render()` → 合成 pass 内调用 `ImGui_ImplVulkan_RenderDrawData`；
- 引擎的栅格与光追两条路径都经过合成 pass；UI 覆盖层要在两条路径的 `drawUiRects` 之后调用；
- `DockSpaceOverViewport(..., PassthruCentralNode)` 让中央区域透出预览；
- 字体：`src/editor/resources/fonts/` 优先，其次 `C:/Windows/Fonts/msyh.ttc`，再退回默认字体；不下载；
- 关闭顺序：ImGui 后端 Shutdown → 销毁描述符池 → `Engine` 析构 → 预览世界析构；
- 关闭 multi-viewport；IME/组合串预览受限（接受）。

## 12. 引擎侧改动（编辑器前提）

| 改动 | 内容 |
| --- | --- |
| 窗口/上下文接缝 | `GLFWwindow* window() const`；`EngineRenderContext`（instance/device/queue/swapchain 格式与尺寸/image count/合成 render pass/subpass）+ `renderContext()` |
| UI 覆盖层 | `setUiOverlay(fn, user)`：在合成 pass 的 `drawUiRects` 之后调用；栅格/光追两条路径都覆盖 |
| 2D 根访问 | `BasicObject2D* root2D() const`（与 `rootObject()` 对称） |
| 资源重载 | `reloadSceneAssets()`：等待空闲 → 清网格缓存 → 重建纹理/描述符集；供预览重建/切工程使用 |
| 日志（可选） | 引擎错误回调，避免编辑器只能看 stderr |

已具备、无需再改：双根构造、behavior 生命周期、`update(delta)`、`sceneMutex_`、2D 绘制、光追开关。

## 13. 里程碑

| 里程碑 | 内容 | 验收 |
| --- | --- | --- |
| M0 codegen v3 | 3D/2D 类、Scene3D/2D、Scene_Main、pipes、main；示例工程 | 生成工程可直接编译，3D+2D+Canvas 画面正确 |
| M1 引擎接缝 | window/renderContext/UiOverlay/root2D/reloadSceneAssets | 编辑器空壳能启动并叠 ImGui |
| M2 预览 | 通用原型、Scene/Game 模式切换、编辑器相机 | 打开工程可预览 3D 与 2D/Canvas |
| M3 编辑 | 面板、3D/2D 层级、Inspector、Pipes、Scripts、保存/撤销 | 从空工程搭出双根场景并保存重开 |
| M4 闭环 | 外部工程 CMake 接入、Generate/Build/Run/Stop、控制台 | 编辑器内构建并运行生成工程 |
| M5 打磨 | 校验清单、代码预览、2D 数值手柄、脚本新建、可选 Gizmo/拾取 | 见各验收 |

M0/M1 不需要 ImGui；M2 起需要手工放入 `external/imgui/`。

## 14. 风险

| 风险 | 缓解 |
| --- | --- |
| 双根/管道序列化模型复杂 | 统一对象 id、pipe 记录独立、生成器校验先行 |
| 预览与真实运行不一致（脚本/线程） | 预览标注 scripts off；Game 模式用工程相机与 pipe；Build & Run 为准 |
| 全窗口预览 + 面板遮挡 | 明确限制；离屏视口列为后续引擎工作 |
| 预览切工程需重载纹理/网格 | `reloadSceneAssets()` 接缝；等待空闲后重建 |
| 外部工程 CMake 路径 | `build/projects.cmake` 只写机器本地绝对路径；工程自身 CMakeLists 可移植 |
| 相机渲染器设置不一致 | 校验所有相机 `rayTracing` 一致并警告 |
| 2D z 重复/Canvas 未绑定 | 校验并警告；UI 显示层序 |
| 每物体一类导致编译变慢 | 生成代码最小化；`generated/` 不入库 |

## 15. 待确认（建议值）

1. **2D 预览是否需要精准视口**：v3 建议先接受全窗口预览；离屏视口/ImGui 图像放 P1。
2. **2D 是否支持拖拽手柄**：v3 先做数值编辑，手柄 P1。
3. **工程私有资产**：v3 建议继续全局 `assets/`；工程内资产放 P2。
4. **生成工程线程模型**：建议默认沿用 `src/test` 的双线程；如需单线程，可加工程选项。
5. **pipe 图像尺寸**：当前引擎未使用；保留为元数据，等渲染器接入后再定语义。
