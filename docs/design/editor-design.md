# EngineG 编辑器设计（v4）

> 状态：v4 草案（2026-12-22 更新）。取代 v3（[归档](archive/editor-design-v3.md)）。
> 配套：[开发计划](plan.md) · [项目属性与引擎组成](project-properties.md) · [项目结构](project-structure.md) · [生成代码规范](codegen-spec.md) · [脚本设计](script-design.md) · [骨骼动画系统（引擎侧）](skeletal-animation-design.md) · [音频系统设计](audio-design.md)
> 使用手册：[Editor Manual](editor-manual.md)（英文）
> 本版变化：**没有 scene 概念**；物体与引擎状态在 `Objects/`；`Scripts/` 放脚本（独立于运行期 `Assets/`）；`Generated/` 是生成的类与 `EngineState`；编辑器发行版自带 `engineg.dll` SDK；支持工程 zip 导出/导入；接入已实现的骨骼/蒙皮/动画系统与 `onInit` 生命周期。

## 1. 结论摘要

编辑器仍是**代码生成型**，工程由三块组成：

```mermaid
flowchart TB
    objects["Objects/<br/>engine.json（引擎状态）+ &lt;id&gt;.json（物体）"]
    data["data.json<br/>项目属性：name / target；engine.graphics.window 窗口默认，engine.audio 音频默认"]
    scripts["Scripts/<br/>behavior 源码（编译期用，不拷到运行期）"]
    assets["Assets/<br/>运行期资产：Images / Models / Shaders / …"]
    edit(["编辑器编辑"])

    objects --> edit
    data --> edit
    scripts --> edit
    edit --> generated["Generated/<br/>Classes/&lt;Class&gt;.cpp + EngineState.cpp + main.cpp"]
    generated -->|"SDK（engineg.dll）编译"| bin["Bin/<br/>Demo.exe + engineg.dll + 运行期 DLL"]
    assets -.->|"运行期使用"| bin
```

- 没有 Scene、没有 scene 文件、没有 `Scene_Main`；所有物体与引擎状态（roots、pipes）都在 `Objects/`，项目属性（name/target）与引擎属性（`engine.graphics.window`、`engine.audio`）在根 `data.json`；引擎属性归 `Engine` 所有，详见[项目属性与引擎组成](project-properties.md)；
- 每个物体生成一个类（3D `BasicObject` / 2D `BasicObject2D`），`EngineState` 持有全部物体实例与 `GraphicPipe`；
- 脚本在根目录 `Scripts/`（不在 `Assets/` 内；运行期不拷贝），3D 继承 `MonoBehavior`、2D 继承 `MonoBehavior2D`；
- 模型支持 `.egm` 与**非 egm** 导入（glTF/FBX/OBJ/PMX…）；引擎侧已实现 Assimp 路径的骨骼/蒙皮/动画、`AnimatorProp` 与蒙皮渲染，编辑器导入/预览接入后续；
- 编辑器预览不跑脚本，`Build & Run` 运行 `Bin/<target>.exe`；
- 工程不依赖 EngineG 源码树，使用编辑器随附 SDK 编译；支持 `.engineg.zip` 导出；导入总是新建工程到新文件夹；
- 编辑器和生成程序**运行期只使用 `Assets/`**；`Scripts/` 编译进 exe，不拷贝到运行期；运行期分发带 `Bin/` + `Assets/`（保持相对布局）；`Scripts/` 仍随工程源码保存和导出；
- 编辑器**默认不打开任何工程**，启动显示 Welcome；无工程时构建/预览/运行禁用。

## 2. 当前引擎现状（设计约束）

