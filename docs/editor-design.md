# EngineG 编辑器设计（v4）

> 状态：v4 草案（2026-12-15）。取代 v3（[归档](archive/editor-design-v3.md)）。
> 配套：[项目结构](project-structure.md) · [生成代码规范](codegen-spec.md) · [脚本设计](script-design.md)
> 本版变化：**没有 scene 概念**；物体与引擎状态在 `Objects/`；`Assets/Scripts` 放脚本；`Generated/` 是生成的类与 `EngineState`；编辑器发行版自带 `engineg.dll` SDK；支持工程 zip 导出/导入。

## 1. 结论摘要

编辑器仍是**代码生成型**，工程由三块组成：

```text
Objects/                 # 真源：engine.json（引擎状态）+ <id>.json（物体）
data.json                # 工程属性：name / target / window
Assets/                  # Images / Scripts / Models / Shaders / ...
        │  编辑器编辑
        ▼
Generated/               # Classes/<Class>.cpp + EngineState.cpp + main.cpp
        ▼  SDK（engineg.dll）编译
Bin/                     # Demo.exe + engineg.dll + 运行期 DLL
```

- 没有 Scene、没有 scene 文件、没有 `Scene_Main`；所有物体与引擎状态（roots、pipes）都在 `Objects/`，工程属性（name/target/window）在根 `data.json`；
- 每个物体生成一个类（3D `BasicObject` / 2D `BasicObject2D`），`EngineState` 持有全部物体实例与 `GraphicPipe`；
- 脚本在 `Assets/Scripts`，3D 继承 `MonoBehavior`、2D 继承 `MonoBehavior2D`；
- 模型支持 `.egm` 与**非 egm** 导入（glTF/FBX/OBJ/PMX…）；骨骼/蒙皮/动画作为 v4 设计的一部分（`AnimatorProp`、蒙皮渲染，实现分阶段）；
- 编辑器预览不跑脚本，`Build & Run` 运行 `Bin/<target>.exe`；
- 工程不依赖 EngineG 源码树，使用编辑器随附 SDK 编译；支持 `.engineg.zip` 导出；导入总是新建工程到新文件夹；
- 编辑器**默认不打开任何工程**，启动显示 Welcome；无工程时构建/预览/运行禁用。

## 2. 当前引擎现状（设计约束）

| 现状 | 对编辑器的影响 |
| --- | --- |
| `Engine` 接收 3D 根与 2D 根；`BasicObject`/`BasicObject2D` 两个对象基类 | 工程需要 3D、2D 各一个根；物体按 world 分两类生成 |
| 2D：`Transform2D`、`Rect2DProp`、`CanvasProp`；`GraphicPipe` 绑定 3D 相机与 2D Canvas | Objects 里记录物体；EngineState 生成 pipe 成员与绑定；编辑器需要 Pipes 面板 |
| 一个 pipe 的输入/输出各只有一个；Canvas 的 z 只与 Canvas 比较、Rect 的 z 只与 Rect 比较，Rect 始终盖在 Canvas 上 | 校验一对一、重复 z、未绑定 pipe |
| 相机 `rayTracing`/`rayTracingSupersampling` 为每相机字段（超采样为**正整数**：1=关闭，2=2×2）；引擎用排序后首个相机决定本帧模式 | 校验相机设置一致，超采样必须为 ≥1 的整数 |
| `MonoBehavior`/`MonoBehavior2D` 已实现 `onStart/onUpdate/onReversedUpdate/onRender/onReversedRender/onDestroy`；Engine 拥有 attach/start/destroy/detach | 生成类只注册 behavior；脚本在首帧前 `onStart`、Engine 析构内 `onDestroy` |
| `Engine::update(dt)` 锁 `sceneMutex_` 并驱动 3D+2D；`render()` 锁内执行 `onRender`/收集后释放 | 编辑器单线程；生成工程沿用 `src/test/main.cpp` 双线程 |
| 引擎当前静态库 `engineg`；资源查找从 cwd 向上找 `assets/...` | 需改为共享库导出 + SDK；需要资产根设置（`Assets/`） |
| `ModelLoader` 支持 `.egm` 与 assimp 非 egm 模型，但 `Mesh` 尚无骨骼/蒙皮/动画数据 | 需增加骨骼、蒙皮与动画片段加载；`AnimatorProp` 与蒙皮渲染待设计实现 |
| Engine 尚无 window/renderContext/UiOverlay/root2D/资产重载接口 | 编辑器要补接缝（§12） |
| `Engine` 没有公开 `updateScene`/加锁接口 | 脚本不能从旁路线程改物体树；Editor 单线程，无并发 |
| 仓库根 `scripts/` 为 Python；`src/test/scripts/` 为编辑器前脚本 | 工程脚本固定 `Assets/Scripts/` |