| 现状 | 对编辑器的影响 |
| --- | --- |
| `Engine` 接收 3D 根与 2D 根；`BasicObject`/`BasicObject2D` 两个对象基类 | 工程需要 3D、2D 各一个根；物体按 world 分两类生成 |
| 2D：`Transform2D`、`Rect2DProp`、`CanvasProp`；`GraphicPipe` 绑定 3D 相机与 2D Canvas | Objects 里记录物体；EngineState 生成 pipe 成员与绑定；编辑器用 Pipeline 面板编辑 |
| 图像 pipe 单输入单输出且没有固定分辨率；Canvas 暴露 `actualWidth/Height`（两个整数），相机 IO 接收 `targetWidth/Height`，通过 `propertyPipes` 连接 | 校验端口类型/单连接/必需输入，并按动态 image 边拓扑排序 |
| 一份映射逻辑图（`PipelineMappingGraph`）交给渲染器；节点只引用已有相机/Canvas | 编辑器预览与生成运行时都传入同一张图，不动态创建相机 |
| 相机 `rayTracing`/`rayTracingSupersampling`/`raytracingShader` 为每相机字段（超采样为**正整数**：1=关闭，2=2×2）；引擎逐相机渲染，可混用光栅与光追；超采样作为该相机光追 dispatch 的 push constant 传入 shader；光追时可指定 JSON 配置中的 `shader` 计算 spv 替代内置 `rt.comp.spv`，栅格仍用物体自己的 shader | 超采样必须为 ≥1 的整数；`raytracingShader` 为空使用内置 shader，非空须是 `Assets/Shaders/` 下的 JSON 且声明 `shader` 计算文件 |
| 相机有 `skyboxMode`/`skybox`/`skyboxTime`/`skyboxVariant`/`clearColor` 每相机字段；`Assets/Skyboxes/` 存放 cubemap 和自定义天空盒定义；引擎逐相机绘制背景，image-tool 路径保留相机图像 alpha | Inspector 提供 Skybox 分组、Clear Color、JSON 路径与两个 int32 shader 参数；校验/代码生成/F2 引用更新同步接入；详见[天空盒设计](skybox-design.md) |
| `MonoBehavior`/`MonoBehavior2D` 已实现 `onInit/onStart/onUpdate/onReversedUpdate/onRender/onReversedRender/onDestroy`；Engine 拥有 attach → init → start → destroy → detach；`onInit` 在窗口/Vulkan 创建前调用 | 生成类只注册 behavior；脚本在 `onInit` 准备网格/clip（不要调用依赖 Impl 的 Engine 方法）、`onStart` 首帧前、`onDestroy` 在 Engine 析构内 |
| `Engine::update(dt)` 锁 `sceneMutex_` 并驱动 3D+2D；`render()` 锁内执行 `onRender`/收集后释放 | 编辑器单线程；生成工程沿用 `src/test/main.cpp` 双线程 |
| `engineg` 已改为 SHARED（`engineg.dll`），但尚无 `ENGINEG_API` 导出与 SDK install/export；资源查找从 cwd 向上找 `assets/...` | 还需接口导出 + SDK 打包；需要资产根设置（`Assets/`） |
| Assimp 路径已实现骨骼/蒙皮/内嵌 clip 加载；`Mesh` 含 `skeleton/clips/influenceOffsets/influences/revision`；`AnimatorProp`、`AnimationRuntime`、光栅 GPU 蒙皮（含 OIT）与光追 CPU 蒙皮、默认 `mesh_skin.vert.spv` 已实现；`.egm` 骨骼/动画块、编辑器/SDK 接入未实现 | 编辑器需读模型 clip、预览 `AnimatorProp`、校验 `skinVertex`；`.egm` 动画后续 |
| `AnimatorProp` 字段：`clip`（空=静止姿态）、`speed`(float)、`loop`、`autoplay`；只读 `time()/duration()/playing()/finished()`；控制 `play()/pause()/stop()/seek()`，下一个动画步消费 | Inspector/预览按此接入；生成代码只写控制字段，不写运行态 |
| `Engine::update` 对每个 3D 物体在**本物体 behavior.onUpdate 之后、子物体之前**推进动画；`onReversedUpdate`/`onRender` 中的修改下一步生效；动画器按 `Mesh` revision 懒绑定 | 编辑器单线程预览可依赖引擎自动推进；不要自行采样动画 |
| Engine 已有 `window()`/`root2D()`/`renderContext()`/`setUiOverlay()`；尚无资产根与 `reloadSceneAssets()` | 编辑器已用现有接缝承载 ImGui 覆盖层；资产根/重载随 SDK 与 P3 接入 |
| `Engine` 没有公开 `updateScene`/加锁接口 | 脚本不能从旁路线程改物体树；Editor 单线程，无并发 |
| 仓库根 `scripts/` 为 Python；`src/test/scripts/` 为编辑器前脚本 | 工程脚本固定根目录 `Scripts/`，不放进运行期 `Assets/` |

## 3. 工程模型（真源）

- 工程根判据：`data.json` 与 `Objects/engine.json` 存在；
- **没有 scene 概念**：没有 scene 文件、没有 Scene 类、没有场景切换；工程 = 一组物体 + 引擎状态；
- 根 `data.json`：`format/version/name/target` 加上引擎属性 `engine`（`graphics.window` 默认窗口位置/尺寸/标题/可调整大小；`audio` 管线路径/主音量/静音），格式版本 2（v1 顶层 `window` 读取时自动迁移）；
- `Objects/engine.json`：`format/version/roots{world3D,ui2D}/pipes[]`，格式版本 1；`pipes` 只定义 pipe 资源（id、尺寸，**没有名字**），**不存绑定**；
- `Objects/<id>.json`：`id/name/class/world/parent/children/transform/transform2D/props/behavior`；
- `roots` 指向 3D、2D 各一个根物体；`children` 决定顺序；根 `parent=0`；
- **没有 `kind`**：`props` 是属性对象（`mesh/shader/camera/light/graphicPipeInput/animator/rect/canvas` 等键），物体能力由 props 集合决定；`behavior` 是脚本路径数组（如 `Scripts/CameraOrbit`）；`class` 是必需的物品类名；
- 模型可含骨骼/蒙皮/动画 clip；当前由 Assimp 路径支持（非 egm），`.egm` 骨骼/动画块后续；导入器复制到 `Assets/Models/`，不强制转 `.egm`；
- **绑定方向：相机/Canvas 去关联 pipe**：相机 props 的 `graphicPipeInput.pipe` 与 Canvas props 的 `canvas.pipe` 指向 pipe id；每个相机/Canvas 最多一个 pipe，每个 pipe 最多被一个相机和一个 Canvas 引用；
- 详细 schema 见[项目结构 §2](project-structure.md#2-objects物体与引擎状态真源)。

### 3.1 真源与产物
| 路径 | 所有者 | 手改 | 入库 |
| --- | --- | --- | --- |
| `data.json`、`Objects/engine.json`、`Objects/<id>.json` | 编辑器 | 不建议 | 是 |
| `Assets/**`（Images/Models/Shaders/…） | 用户 | **是** | 是 |
| `Scripts/**` | 用户 | **是** | 是 |
| `Generated/**` | 生成器 | **否** | 按 `.gitignore` 忽略；导出包不包含（导入时重新生成） |
| `CMakeLists.txt`、`.gitignore` | 编辑器一次性生成 | 可改 | 是 |
| `Bin/**` | 构建 | — | 否（不导出） |

编辑器布局/最近工程等本地状态放 `%APPDATA%/EngineG/editor.json`，不污染工程结构；界面语言也保存在这个文件的 `uiLanguage` 字段中。
界面文案的 JSON 组织、`Strings` 接口和新增语言流程见[编辑器本地化](editor-localization.md)。

## 4. 编辑器架构

### 4.1 模块

```mermaid
flowchart TB
    editor["engineg_editor (ImGui)"]
    editor --> core["Editor.cpp / Editor.hpp / EditorShared.hpp<br/>主循环、工程生命周期、共享工具"]
    editor --> panels["panels/<br/>Objects / Inspector / Project / Scene / Game / 2D Layout / Modals"]
    editor --> build["build/<br/>BuildJob（异步共享状态）、EditorBuild（后台构建、CMake、构建弹窗）"]
    editor --> runtime["runtime/<br/>EditorRuntime（运行时模块生命周期）"]
    editor --> preview["preview/<br/>PreviewWorld、GamePreviewWorld、EditorPreview（视图切换与编辑器相机）"]
    editor --> project["project/<br/>Objects/ 读写与校验"]
    editor --> codegen["codegen/<br/>CodeGenerator 生成器 + EditorCodegen（编辑器增量生成服务）"]
```

完整源码结构见[开发计划 §1](plan.md)。

### 4.2 代码生成与 SDK

- 编辑器调用内置 `engineg_codegen`（静态链接）读 `Objects/`，写 `Generated/`；
- 编辑器进程本身链接随发行版分发的 `engineg.dll`；工程也用同一个 SDK 编译（详见[项目结构 §5](project-structure.md#5-编辑器发行版与-sdkengineg-dll)）；
- 编辑器不读取 EngineG 源码树；SDK 路径由编辑器自身安装目录推导，设置可覆盖。

### 4.3 线程

- **编辑器 UI / 渲染主线程**：
  ```text
  engine.update(dt)      // 轮询事件，推进当前预览/运行世界
  ImGui NewFrame → 面板 → ImGui::Render
  engine.render()        // 3D + 2D + Canvas + Rect + UiOverlay(ImGui)
  ```
  UI 修改预览物体发生在 `update` 与 `render` 之间，没有并发；
- **后台构建线程**：Build/Start 把代码生成（基于工程快照）和 CMake 放到后台线程，
  通过原子阶段/完成标志与主线程同步；主线程只轮询结果、显示构建弹窗并完成引擎根切换；
- **运行时加载**：编辑器在主线程加载生成的运行时模块、创建 `EngineState` 并完成
  behavior 生命周期与根切换，避免渲染线程与运行时用到的对象树产生并发访问；
- **生成工程：默认双线程**（对齐 `src/test/main.cpp`）：逻辑线程固定 1/60 调用 `update(fixedDelta)`，渲染线程调用 `render()`；`Engine` 内部用 `sceneMutex_` 保护；
- 编辑器不再发 `updateScene`：引擎没有公开加锁入口；脚本只能在引擎回调线程改物体与属性；若需要后台线程计算，结果排队到 `onUpdate` 应用；
- 脚本 `onInit` 在 Engine 构造、窗口/Vulkan 创建前（可准备网格/clip，不要调用依赖 Impl 的 Engine 方法）；`onStart/onDestroy` 在 Engine 构造/析构线程；`onUpdate/onReversedUpdate` 在逻辑线程；`onRender/onReversedRender` 在渲染线程；

### 4.4 引擎组成与项目属性

- `Engine` 由**图像部分**（窗口/Vulkan/渲染/图形资源）与**音频部分**（OpenAL Soft/解码/声源/声学/EFX）组成，共享 `EngineState` 对象树与 behavior 生命周期；
- 引擎属性 `EngineProperties` 由 `Engine` 在构造时持有（`engine.properties()` 只读），分为 `graphics`（默认窗口位置/尺寸/标题/可调整大小）与 `audio`（管线资产路径、启动主音量、静音）；
- 生成器从 `data.json.engine` 生成 `Generated/EngineProperties.hpp`，生成的 `main.cpp` 把它传给 `Engine`；运行期不读取 `data.json`；
- 编辑器内嵌的 Scene/Game 预览 `Engine` 不套用工程默认窗口位置/大小，使用编辑器预览属性（音频默认静音，受 Audio Preview 开关控制）；Build 后的生成程序才使用工程属性；
- 数据 schema、v1→v2 迁移、`Engine` 两部件接口与生命周期详见[项目属性与引擎组成](project-properties.md)。

## 5. 编辑器界面

### 5.1 面板

| 面板 | 职责 |
| --- | --- |
| `ObjectsPanel` | 3D/2D 两棵树；右键菜单向当前物体添加可行的子物体（3D: Empty/Mesh/Camera/Light，2D: Empty/Rect/Canvas；Camera 预设同时带 `camera` 与 `graphicPipeInput`）；重命名、复制、删除、拖拽重父级；**没有 scene、没有 kind 节点**；顶部不再保留添加预设下拉 |
| `InspectorPanel` | 名称、类名、world、Transform 或 Transform2D；**Unity 风格的可折叠组件块，字段缩进在组件下**；**Transform 是内置属性，不能删除**；`Add Property...` 按 world 添加/删除 mesh/shader/camera/light/graphicPipeInput/animator/rect/canvas；每个属性块有 Remove 按钮；接受文件浏览器拖入 Mesh Source / Shader Config；model 骨骼/clip 列表；animator（clip 可为空，speed/loop/autoplay）；**behavior 路径列表**（Attach Script / Remove / 上移下移，接受拖入 .hpp）；脚本字段不显示 |
| `ScenePanel` / `GamePanel` | 中央区域的场景编辑与游戏视图；同时可见时两个视图同时渲染；Game 的 Start/Stop 运行真实生成代码与脚本 |
| `Layout2DPanel` | 独立 2D 布局视图；默认方形（1:1）编辑框，可切换编辑框比例；直接拖动/缩放 2D 物体；运行时窗口比例与编辑框无关 |
| `PipelineGraphPanel` | 可视化管线图：相机、Canvas 和 Invert/Blend/Split/Copy/Color/Value/Image 工具节点；Properties 与 IO 是两个圆角矩形，输入在左、输出在右；端口有 image/int 类型，单入单出；图像管道无固定大小；右键管道切断、空白处菜单可创建节点并编辑参数；顶部提示被隐藏的无 GraphicPipeInput 相机并可一键补齐；映射图随预览和运行时交给渲染器 |
| `FileBrowserPanel` | 浏览工程 `Assets/` 与 `Scripts/` 文件树；文件可拖到 Mesh/Shader/Image 路径字段，或拖到 Inspector Behaviors 附加 .hpp 脚本；单击选择，`F2` 重命名文件/文件夹（同步工程引用；脚本 `.hpp/.cpp` 同步类名与 Behaviors；保护必需目录并拒绝重名）；`View → Files` / `Ctrl+6` |
| `AssetsPanel` | 浏览 `Assets/`：Images、Models、Shaders 等（运行期资产）；**导入非 egm 模型**（复制模型及依赖到 `Assets/Models/`，读取骨骼/动画列表）；图片导入复制到 Images |
| `ScriptsPanel` | 递归列出 `Scripts/**/*.hpp`（3D/2D/未知分类、missing .cpp 提示、被引用次数）；新建 3D/2D 脚本模板、删除脚本（会解除对象引用）、附加到当前选中物体；不放在 `Assets/` 下 |
| `ProjectPanel` | `data.json` 的 name/target 与引擎属性（`engine.graphics.window` 默认窗口位置/尺寸/标题/可调整大小、`engine.audio` pipeline/masterVolume/muted）、`engine.json` 的 roots/pipes 摘要；校验与状态；Build 入口；Build 与代码生成走异步弹窗，不显示 Build Log 面板 |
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
| 改项目属性与引擎属性（data.json 的 name/target/engine.graphics.window/engine.audio） | `SetProjectCommand` |
| 改引擎状态（roots 外的 pipes 等） | `SetEngineStateCommand` |

- 根物体不可删除/改 parent；删除 pipe 前先清空引用它的相机/Canvas 上的 `props.graphicPipeInput.pipe` / `props.canvas.pipe`；
- 拖拽数值在 `IsItemDeactivatedAfterEdit` 提交一次；
- 保存点 = `CommandStack` 当前游标与保存时游标比较；
- 撤销/重做不触发代码生成和构建。

### 5.3 保存与校验

- 保存写 `data.json`、`Objects/engine.json` 与各物体 `<id>.json`：写 `.tmp` → 替换；删除物体同时删文件；
- 编辑器内校验（同生成器规则）：根/父子一致、id 与文件名一致、类名唯一、world 与 props 匹配、props 键合法、behavior 路径对应的脚本存在且基类匹配、绑定方向与 pipe 唯一性（引用写在相机/Canvas 的 props 上）、pipe 引用合法；
- 动画校验：`animator` 所在物体没有 `mesh` 给警告；`clip` 为空合法（静止姿态）；`clip` 非空但不在模型 clip 列表中给警告（脚本可能在 `onInit` 中注入 clip）；模型无骨骼/动画给警告；蒙皮网格所用 shader 缺少可用的 `skinVertex` 给警告；
- 校验失败阻止 Build；在 Project 面板列出错误与位置；
- 2D 同组 z 重复、未绑定 pipe、相机未绑 Canvas、`mesh` 无 `shader`、`graphicPipeInput` 无 `camera`、`raytracingShader` 配置或计算文件不存在等给警告。

## 6. 代码生成（摘要）

完整契约见[生成代码规范](codegen-spec.md)：

- 每个物体生成 `Generated/Classes/<Class>.hpp/.cpp`；类名=文件名，工程内唯一；
- 3D 类继承 `BasicObject`，2D 非根继承 `BasicObject2D`、2D 根继承 `Root2D`；
- 物体类基类由 `props` 决定：`mesh`→`MeshProp`、`shader`→`ShaderProp`、`camera`→`CameraProp`、`light`→`LightProp`、`graphicPipeInput`→`GraphicPipeInputProp`、`animator`→`AnimatorProp`、`rect`→`Rect2DProp`、`canvas`→`CanvasProp`；没有 `kind`；
- `behavior` 路径列表按 `MonoBehavior`/`MonoBehavior2D` 混入；有 behavior 时生成四个 `using` 与析构 `destroyBehaviors()`；构造只 `setOwner` + `registerBehavior`；`onInit` 不需生成，由脚本自行 override，Engine 在构造时调用；
- `props.animator` 生成 `AnimatorProp` 成员；生成器只写 `clip/speed/loop/autoplay`（缺省 `""/1.0/true/true`），不写 `time/duration/playing/finished`，不自动选 clip；动画由引擎推进；
- `Generated/EngineState` 持有全部物体与 pipe 成员，装配 `const_children`，并按相机/Canvas props 里的 pipe id 绑定 `camera.pipe` / `canvas.canvas.pipe`；暴露 `root3D()`、`root2D()`；**没有 Scene 类**；
- 生成 `Generated/EngineProperties.hpp`（由 `data.json.engine` 生成），`Generated/main.cpp` 定位 exe 所在 `Bin/` → 工程根 → `Assets`，调用 `engineg::setAssetRoot`，再构造 `EngineState` 和携带 `projectEngineProperties()` 的 `Engine`（图像/音频两部分随之初始化），启动逻辑/渲染线程；
- 生成物整体可重建；`.manifest.json` 记录所有权。

## 7. 预览

### 7.1 模式

| 模式 | 内容 | 相机 |
| --- | --- | --- |
| **场景预览** | `Objects/` 的 3D 物体（按 props，排除工程相机）+ 编辑器自由相机；无 2D；固定使用 SDK 默认 shader（默认 `mesh.json` 含 `skinVertex`） | 编辑器相机 |
| **运行预览** | 工程 3D（含相机）+ 工程 2D（rect/canvas）+ pipes；使用工程 `Assets/Shaders` | 工程相机 |

- Scene、Game、2D Layout 是中央 Dock 区域的可拆分面板；默认以标签页形式停靠，拖成多个格子时 Scene 与 Game 可同时显示；
- Scene 单独显示时使用 Scene 预览世界与编辑器相机；Scene 与 Game 同时显示时，两者共享 Game 预览/运行世界：Scene 用编辑器相机，Game 用工程相机或运行时相机，互不覆盖；
- 预览不运行脚本；Game 窗口的 Start 会异步构建并加载生成项目的运行时模块，真正运行生成类和 `Scripts/` 脚本；Stop 销毁运行时并恢复预览。构建进度在独立弹窗中显示；
- Game 未运行时预览不执行项目脚本；`AnimatorProp` 仍由引擎 update 推进并可在 Inspector 中查看/控制；
- Scene 单独预览使用 SDK 默认 shader；运行及共享 Game 世界使用工程 `Assets/Shaders`，蒙皮要求 shader 配置含可用的 `skinVertex`（默认模板已含）；
- 运行态 Game 的 2D 与 Canvas 通过 `Engine::setContentViewport` 映射到 Game 面板；Scene 与 2D Layout 不显示运行时 2D UI；
- 分屏双视图当前基于同场景多相机；引擎的多相机光追、透明 OIT 仍是既有单相机路径，后续可单独增强。

### 7.2 预览世界与资产

- 启动时创建稳定预览根 `root3D`、`root2D` 与持久的 `EditorCamera`；Engine 只构造一次，根指针不换；
- 打开工程：设置资产根为 `<Project>/Assets`；清空/重建预览根的孩子与 pipes；调用 `Engine::reloadSceneAssets()`（清网格缓存、重载纹理/描述符集）；
- 预览对象用编辑器侧通用原型（`PreviewGroup3D`/`PreviewMesh3D`/`PreviewCamera3D`/`PreviewLight3D`；`PreviewGroup2D`/`PreviewRect2D`/`PreviewCanvas2D`），不生成类、不挂脚本；带 `animator` 的 `PreviewMesh3D` 带 `AnimatorProp`，可播放模型内嵌动画；
- 停止状态的 Game/Scene 预览中，工程相机一律强制走光栅化，不启用 **Ray tracing**；只有 **Start** 加载生成运行时后，运行时相机才按工程的 **Ray tracing** 设置执行光追；
- 预览的对象、pipes、编辑器相机必须比 `Engine` 活得久；
- 预览不改变 `Objects/`，不自动保存；
- 场景预览与运行预览使用不同 shader 集：引擎需要支持"SDK 默认 shader 集"与"工程 `Assets/Shaders`"两套解析（切换模式时切换/重建相应资源）；v4 不做 shader 热重载，运行预览的 shader 修改需重新打开工程或后续加资源重载。

### 7.3 输入

- Scene 窗口工具条提供 View / Move / Rotate / Scale（顶部 Tools 菜单已移除）；Move/Rotate 使用世界轴、Scale 使用物体本地轴，三轴分别以红/绿/蓝保持 Unity 风格；Move 有三轴箭头和三个带透视的平面移动方块，Scale 有三轴方块、三个带透视的平面缩放方块以及中心整体缩放方块，Rotate 有三轴旋转环；工具拖拽基于相机射线/屏幕投影计算；
- 右键拖拽视角、WASD/QE、中键平移、滚轮推拉（场景预览）；左键拖拽非 gizmo 区域旋转视角（无论是否选中物体）；单击场景中的网格物体（或灯光/相机图标）会选中它，单击空白取消选择，Esc 也可取消选择；网格拾取使用相机射线与模型三角面求交，选中最近者；
- 选中的 3D 物体会绘制细线、半透明橙色的世界空间包围盒高亮（若选中 Group 则合并其子树中所有网格的包围盒）；选中的灯光/相机则在场景图标外绘制高亮环；
- ImGui 捕获输入时相机不动；运行预览不提供自由相机；
- 输入由引擎回调维护；ImGui 后端回调链式安装在 Engine 之后。

### 7.4 动画预览

- 模型导入后，编辑器从 `Mesh::skeleton` / `Mesh::clips` 读取骨骼与 clip 名称，供 Inspector 的 clip 下拉使用；`.egm` 尚无骨骼/动画数据（给提示）；
- 添加 `animator` prop 时默认 `clip=""`、`speed=1.0`、`loop=true`、`autoplay=true`；空 clip 显示静止姿态，编辑器不自动选第一个 clip；
- 预览对象由引擎 `Engine::update` 推进 `AnimatorProp`；Inspector 提供 clip/speed/loop/autoplay 编辑和播放控制（play/pause/stop/seek），并只读显示 `time()/duration()/playing()/finished()`；不做时间轴/关键帧编辑；
- 预览不执行脚本，因此不显示脚本 `onInit` 中动态加载的模型或动态生成的 clip；这些只在 `Build & Run` 中出现；
- 场景预览的 SDK 默认 shader 已含蒙皮变体；运行预览使用工程 `Assets/Shaders`，若配置缺少可用的 `skinVertex`，蒙皮网格回退绑定姿态并给出警告（详见[骨骼动画系统设计](skeletal-animation-design.md)）。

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
- 构建中间文件在 `Bin/build`；最终 exe 与 `engineg.dll`/依赖在 `Bin/`；`Bin/` 不导出；构建目标递归编译 `Generated/**/*.cpp` 与 `Scripts/**/*.cpp`，`Scripts/` 只作为源码和 include 根，不拷贝到 `Bin/`；
- 运行 `Bin/<target>.exe`；生成程序按 exe 路径定位 `Assets`（优先 exe 同目录，否则父目录，以兼容 `Bin/` 工程布局和运行包布局），不依赖编辑器设置 cwd；
- 内置光追为 compute 着色器：设备支持 Vulkan 1.2 及 `VK_KHR_acceleration_structure`/`VK_KHR_ray_query` 时，使用 BLAS/TLAS + ray query 的硬件遍历（`rt_hw.comp.spv`）；否则回退到 `rt.comp.spv` 的软件三角形求交。当前硬件路径每帧重建加速结构，自定义 RT compute shader 仍按自定义管线运行；
- 游戏打包：`Project → Package Game (To...)` 选择工程外、已存在的空文件夹；先完整代码生成并构建，再把 `<target>.exe`、`Bin/` 中的运行期 DLL（排除 `<target>Runtime`）和 `Assets/` 复制到目标文件夹；目标文件夹本身即可运行，不包含编辑器、CMake/编译器、`Generated/`、`Scripts/`、`Objects/`，不做单文件封装；
- 目标工具链必须与 SDK 的 `engineg.dll` 一致（C++17、同 MinGW 版本/运行库）；编辑器 Build 前校验并报错；
- CMake、gcc、glslc 使用本机安装并在编辑器设置中指定路径；当前不打包、不自动下载；
- 发布阶段自动获取（以后实现，详见[项目结构 §5.4](project-structure.md#54-发布阶段工具自动获取以后实现)）：按地区/语言选择本地区镜像，失败回退 fastgit.cc 类代理，再回退 GitHub；每个工具固定版本并校验校验和/签名，安装到编辑器工具缓存；
- 默认 shaders 在建工程时复制进 `Assets/Shaders`（含 `mesh.json` 的 `skinVertex`、`mesh_skin.vert.spv`）；若用户修改 shader 源文件，构建时用系统 glslc 重新生成 `.spv`；默认蒙皮变体按引擎约定用 `-DSKINNING=1` 编译；
- ImGui 通过 LibraryLoader 的 `imgui` 包提供（docking 分支；后端源码随包安装在 `imgui/backends`）；编辑器构建开关 `ENGINEG_BUILD_EDITOR` 默认 ON。

## 9. 导出 / 导入压缩包

- 菜单 `File → Export Project…` / `Import Project…`；导出文件名为 `<ProjectName>.engineg.zip`；
- 导出前保存 `data.json`、`Objects/`、`Assets/`、`Scripts/`；
- 导出内容：`Assets/**`、`Scripts/**`、`Objects/**`、`data.json`；**不含** `Bin/`、`Generated/`、`CMakeLists.txt`、`.gitignore`、SDK；`Scripts/**` 属于工程源码，进入导出包，但不进入运行期拷贝；
- 导入：解压到临时目录 → 校验（无绝对路径/`..`/符号链接；`data.json` 与 `Objects/engine.json` 的格式/版本）→ **选择一个新的空文件夹新建工程**（不覆盖、不合并已有工程）→ 移入 → 打开工程（加载 Objects、校验、重新生成 `Generated/`、`CMakeLists.txt`、`.gitignore`；`Scripts/` 可空，缺失时创建空目录）；
- 导入不执行脚本/可执行文件；用户确认后再 Build/Run；
- ZIP 使用 zlib；临时包写入后原子替换；不包含 SDK。

## 10. 脚本（摘要）

- 位置固定根目录 `Scripts/`（编译期源码，不放进 `Assets/`、不进入运行期拷贝）；编辑器阶段前样例在 `src/test/scripts/`；仓库根 `scripts/` 仅 Python 工具；
- 3D 继承 `MonoBehavior`，2D 继承 `MonoBehavior2D`；生成类按 `behavior` 路径以 `registerProperty` 混入；
- `onInit` 在 Engine 构造早期、窗口/Vulkan 创建前（可准备网格/clip，不要调用依赖 Impl 的 Engine 方法）；`onStart` 首帧前；`onDestroy` 在 Engine 析构内；`onUpdate/onRender` 及后序 `onReversedUpdate/onReversedRender` 按树遍历；生命周期由 Engine 拥有；
- 脚本不运行在编辑器预览；生成工程默认双线程；
- 完整规则见[脚本设计](script-design.md)。

## 11. ImGui 集成

- ImGui 通过 LibraryLoader 的 `imgui` 包下载并编译（`IMGUI_DOCKING=ON` 选择 docking 分支）；应用只编译需要的 GLFW/Vulkan 后端源码，`ENGINEG_BUILD_EDITOR` 默认 ON；
- 初始化：预览根 + `Engine`（窗口/Vulkan）→ ImGui context → GLFW 后端 → 描述符池 → Vulkan 后端（RenderPass = 引擎合成 pass）；
- 覆盖层在合成 pass 的 `drawUiRects` 之后绘制；栅格/光追两条路径都覆盖；
- `DockSpaceOverViewport(..., PassthruCentralNode)`；
- 字体：先 `src/editor/resources/fonts/`，回退系统 `msyh.ttc`，再回退默认字体；
- 关闭顺序：ImGui 后端 Shutdown → 描述符池 → Engine 析构 → 预览世界析构；
- multi-viewport 关闭；IME/组合串限制接受。

## 12. 引擎侧改动（编辑器前提）

| 改动 | 内容 |
| --- | --- |
| 共享库化 | `engineg` 已是 SHARED；剩余：导出 `ENGINEG_API`、SDK install/export、`EngineGConfig.cmake`（让 `EngineG::engineg` 直接指向 DLL，MinGW 直接链接，不打导入库）；编辑器发行版带 `engineg.dll` + 头文件 |
| 资产根 | `engineg::setAssetRoot(path)`（SDK 自由函数）；模型/纹理查找接入；未设置时保持旧 cwd 行为；默认 shader 集（SDK）与工程 shader 集两套解析，供场景预览/运行预览使用 |
| 项目属性与引擎组成（规划） | 公共头 `<engine/EngineProperties.hpp>`；`Engine` 持有 `EngineProperties`，由图像部分 `GraphicsSystem` 与音频部分 `AudioSystem` 组成；生成 `Generated/EngineProperties.hpp`；`data.json` v2（v1 迁移）——详见[项目属性与引擎组成](project-properties.md) |
| 编辑器接缝 | `window()`、`EngineRenderContext` + `renderContext()`、`setUiOverlay()`、`root2D()`、`reloadSceneAssets()`、`setSceneRoots()`、`setPreviewCamera()`、`setPaused()`（均已实现；前四项用于 ImGui 覆盖层，中间三项用于 Scene/Game 预览切换，`setPaused()` 用于 Game 预览 Start/Stop） |
| 工具链一致性 | SDK 记录 MinGW/C++17/运行库标识，编辑器构建前校验 |
| 动画接入（编辑器剩余） | 读取模型骨骼/clip 列表；预览对象 `AnimatorProp`；Inspector 控制与运行态只读显示；校验 `skinVertex`；SDK 头文件打包 `Skeleton.hpp`/`AnimatorProp.hpp`；`.egm` 骨骼/动画块后续 |
| 日志（可选） | 引擎错误/告警回调，供 ConsolePanel 显示 |

已有：双根构造、behavior 生命周期（含 `onInit` 与后序回调）、`update(dt)`、2D 绘图、光追开关、`sceneMutex_`、Assimp 路径骨骼/蒙皮/动画与 `AnimatorProp`/`AnimationRuntime`、GPU/CPU 蒙皮、默认 shader 蒙皮变体。

## 13. 里程碑

| 里程碑 | 内容 | 验收 |
| --- | --- | --- |
| P0 数据层 | `Objects/` schema、读写/校验、Object 面板 | 新建工程生成所需目录与文件；可保存重开 |
| P1 共享库与 SDK | engineg.dll、导出宏、CMake config、资产根 | 一个外部工程只靠 SDK 编译并运行 |
| P2 生成器 | Objects → Generated/Classes + EngineState + main | 生成工程编译，3D+2D+pipe 正确 |
| P3 编辑器壳 | ImGui、预览、资产根切换 | 空工程可预览并编辑 |
| P4 编辑闭环 | 面板/撤销/管道/脚本/Generate/Build/Run | 从空工程搭出并运行 |
| P5 导出导入 | zip 导出/导入、新建工程 | 异机导入到新文件夹后可重新生成并构建 |
| P6 模型与动画 | 编辑器侧非 egm 导入（依赖复制、骨骼/clip 列表）、AnimatorProp Inspector/预览/skinVertex 校验 | 带骨骼动画的模型可导入、生成、运行 |
| P7 打磨 | 模型/动画 Inspector、2D 手柄、验收 | 见各节 |
| P8 管线图（基础已完成） | Camera → GraphicPipe → Canvas 节点图；image/int 类型端口、两个圆角区域、单入单出、箭头、右键切断、属性管道与映射图传入渲染器 | 图与数据/校验一致；图编辑可保存、重开并正确生成代码 |
| P9 图像工具（下一步） | 右键菜单中的 Invert / Blend / Split 与固定输入 Color / Value / Image 节点；管线持久化与拓扑排序；离屏 image render graph | 工具节点可连线、校验、保存；预览与运行时按图显示处理后的图像 |
| P10 项目属性与引擎组成（规划） | `EngineProperties` 公共类型、`Engine` 拆为图像/音频两部分、`data.json` v2 与 v1 迁移、`EngineProperties.hpp` 生成 | 生成程序按工程属性创建窗口/音频；`Engine` 两部件接口贯通；编辑器往返与迁移测试通过 |

## 14. 风险与待确认

- **骨骼/动画范围**：引擎已实现 Assimp 路径的内嵌 clip + `AnimatorProp` + LBS 蒙皮；`.egm` 骨骼/动画块、编辑器/SDK 接入后续；混合树/IK/morph/外部动画文件/根运动不在当前范围；
- **SDK 工具链**：CMake/gcc/glslc 不打包；发布阶段按地区镜像 → 代理 → GitHub 自动获取，具体版本与校验方案待定；
- **场景预览用默认 shader、运行预览用工程 shader**：需要引擎支持两套 shader 解析；v4 不做运行预览热重载；自定义 shader 的 `skinVertex` 变体编译规则待定；
- **模型导入**：非 egm 格式覆盖清单与依赖文件（纹理等）复制规则需在实现前确定；`.egm` 骨骼动画晚于编辑器首版；