## 3. 工程模型（真源）

- 工程根判据：`data.json` 与 `Objects/engine.json` 存在；
- **没有 scene 概念**：没有 scene 文件、没有 Scene 类、没有场景切换；工程 = 一组物体 + 引擎状态；
- 根 `data.json`：`format/version/name/target/window`，格式版本 1；
- `Objects/engine.json`：`format/version/roots{world3D,ui2D}/pipes[]`，格式版本 1；`pipes` 只定义 pipe 资源（id、尺寸，**没有名字**），**不存绑定**；
- `Objects/<id>.json`：`id/name/class/world/parent/children/transform/transform2D/props/behavior`；
- `roots` 指向 3D、2D 各一个根物体；`children` 决定顺序；根 `parent=0`；
- **没有 `kind`**：`props` 是属性对象（`mesh/shader/camera/light/graphicPipeInput/animator/rect/canvas` 等键），物体能力由 props 集合决定；`behavior` 是脚本路径数组（如 `Assets/Scripts/CameraOrbit`）；`class` 是必需的物品类名；
- 模型可含骨骼/蒙皮/动画 clip；非 egm 由导入器复制到 `Assets/Models/`，不强制转 `.egm`；
- **绑定方向：相机/Canvas 去关联 pipe**：相机 props 的 `graphicPipeInput.pipe` 与 Canvas props 的 `canvas.pipe` 指向 pipe id；每个相机/Canvas 最多一个 pipe，每个 pipe 最多被一个相机和一个 Canvas 引用；
- 详细 schema 见[项目结构 §2](project-structure.md#2-objects物体与引擎状态真源)。

### 3.1 真源与产物
| 路径 | 所有者 | 手改 | 入库 |
| --- | --- | --- | --- |
| `data.json`、`Objects/engine.json`、`Objects/<id>.json` | 编辑器 | 不建议 | 是 |
| `Assets/**`（Images/Scripts/Models/Shaders/…） | 用户 | **是** | 是 |
| `Generated/**` | 生成器 | **否** | 按 `.gitignore` 忽略；导出包不包含（导入时重新生成） |
| `CMakeLists.txt`、`.gitignore` | 编辑器一次性生成 | 可改 | 是 |
| `Bin/**` | 构建 | — | 否（不导出） |

编辑器布局/最近工程等本地状态放 `%APPDATA%/EngineG/editor.json`，不污染工程结构。

## 4. 编辑器架构

### 4.1 模块

```text
engineg_editor (ImGui)
├─ EditorApp              单线程主循环、Engine 运行预览宿主、资产根切换
├─ ProjectSession         读写 Objects/、生成、构建、运行、导出/导入
├─ preview/               PreviewWorld（稳定预览根 + 通用原型 + EditorCamera + pipes）
├─ panels/                Objects、Inspector、Pipes、Assets、Scripts、Project、Console、Code、Welcome
├─ commands/              CommandStack（以物体/状态为单位）
└─ build/                 SdkLocator + Process + Builder（SDK 的 CMake / exe）
```

### 4.2 代码生成与 SDK

- 编辑器调用内置 `engineg_codegen`（静态链接）读 `Objects/`，写 `Generated/`；
- 编辑器进程本身链接随发行版分发的 `engineg.dll`；工程也用同一个 SDK 编译（详见[项目结构 §5](project-structure.md#5-编辑器发行版与-sdkengineg-dll)）；
- 编辑器不读取 EngineG 源码树；SDK 路径由编辑器自身安装目录推导，设置可覆盖。

### 4.3 线程

- **编辑器单线程**：
  ```text
  engine.update(dt)      // 轮询事件；预览物体无脚本
  ImGui NewFrame → 面板 → ImGui::Render
  engine.render()        // 3D + 2D + Canvas + Rect + UiOverlay(ImGui)
  ```
  UI 修改预览物体发生在 `update` 与 `render` 之间，没有并发；
- **生成工程：默认双线程**（对齐 `src/test/main.cpp`）：逻辑线程固定 1/60 调用 `update(fixedDelta)`，渲染线程调用 `render()`；`Engine` 内部用 `sceneMutex_` 保护；
- 编辑器不再发 `updateScene`：引擎没有公开加锁入口；脚本只能在引擎回调线程改物体与属性；若需要后台线程计算，结果排队到 `onUpdate` 应用；
- 脚本 `onStart/onDestroy` 在 Engine 构造/析构线程；`onUpdate/onReversedUpdate` 在逻辑线程；`onRender/onReversedRender` 在渲染线程。

## 5. 编辑器界面

### 5.1 面板

| 面板 | 职责 |
| --- | --- |
| `ObjectsPanel` | 3D/2D 两棵树；新建物体预设（Empty/Mesh/Camera/Light/Rect/Canvas，预设只决定初始 props）；添加/删除 props；拖拽重父级、重命名、复制、删除；**没有 scene、没有 kind 节点** |
| `InspectorPanel` | 名称、类名、world、Transform 或 Transform2D；**props 列表**（添加/删除/编辑 mesh/shader/camera/light/graphicPipeInput/animator/rect/canvas）；model 骨骼/动画 clip 与 animator（clip/speed/loop/autoplay）；**behavior 路径列表**（添加/删除/排序）；脚本字段不显示 |
| `PipesPanel` | `GraphicPipe` 列表（id、图像尺寸）与**派生**的相机/Canvas 引用；新建/删除 pipe（id 自动分配，不命名）；绑定在相机/Canvas 的 props 上编辑 |
| `AssetsPanel` | 浏览 `Assets/`：Images、Scripts、Models、Shaders 等；**导入非 egm 模型**（复制模型及依赖到 `Assets/Models/`，读取骨骼/动画列表）；图片导入复制到 Images；双击脚本打开 |
| `ScriptsPanel` | 递归列出 `Assets/Scripts/**/*.hpp`（3D/2D 分类）、校验、新建 3D/2D 脚本 |
| `ProjectPanel` | `data.json` 的 name/target/window、`engine.json` 的 roots/pipes 摘要；Generate/Build/Run/Stop；Export/Import |
| `ConsolePanel` | 生成器/CMake/运行输出 |
| `CodePanel` | 选中物体的 `Generated/Classes/<Class>.cpp` 或 `EngineState` 只读预览 |
| `WelcomePanel` | 新建工程、打开工程目录、导入压缩包、最近工程 |
| `StatsPanel` | 3D/2D 物体数、相机/Canvas/pipe 数、帧时间 |

**默认无工程**：编辑器启动只显示 Welcome（新建/打开/导入/最近工程）；未打开工程时 Objects/Inspector/Preview/Project/Console/Code 面板禁用，构建/运行/导出禁用。新建工程前不创建项目目录；导入按 §9 新建工程到新文件夹。

### 5.2 编辑与撤销

命令（快照式，写 `Objects/` 并同步预览）：

| 操作 | 命令 |
| --- | --- |
| 改 Transform / Transform2D / 属性 | `SetTransformCommand` / `SetPropertyCommand` |
| 添加/删除 props | `AddPropCommand` / `RemovePropCommand` |
| 新建/删除物体（含子树、child 顺序） | `CreateObjectCommand` / `DestroyObjectCommand` |
| 重父级/同父重排/重命名/改类名 | `ReparentCommand` / `ReorderCommand` / `RenameCommand` / `SetClassCommand` |
| 挂脚本/卸脚本/重排脚本（behavior 路径数组） | `AttachBehaviorCommand` / `DetachBehaviorCommand` / `ReorderBehaviorsCommand` |
| 新建/删除/修改 pipe 定义 | `CreatePipeCommand` / `DeletePipeCommand` / `SetPipeCommand` |
| 相机/Canvas 绑定 pipe（写 props.graphicPipeInput.pipe / props.canvas.pipe） | `SetObjectPipeCommand` |
| 改工程属性（data.json 的 name/target/window） | `SetProjectCommand` |
| 改引擎状态（roots 外的 pipes 等） | `SetEngineStateCommand` |

- 根物体不可删除/改 parent；删除 pipe 前先清空引用它的相机/Canvas 上的 `props.graphicPipeInput.pipe` / `props.canvas.pipe`；
- 拖拽数值在 `IsItemDeactivatedAfterEdit` 提交一次；
- 保存点 = `CommandStack` 当前游标与保存时游标比较；
- 撤销/重做不触发代码生成和构建。

### 5.3 保存与校验

- 保存写 `data.json`、`Objects/engine.json` 与各物体 `<id>.json`：写 `.tmp` → 替换；删除物体同时删文件；
- 编辑器内校验（同生成器规则）：根/父子一致、id 与文件名一致、类名唯一、world 与 props 匹配、props 键合法、behavior 路径对应的脚本存在且基类匹配、绑定方向与 pipe 唯一性（引用写在相机/Canvas 的 props 上）、pipe 引用合法；`animator` 需要同物体有 `mesh`，clip 必须在模型里存在；
- 校验失败阻止 Build；在 Project 面板列出错误与位置；
- 2D 同组 z 重复、相机设置不一致、未绑定 pipe、相机未绑 Canvas、`mesh` 无 `shader`、`graphicPipeInput` 无 `camera`、蒙皮网格使用非蒙皮 shader 等给警告。

## 6. 代码生成（摘要）

完整契约见[生成代码规范](codegen-spec.md)：

- 每个物体生成 `Generated/Classes/<Class>.hpp/.cpp`；类名=文件名，工程内唯一；
- 3D 类继承 `BasicObject`，2D 非根继承 `BasicObject2D`、2D 根继承 `Root2D`；
- 物体类基类由 `props` 决定：`mesh`→`MeshProp`、`shader`→`ShaderProp`、`camera`→`CameraProp`、`light`→`LightProp`、`graphicPipeInput`→`GraphicPipeInputProp`、`animator`→`AnimatorProp`、`rect`→`Rect2DProp`、`canvas`→`CanvasProp`；没有 `kind`；
- `behavior` 路径列表按 `MonoBehavior`/`MonoBehavior2D` 混入；有 behavior 时生成四个 `using` 与析构 `destroyBehaviors()`；构造只 `setOwner` + `registerBehavior`；
- `Generated/EngineState` 持有全部物体与 pipe 成员，装配 `const_children`，并按相机/Canvas props 里的 pipe id 绑定 `camera.pipe` / `canvas.canvas.pipe`；暴露 `root3D()`、`root2D()`；**没有 Scene 类**；
- `Generated/main.cpp`：定位 exe 所在 `Bin/` → 工程根 → `Assets`，调用 `engineg::setAssetRoot`，再构造 `EngineState`、`Engine`，启动逻辑/渲染线程；
- 生成物整体可重建；`.manifest.json` 记录所有权。

## 7. 预览

### 7.1 模式

| 模式 | 内容 | 相机 |
| --- | --- | --- |
| **场景预览** | `Objects/` 的 3D 物体（mesh/light/group，排除工程相机）+ 编辑器自由相机；无 2D；固定使用 SDK 默认 shader | 编辑器相机 |
| **运行预览** | 工程 3D（含相机）+ 工程 2D（rect/canvas）+ pipes；使用工程 `Assets/Shaders` | 工程相机 |

- 两个模式都**不运行脚本**；脚本行为只在 `Build & Run` 生效；
- 动画不是脚本：`AnimatorProp` 由引擎在 update 中推进，预览里会按 clip 播放（autoplay/speed/loop 生效）；
- 场景预览使用 SDK 默认 shader（含蒙皮支持，忽略工程 `Assets/Shaders` 的自定义修改）；运行预览与生成工程正常使用工程 shader；
- 运行预览在 `uiRects` 之后叠 ImGui；2D 与 Canvas 按全窗口归一化坐标绘制，Dock 面板会遮挡；
- 当前不做离屏视口（P1）；
- 场景预览排除工程相机与 Canvas，避免多相机覆盖；运行预览没有编辑器相机。

### 7.2 预览世界与资产

- 启动时创建稳定预览根 `root3D`、`root2D` 与持久的 `EditorCamera`；Engine 只构造一次，根指针不换；
- 打开工程：设置资产根为 `<Project>/Assets`；清空/重建预览根的孩子与 pipes；调用 `Engine::reloadSceneAssets()`（清网格缓存、重载纹理/描述符集）；
- 预览对象用编辑器侧通用原型（`PreviewGroup3D`/`PreviewMesh3D`/`PreviewCamera3D`/`PreviewLight3D`；`PreviewGroup2D`/`PreviewRect2D`/`PreviewCanvas2D`），不生成类、不挂脚本；带 `animator` 的 `PreviewMesh3D` 带 `AnimatorProp`，可播放模型内嵌动画；
- 预览的对象、pipes、编辑器相机必须比 `Engine` 活得久；
- 预览不改变 `Objects/`，不自动保存；
- 场景预览与运行预览使用不同 shader 集：引擎需要支持"SDK 默认 shader 集"与"工程 `Assets/Shaders`"两套解析（切换模式时切换/重建相应资源）；v4 不做 shader 热重载，运行预览的 shader 修改需重新打开工程或后续加资源重载。

### 7.3 输入

- 右键拖拽视角、WASD/QE、中键平移、滚轮推拉（场景预览）；
- ImGui 捕获输入时相机不动；运行预览不提供自由相机；
- 输入由引擎回调维护；ImGui 后端回调链式安装在 Engine 之后。

## 8. 构建、运行与 SDK

- 编辑器随发行版提供 SDK：`engineg.dll`（只打包 DLL，不打包导入库）、头文件、`EngineGConfig.cmake`、默认资产；**CMake、gcc、glslc 不打包**；
- 工程 `CMakeLists.txt`：`find_package(EngineG CONFIG REQUIRED)` + `engineg_add_project(<target>)`，无需 EngineG 源码树；
- 构建流程：
  ```text
  Generate（Objects/ → Generated/）
  → cmake -S <Project> -B <Project>/Bin/build
       -DEngineG_DIR=<editor>/sdk/share/EngineG
  → cmake --build <Project>/Bin/build
  → Bin/<target>.exe
  ```
- 构建中间文件在 `Bin/build`；最终 exe 与 `engineg.dll`/依赖在 `Bin/`；`Bin/` 不导出；
- 运行 `Bin/<target>.exe`；生成程序自己按 exe 路径定位 `Assets`，不依赖编辑器设置 cwd；
- 目标工具链必须与 SDK 的 `engineg.dll` 一致（C++17、同 MinGW 版本/运行库）；编辑器 Build 前校验并报错；
- CMake、gcc、glslc 使用本机安装并在编辑器设置中指定路径；当前不打包、不自动下载；
- 发布阶段自动获取（以后实现，详见[项目结构 §5.4](project-structure.md#54-发布阶段工具自动获取以后实现)）：按地区/语言选择本地区镜像，失败回退 fastgit.cc 类代理，再回退 GitHub；每个工具固定版本并校验校验和/签名，安装到编辑器工具缓存；
- 默认 shaders 在建工程时复制进 `Assets/Shaders`；若用户修改 shader 源文件，构建时用系统 glslc 重新生成 `.spv`；
- ImGui 源码手工放 `external/imgui`。

## 9. 导出 / 导入压缩包

- 菜单 `File → Export Project…` / `Import Project…`；导出文件名为 `<ProjectName>.engineg.zip`；
- 导出前保存 `data.json`、`Objects/`、`Assets/`；
- 导出内容：`Assets/**`、`Objects/**`、`data.json`；**不含** `Bin/`、`Generated/`、`CMakeLists.txt`、`.gitignore`、SDK；
- 导入：解压到临时目录 → 校验（无绝对路径/`..`/符号链接；`data.json` 与 `Objects/engine.json` 的格式/版本）→ **选择一个新的空文件夹新建工程**（不覆盖、不合并已有工程）→ 移入 → 打开工程（加载 Objects、校验、重新生成 `Generated/`、`CMakeLists.txt`、`.gitignore`）；
- 导入不执行脚本/可执行文件；用户确认后再 Build/Run；
- ZIP 使用 zlib；临时包写入后原子替换；不包含 SDK。

## 10. 脚本（摘要）

- 位置固定 `Assets/Scripts/`；编辑器阶段前样例在 `src/test/scripts/`；仓库根 `scripts/` 仅 Python 工具；
- 3D 继承 `MonoBehavior`，2D 继承 `MonoBehavior2D`；生成类按 `behavior` 路径以 `registerProperty` 混入；
- `onStart` 首帧前（Engine 构造）、`onDestroy` Engine 析构内；`onUpdate/onRender` 及后序 `onReversedUpdate/onReversedRender` 按树遍历；生命周期由 Engine 拥有；
- 脚本不运行在编辑器预览；生成工程默认双线程；
- 完整规则见[脚本设计](script-design.md)。

## 11. ImGui 集成（离线）

- ImGui 源码手工放 `external/imgui/`；编辑器构建开关默认 OFF，缺源码直接报错，不下载；
- 初始化：预览根 + `Engine`（窗口/Vulkan）→ ImGui context → GLFW 后端 → 描述符池 → Vulkan 后端（RenderPass = 引擎合成 pass）；
- 覆盖层在合成 pass 的 `drawUiRects` 之后绘制；栅格/光追两条路径都覆盖；
- `DockSpaceOverViewport(..., PassthruCentralNode)`；
- 字体：先 `src/editor/resources/fonts/`，回退系统 `msyh.ttc`，再回退默认字体；
- 关闭顺序：ImGui 后端 Shutdown → 描述符池 → Engine 析构 → 预览世界析构；
- multi-viewport 关闭；IME/组合串限制接受。

## 12. 引擎侧改动（编辑器前提）

| 改动 | 内容 |
| --- | --- |
| 共享库化 | `engineg` 改 SHARED；导出 `ENGINEG_API`；`EngineGConfig.cmake` 让 `EngineG::engineg` 直接指向 DLL（MinGW 直接链接，不打导入库）；编辑器发行版带 `engineg.dll` + 头文件 |
| 资产根 | `engineg::setAssetRoot(path)`（SDK 自由函数）；模型/纹理查找接入；未设置时保持旧 cwd 行为；默认 shader 集（SDK）与工程 shader 集两套解析，供场景预览/运行预览使用 |
| 编辑器接缝 | `window()`、`EngineRenderContext` + `renderContext()`、`setUiOverlay()`、`root2D()`、`reloadSceneAssets()` |
| 工具链一致性 | SDK 记录 MinGW/C++17/运行库标识，编辑器构建前校验 |
| 模型/骨骼动画 | 非 egm 继续走 assimp；`Mesh` 增加骨骼/蒙皮/动画片段；新增 `AnimatorProp`；update 中推进动画；蒙皮管线与默认 shader 蒙皮支持 |
| 日志（可选） | 引擎错误/告警回调，供 ConsolePanel 显示 |

已有：双根构造、behavior 生命周期（含后序回调）、`update(dt)`、2D 绘图、光追开关、`sceneMutex_`。

## 13. 里程碑

| 里程碑 | 内容 | 验收 |
| --- | --- | --- |
| P0 数据层 | `Objects/` schema、读写/校验、Object 面板 | 新建工程生成所需目录与文件；可保存重开 |
| P1 共享库与 SDK | engineg.dll、导出宏、CMake config、资产根 | 一个外部工程只靠 SDK 编译并运行 |
| P2 生成器 | Objects → Generated/Classes + EngineState + main | 生成工程编译，3D+2D+pipe 正确 |
| P3 编辑器壳 | ImGui、预览、资产根切换 | 空工程可预览并编辑 |
| P4 编辑闭环 | 面板/撤销/管道/脚本/Generate/Build/Run | 从空工程搭出并运行 |
| P5 导出导入 | zip 导出/导入、新建工程 | 异机导入到新文件夹后可重新生成并构建 |
| P6 模型与动画 | 非 egm 导入（含依赖）、骨骼/蒙皮/动画、AnimatorProp、预览播放 | 带骨骼动画的模型可导入、生成、运行 |
| P7 打磨 | 模型/动画 Inspector、2D 手柄、验收 | 见各节 |

## 14. 风险与待确认

- **骨骼/动画实现范围**：v4 设计为内嵌 clip + `AnimatorProp` + 蒙皮渲染；混合树/IK/morph/外部动画文件后续；
- **SDK 工具链**：CMake/gcc/glslc 不打包；发布阶段按地区镜像 → 代理 → GitHub 自动获取，具体版本与校验方案待定；
- **场景预览用默认 shader、运行预览用工程 shader**：需要引擎支持两套 shader 解析；v4 不做运行预览热重载；
- **模型导入**：非 egm 格式覆盖清单与依赖文件（纹理等）复制规则需在实现前确定；
