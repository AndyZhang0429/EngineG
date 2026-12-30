# EngineG 编辑器设计

> 语言：简体中文 · [English (United States)](../../../en-US/design/details/editor.md)
> 状态：v4 草案（2026-12-28 更新）。v4 取代 v3。
> 代码文档：[src/editor](../../help/develop/src/editor/README.md)
> 相关文档：[开发计划](../plan.md) · [编辑器功能设计](editor-function.md) · [编辑器 UI](editor-ui.md) · [Git 检视面板](git-review.md)

## 概述

编辑器是 EngineG 项目的代码生成型创作工具：它编辑物体与引擎状态、管理脚本、通过管线图连接相机与画布、预览结果，并生成可使用随附 SDK 编译的运行时项目。

## 设计细节

- 项目真源与生成物分离；编辑器维护真源，代码生成器维护生成物。
- 编辑器使用发行版随附的引擎库与 SDK 构建项目。
- 编辑器内的预览、构建与运行围绕生成的运行时项目展开；构建和运行在后台任务中执行。
- 编辑器采用停靠式界面；场景、游戏和 2D 布局共享项目对象与选择。
- 已实现的骨骼、动画与脚本等系统通过生成契约接入；项目属性、引擎组成与项目导出/导入按规划分阶段接入。

### 1. 结论摘要

编辑器仍然是**代码生成型**，项目由三块组成：

```mermaid
flowchart TB
    objects["Objects/<br/>engine.json（引擎状态）+ &lt;id&gt;.json（物体）"]
    data["data.json<br/>项目属性：name / target；engine.graphics.window 窗口默认值，engine.audio 音频默认值，engine.logic 逻辑帧率"]
    scripts["Scripts/<br/>行为脚本源码（仅在编译期使用，不拷贝到运行期）"]
    assets["Assets/<br/>运行期资产：Images / Models / Shaders / …"]
    edit(["编辑器编辑"])

    objects --> edit
    data --> edit
    scripts --> edit
    edit --> generated["Generated/<br/>Classes/&lt;Class&gt;.cpp + EngineState.cpp + main.cpp"]
    generated -->|"SDK（engineg.dll）编译"| bin["Bin/<br/>Demo.exe + engineg.dll + 运行期 DLL"]
    assets -.->|"运行期使用"| bin
```

- 没有 Scene、没有 scene 文件、没有 `Scene_Main`；所有物体与引擎状态（roots、pipes）都在 `Objects/`，项目属性（name/target）与引擎属性（`engine.graphics.window`、`engine.audio`、`engine.logic`）在根 `data.json`；引擎属性归 `Engine` 所有，详见[项目属性与引擎组成](project-properties.md)。
- 每个物体生成一个类（3D `BasicObject`、2D `BasicObject2D`），`EngineState` 持有全部物体实例与 `GraphicPipe`。
- 脚本位于根目录 `Scripts/`（不在 `Assets/` 内，运行期不拷贝）；3D 脚本继承 `MonoBehavior`，2D 脚本继承 `MonoBehavior2D`。
- 模型支持 `.egm` 与**非 egm** 导入（glTF/FBX/OBJ/PMX 等）；引擎侧已实现 Assimp 路径的骨骼、蒙皮与动画、`AnimatorProp` 与蒙皮渲染，编辑器的导入与预览接入将在后续完成。
- 编辑器预览不运行脚本；构建并运行时执行 `Bin/<target>.exe`。
- 项目不依赖 EngineG 源码树，使用编辑器随附的 SDK 编译；`.engineg.zip` 导出/导入为规划功能，尚未实现；导入设计为总是新建项目到新文件夹。
- 编辑器与生成程序在运行期都只使用 `Assets/`；`Scripts/` 编译进可执行文件，不拷贝到运行期；运行期分发物为 `Bin/` 与 `Assets/`（保持相对布局）；`Scripts/` 仍随项目源码保存和导出。
- 编辑器**默认不打开任何项目**，启动时显示欢迎面板；没有项目时，构建、预览与运行均禁用。

### 2. 当前引擎现状（设计约束）

| 现状 | 对编辑器的影响 |
| --- | --- |
| `Engine` 接收 3D 根与 2D 根；`BasicObject`/`BasicObject2D` 是两个物体基类 | 项目需要 3D、2D 各一个根；物体按 world 分两类生成 |
| 2D：`Transform2D`、`Rect2DProp`、`CanvasProp`；`GraphicPipe` 绑定 3D 相机与 2D 画布 | `Objects/` 里记录物体；`EngineState` 生成 pipe 成员与绑定；编辑器在管线面板中编辑 |
| 图像 pipe 单输入单输出且没有固定分辨率；画布暴露 `actualWidth/Height`（两个整数），相机 IO 接收 `targetWidth/Height`，通过 `propertyPipes` 连接 | 校验端口类型、单连接与必需输入，并按动态 image 边拓扑排序 |
| 一份映射逻辑图（`PipelineMappingGraph`）交给渲染器；节点只引用已有相机与画布 | 编辑器预览与生成的运行时都传入同一张图，不动态创建相机 |
| 相机的 `rayTracing`/`rayTracingSupersampling`/`raytracingShader` 是每相机字段（超采样为**正整数**：1 表示关闭，2 表示 2×2）；引擎逐相机渲染，可混用光栅与光追；超采样作为该相机光追 dispatch 的 push constant 传入 shader；光追时可指定 JSON 配置中的 `shader` 计算 spv 以替代内置 `rt.comp.spv`，栅格仍使用物体自身的 shader | 超采样必须是 ≥1 的整数；`raytracingShader` 为空时使用内置 shader，非空时必须是 `Assets/Shaders/` 下的 JSON，并声明 `shader` 计算文件 |
| 相机有 `skyboxMode`/`skybox`/`skyboxTime`/`skyboxVariant`/`clearColor` 等每相机字段；`Assets/Skyboxes/` 存放立方体贴图和自定义天空盒定义；引擎逐相机绘制背景，图像工具路径保留相机图像的 alpha | 检视器提供天空盒分组、清除颜色、JSON 路径与两个 int32 shader 参数；校验、代码生成与 F2 引用更新同步接入；详见[天空盒与相机背景设计](skybox.md) |
| `MonoBehavior`/`MonoBehavior2D` 已实现 `onInit/onStart/onUpdate/onReversedUpdate/onRender/onReversedRender/onDestroy`；`Engine` 拥有 attach → init → start → destroy → detach；`onInit` 在窗口与 Vulkan 创建前调用 | 生成类只注册行为脚本；脚本在 `onInit` 中准备网格/clip（不要调用依赖 `Impl` 的 `Engine` 方法）、在 `onStart` 中处理首帧前逻辑、在 `onDestroy` 中处理引擎析构 |
| `Engine::update(dt)` 锁 `sceneMutex_` 并驱动 3D 与 2D；`render()` 在锁内执行 `onRender` 并收集绘制后释放 | 编辑器单线程；生成的项目沿用 `src/test/main.cpp` 的双线程模型 |
| `engineg` 已改为 SHARED（`engineg.dll`），但尚无 `ENGINEG_API` 导出与 SDK 安装/导出；资源查找从 cwd 向上查找 `assets/...` | 还需要接口导出与 SDK 打包，并需要资产根设置（`Assets/`） |
| Assimp 路径已实现骨骼、蒙皮与内嵌 clip 加载；`Mesh` 含 `skeleton/clips/influenceOffsets/influences/revision`；`AnimatorProp`、`AnimationRuntime`、光栅 GPU 蒙皮（含 OIT）与光追 CPU 蒙皮、默认 `mesh_skin.vert.spv` 均已实现；`.egm` 骨骼/动画块、编辑器与 SDK 接入尚未实现 | 编辑器需要读取模型 clip、预览 `AnimatorProp`、校验 `skinVertex`；`.egm` 动画后续实现 |
| `AnimatorProp` 字段：`clip`（空=静止姿态）、`speed`（float）、`loop`、`autoplay`；只读 `time()/duration()/playing()/finished()`；控制 `play()/pause()/stop()/seek()` 在下个动画步生效 | 检视器与预览按此接入；生成代码只写控制字段，不写运行态 |
| `Engine::update` 对每个 3D 物体在本物体 `onUpdate` 之后、子物体之前推进动画；`onReversedUpdate`/`onRender` 中的修改在下一步生效；动画器按 `Mesh` revision 懒绑定 | 编辑器单线程预览可依赖引擎自动推进；不要自行采样动画 |
| `Engine` 已有 `window()`/`root2D()`/`renderContext()`/`setUiOverlay()`/`reloadSceneAssets()`/`setSceneRoots()`/`setPreviewCamera()`/`setPaused()` 以及用于项目图像查找的 `setImageAssetRoot()`；SDK 级 `engineg::setAssetRoot` 与导出仍待补齐 | 编辑器已通过现有接入点承载 ImGui 覆盖层并使用上述预览/资源接入点；SDK 及其资产根入口仍待实现 |
| `Engine` 没有公开的 `updateScene` 或加锁接口 | 脚本不能从旁路线程修改物体树；编辑器单线程，无并发 |
| 仓库根 `scripts/` 为 Python 工具；`src/test/scripts/` 为编辑器之前的脚本 | 项目脚本固定在根目录 `Scripts/`，不放进运行期 `Assets/` |

### 3. 项目模型（真源）

- 项目根目录的判定条件是 `data.json` 与 `Objects/engine.json` 同时存在。
- **没有 scene 概念**：没有 scene 文件、没有 Scene 类、没有场景切换；项目就是一组物体加一份引擎状态。
- 根 `data.json`：`format/version/name/target` 加上引擎属性 `engine`（`graphics.window` 为默认窗口位置、尺寸、标题与可调整大小；`audio` 为启动主音量与静音），格式版本 2（v1 的顶层 `window` 在读取时自动迁移）。
- `Objects/engine.json`：`format/version/roots{world3D,ui2D}/pipes[]`，格式版本 1；`pipes` 只定义 pipe 资源（id、尺寸，**没有名字**），**不保存绑定**。
- `Objects/<id>.json`：`id/name/class/world/parent/children/transform/transform2D/props/behavior`。
- `roots` 指向 3D、2D 各一个根物体；`children` 决定顺序；根物体的 `parent=0`。
- **没有 `kind`**：`props` 是属性集合（`mesh/shader/camera/light/graphicPipeInput/animator/rect/canvas` 等键），物体能力由 props 集合决定；`behavior` 是脚本路径数组（例如 `Scripts/CameraOrbit`）；`class` 是必需的物体类名。
- 模型可以包含骨骼、蒙皮与动画 clip；当前由 Assimp 路径支持（非 egm），`.egm` 骨骼/动画块后续实现；导入器复制到 `Assets/Models/`，不强制转换为 `.egm`。
- **绑定方向：相机/画布引用 pipe**：相机 props 的 `graphicPipeInput.pipe` 与画布 props 的 `canvas.pipe` 指向 pipe id；每个相机/画布最多一个 pipe，每个 pipe 最多被一个相机和一个画布引用。
- 详细 schema 见[项目结构设计](project-structure.md#2-objects物体与引擎状态真源)第 2 节。

#### 3.1 真源与产物

| 路径 | 所有者 | 手改 | 入库 |
| --- | --- | --- | --- |
| `data.json`、`Objects/engine.json`、`Objects/<id>.json` | 编辑器 | 不建议 | 是 |
| `Assets/**`（Images/Models/Shaders/…） | 用户 | **是** | 是 |
| `Scripts/**` | 用户 | **是** | 是 |
| `Generated/**` | 生成器 | **否** | 按 `.gitignore` 忽略；导出包不包含（导入时重新生成） |
| `CMakeLists.txt`、`.gitignore` | 编辑器一次性生成 | 可改 | 是 |
| `Bin/**` | 构建 | — | 否（不导出） |

编辑器的布局、最近项目等本地状态存放在 `%APPDATA%/EngineG/editor.json`，不污染项目结构；界面语言也保存在该文件的 `uiLanguage` 字段中。界面文案的 JSON 组织、`Strings` 接口和新增语言流程见[编辑器本地化（Strings）](editor-localization.md)。

### 4. 编辑器架构

#### 4.1 模块

```mermaid
flowchart TB
    editor["engineg_editor (ImGui)"]
    editor --> core["Editor.cpp / Editor.hpp / EditorShared.hpp<br/>主循环、项目生命周期、共享工具"]
    editor --> panels["panels/<br/>对象 / 检视器 / 项目 / 场景 / 游戏 / 2D 布局 / 弹窗"]
    editor --> build["build/<br/>BuildJob（异步共享状态）、EditorBuild（后台构建、CMake、构建弹窗）"]
    editor --> runtime["runtime/<br/>EditorRuntime（运行时模块生命周期）"]
    editor --> preview["preview/<br/>PreviewWorld、GamePreviewWorld、EditorPreview（视图切换与编辑器相机）"]
    editor --> project["project/<br/>Objects/ 读写与校验"]
    editor --> codegen["codegen/<br/>CodeGenerator 生成器 + EditorCodegen（编辑器增量生成服务）"]
```

完整源码结构以仓库中的 `src/` 目录为准。

#### 4.2 代码生成与 SDK

- 编辑器调用内置的 `engineg_codegen`（静态链接）读取 `Objects/`、写入 `Generated/`。
- 编辑器进程本身链接随发行版分发的 `engineg.dll`；项目也用同一个 SDK 编译（详见[项目结构设计](project-structure.md#5-编辑器发行版与-sdkenginegdll)第 5 节）。
- 编辑器不读取 EngineG 源码树；SDK 路径由编辑器自身的安装目录推导，可在设置中覆盖。

#### 4.3 线程

- **编辑器 UI / 渲染主线程**：

  UI 对预览物体的修改发生在 `update` 与 `render` 之间，没有并发。
- **后台构建线程**：**构建**与**开始**把代码生成（基于项目快照）和 CMake 放到后台线程，通过原子阶段标志与完成标志同主线程同步；主线程只轮询结果、显示构建弹窗并完成引擎根切换。
- **运行时模块加载**：编辑器在主线程加载生成的运行时模块、创建 `EngineState`，并完成行为生命周期与根切换，避免渲染线程与运行时用到的物体树发生并发访问。
- **生成的项目：默认双线程**（对齐 `src/test/main.cpp`）：逻辑线程按 `engine.logic.frameRate` 固定步进（每步 `1 / frameRate` 秒），每轮泵送窗口事件以保持窗口与输入响应，渲染线程调用 `render()`；`Engine` 内部用 `sceneMutex_` 保护。
- 编辑器不再发送 `updateScene`：引擎没有公开的加锁入口；脚本只能在引擎回调线程修改物体与属性；若需要后台线程计算，结果应排队到 `onUpdate` 中应用。
- 脚本的 `onInit` 在 `Engine` 构造早期、窗口与 Vulkan 创建之前调用（可准备网格/clip，不要调用依赖 `Impl` 的 `Engine` 方法）；`onStart` 与 `onDestroy` 分别在 `Engine` 构造与析构线程中调用；`onUpdate`/`onReversedUpdate` 在逻辑线程调用；`onRender`/`onReversedRender` 在渲染线程调用。

#### 4.4 引擎组成与项目属性

- `Engine` 由**图像部分**（窗口、Vulkan、渲染与图形资源）与**音频部分**（OpenAL Soft、解码、声源、声学与 EFX）组成，两部分共享 `EngineState` 物体树与行为生命周期。
- 引擎属性 `EngineProperties` 由 `Engine` 在构造时持有（`engine.properties()` 只读），分为 `graphics`（默认窗口位置、尺寸、标题与可调整大小）、`audio`（启动主音量与静音）与 `logic`（逻辑帧率）；全局音频设置与节点图保存在 `Objects/engine.json` 的 `audioPipeline` / `audioTools` / `audioLinks` 中。
- 生成器从 `data.json.engine` 生成 `Generated/EngineProperties.hpp`，生成的 `main.cpp` 将其传给 `Engine`；运行期不读取 `data.json`。
- 编辑器内嵌的 Scene/静态 Game 预览 `Engine` 不套用项目的默认窗口位置与大小，而使用编辑器预览属性；预览不播放音频，只有“开始”运行游戏测试时才输出声音。构建后的生成程序才使用项目属性。
- 数据 schema、v1→v2 迁移、`Engine` 两部分的接口与生命周期详见[项目属性与引擎组成](project-properties.md)。

### 5. 编辑器界面

#### 5.1 面板

| 面板 | 职责 |
| --- | --- |
| `ObjectsPanel` | 3D、2D 两棵树；右键菜单向当前物体添加可行的子物体（3D：空对象/网格/相机/光源；2D：空对象/矩形/画布；相机预设同时带 `camera` 与 `graphicPipeInput`）；重命名、复制、删除、拖拽更改父级；**没有 scene、没有 kind 节点**；顶部不再保留添加预设下拉框。 |
| `InspectorPanel` | 名称、类名、world、变换或 Transform2D；**Unity 风格的可折叠组件块，字段缩进在组件下**；**变换是内置属性，不能删除**；**添加属性...** 按 world 添加或删除 mesh/shader/camera/light/graphicPipeInput/animator/rect/canvas；每个属性块都有**移除**按钮；接受从文件面板拖入的模型路径与着色器配置；模型的骨骼/clip 列表；动画器（clip 可为空，speed/loop/autoplay）；**行为脚本路径列表**（附加脚本... / 移除 / 上移 / 下移，接受拖入 .hpp）；不显示脚本字段。 |
| `ScenePanel` / `GamePanel` | 中央区域中的场景编辑与游戏视图；两者同时可见时同时渲染；游戏面板的**开始**/**停止**运行真实生成的代码与脚本。 |
| `Layout2DPanel` | 独立的 2D 布局视图；**编辑画框**默认为方形（1:1），可切换比例；直接拖动或缩放 2D 物体；运行期窗口比例与编辑画框无关。 |
| `PipelineGraphPanel` | 可视化管线图：相机、画布与**反相**/**混合**/**分离**/**复制**/**颜色**/**数值**/**图像**工具节点；属性框与 IO 框是两个圆角矩形，输入在左、输出在右；端口有 image/int 类型，单入单出；图像管道没有固定大小；右键点击管道可切断，在空白处打开的菜单可创建节点并编辑参数；顶部提示未显示在图中、缺少 `graphicPipeInput` 的相机，并可一键补齐；映射图在预览与运行期都交给渲染器。 |
| `FileBrowserPanel` | 浏览项目的 `Assets/` 与 `Scripts/` 文件树；可将文件拖到网格、着色器或图像路径字段，或拖到检视器的行为脚本区域以附加 `.hpp` 脚本；单击选择，`F2` 重命名文件或文件夹（同步项目引用；脚本 `.hpp`/`.cpp` 同步类名与行为脚本；保护必需目录并拒绝重名）；**视图 → 文件** / `Ctrl+6`。 |
| `AssetsPanel` | 浏览 `Assets/`：Images、Models、Shaders 等（运行期资产）；导入非 egm 模型（复制模型及其依赖到 `Assets/Models/`，并读取骨骼/动画列表）；导入图片时复制到 Images。 |
| `ScriptsPanel` | 递归列出 `Scripts/**/*.hpp`（3D、2D 与未知分类，缺少 .cpp 的提示，被引用次数）；新建 3D/2D 脚本模板，删除脚本（同时解除物体上的引用），附加到当前选中的物体；不放在 `Assets/` 下。 |
| `ProjectPanel` | `data.json` 的 name/target 与引擎属性（`engine.graphics.window` 默认窗口位置、尺寸、标题与可调整大小；`engine.audio` 的 `masterVolume/muted`；`engine.logic.frameRate`）、`engine.json` 的 roots/pipes 摘要；校验与状态；**构建**入口；构建与代码生成通过异步弹窗进行，不显示构建日志面板。 |
| `ConsolePanel` | 生成器、CMake 与运行输出。 |
| `CodePanel` | 只读预览选中物体的 `Generated/Classes/<Class>.cpp` 或 `EngineState`。 |
| `WelcomePanel` | 新建项目、打开项目、导入压缩包、最近的项目。 |
| `StatsPanel` | 3D/2D 物体数，相机/画布/pipe 数，帧时间。 |

规划在 `1.1.0` 交付的 Git 检视面板在面板区提供仓库状态、更改、提交和历史入口，在中央停靠区提供只读的文本/图像差异、物品级差异与冲突合并视图；它与编辑器状态的协调规则见[Git 检视面板](git-review.md)。

规划中的音视频导出为 Camera 与 Recorder 属性块各增加一个位于右上角的下拉框，用于在 Preview (Default) 与 Export (Default) 两套配置之间切换；该下拉框只切换当前编辑的配置集，不决定预览或导出实际使用哪套配置。详见[音视频导出设计](audio-video-export.md)。

**默认不打开项目**：编辑器启动时只显示欢迎面板（新建、打开、导入、最近的项目）；未打开项目时，对象、检视器、预览、项目、控制台与代码面板禁用，构建、运行与导出也禁用。新建项目前不创建项目目录；导入按第 9 节新建项目到新文件夹。

#### 5.2 编辑与撤销

命令采用快照式，写入 `Objects/` 并同步预览：

| 操作 | 命令 |
| --- | --- |
| 编辑变换、`Transform2D` 或属性 | `SetTransformCommand` / `SetPropertyCommand` |
| 添加或删除 props | `AddPropCommand` / `RemovePropCommand` |
| 新建或删除物体（含子树与子物体顺序） | `CreateObjectCommand` / `DestroyObjectCommand` |
| 重设父级、同级重排、重命名或修改类名 | `ReparentCommand` / `ReorderCommand` / `RenameCommand` / `SetClassCommand` |
| 附加、移除或重排脚本（行为脚本路径数组） | `AttachBehaviorCommand` / `DetachBehaviorCommand` / `ReorderBehaviorsCommand` |
| 新建、删除或修改 pipe 定义 | `CreatePipeCommand` / `DeletePipeCommand` / `SetPipeCommand` |
| 相机或画布绑定 pipe（写 `props.graphicPipeInput.pipe` / `props.canvas.pipe`） | `SetObjectPipeCommand` |
| 修改项目属性与引擎属性（`data.json` 的 `name/target/engine.graphics.window/engine.audio/engine.logic`） | `SetProjectCommand` |
| 修改引擎状态（roots 之外的 pipes 等） | `SetEngineStateCommand` |

- 根物体不可删除，也不能修改 parent；删除 pipe 前，先清空引用它的相机/画布上的 `props.graphicPipeInput.pipe` / `props.canvas.pipe`。
- 拖拽数值在 `IsItemDeactivatedAfterEdit` 时提交一次。
- 保存点通过比较 `CommandStack` 当前游标与保存时的游标确定。
- 撤销与重做不触发代码生成或构建。

#### 5.3 保存与校验

- 保存时写 `data.json`、`Objects/engine.json` 与各物体的 `<id>.json`：先写 `.tmp` 再替换；删除物体时同时删除文件。
- 编辑器内校验（与生成器规则相同）：根与父子关系一致、id 与文件名一致、类名唯一、world 与 props 匹配、props 键合法、行为脚本路径指向的脚本存在且基类匹配、绑定方向与 pipe 唯一性（引用写在相机/画布的 props 上）、pipe 引用合法。
- 动画校验：`animator` 所在物体没有 `mesh` 时给出警告；`clip` 为空合法（静止姿态）；`clip` 非空但不在模型 clip 列表中时给出警告（脚本可能在 `onInit` 中注入 clip）；模型没有骨骼或动画时给出警告；蒙皮网格所用 shader 缺少可用的 `skinVertex` 时给出警告。
- 校验失败会阻止构建；错误与位置列在项目面板中。
- 2D 同组 z 重复、未绑定 pipe、相机未绑定画布、`mesh` 无 `shader`、`graphicPipeInput` 无 `camera`、`raytracingShader` 配置或计算文件不存在等情况会给出警告。

### 6. 代码生成（摘要）

完整契约见[代码生成规范](codegen-spec.md)。

- 每个物体生成 `Generated/Classes/<Class>.hpp/.cpp`；类名即文件名，在项目内唯一。
- 3D 类继承 `BasicObject`；2D 非根类继承 `BasicObject2D`，2D 根类继承 `Root2D`。
- 物体类的基类由 `props` 决定：`mesh`→`MeshProp`、`shader`→`ShaderProp`、`camera`→`CameraProp`、`light`→`LightProp`、`graphicPipeInput`→`GraphicPipeInputProp`、`animator`→`AnimatorProp`、`rect`→`Rect2DProp`、`canvas`→`CanvasProp`；没有 `kind`。
- `behavior` 路径列表按 `MonoBehavior`/`MonoBehavior2D` 混入；有行为脚本时生成四个 `using` 与析构函数 `destroyBehaviors()`；构造函数只调用 `setOwner` 与 `registerBehavior`；不生成 `onInit`，由脚本自行重写，`Engine` 在构造时调用。
- `props.animator` 生成 `AnimatorProp` 成员；生成器只写 `clip/speed/loop/autoplay`（默认值 `""/1.0/true/true`），不写 `time/duration/playing/finished`，也不自动选择 clip；动画由引擎推进。
- `Generated/EngineState` 持有全部物体与 pipe 成员，装配 `const_children`，并按相机/画布 props 中的 pipe id 绑定 `camera.pipe` / `canvas.canvas.pipe`；对外暴露 `root3D()`、`root2D()`；**没有 Scene 类**。
- **规划中的项目属性生成**：由 `data.json.engine` 生成 `Generated/EngineProperties.hpp`，并相应调整 `Generated/main.cpp`；目标 `main.cpp` 定位 exe 所在 `Bin/` → 项目根 → `Assets`，调用 `engineg::setAssetRoot`，再构造 `EngineState` 与携带 `projectEngineProperties()` 的 `Engine`（图像与音频两部分随之初始化），并启动逻辑/渲染线程。
- 生成物可以整体重建；`.manifest.json` 记录所有权。

### 7. 预览

#### 7.1 模式

| 模式 | 内容 | 相机 |
| --- | --- | --- |
| **场景预览** | `Objects/` 中的 3D 物体（按 props，排除项目相机）加编辑器自由相机；没有 2D；固定使用 SDK 默认 shader（默认 `mesh.json` 含 `skinVertex`） | 编辑器相机 |
| **运行预览** | 项目 3D（含相机）、项目 2D（rect/canvas）与 pipes；使用项目的 `Assets/Shaders` | 项目相机 |

- 场景、游戏与 2D 布局是中央 Dock 区域中可拆分且可停靠的面板；默认以标签页形式停靠，拖成多个格子时场景与游戏可同时显示。
- 场景单独显示时使用场景预览世界与编辑器相机；场景与游戏同时显示时，两者共享游戏预览/运行世界：场景使用编辑器相机，游戏使用项目相机或运行时相机，互不覆盖。
- 预览不运行脚本；游戏面板的**开始**会异步构建并加载生成项目的运行时模块，真正运行生成的类与 `Scripts/` 中的脚本；**停止**销毁运行时并恢复预览。构建进度在独立弹窗中显示。
- 游戏未运行时，预览不执行项目脚本；`AnimatorProp` 仍由引擎 update 推进，并可在检视器中查看与控制。
- 场景单独预览使用 SDK 默认 shader；运行及共享的游戏世界使用项目的 `Assets/Shaders`，蒙皮要求 shader 配置含可用的 `skinVertex`（默认模板已包含）。
- 运行中游戏的 2D 与画布通过 `Engine::setContentViewport` 映射到游戏面板；场景与 2D 布局不显示运行时的 2D UI。
- 分屏双视图当前基于同场景多相机；引擎的多相机光追与透明 OIT 仍是既有的单相机路径，后续可以单独增强。

#### 7.2 预览世界与资产

- 启动时创建稳定的预览根 `root3D`、`root2D` 与持久的 `EditorCamera`；`Engine` 只构造一次，根指针不切换。
- 打开项目：将资产根设为 `<Project>/Assets`；清空并重建预览根的子物体与 pipes；调用 `Engine::reloadSceneAssets()`（清空网格缓存，重新加载纹理与描述符集）。
- 预览物体使用编辑器侧的通用原型（`PreviewGroup3D`/`PreviewMesh3D`/`PreviewCamera3D`/`PreviewLight3D`；`PreviewGroup2D`/`PreviewRect2D`/`PreviewCanvas2D`），不生成类、不挂脚本；带 `animator` 的 `PreviewMesh3D` 带有 `AnimatorProp`，可播放模型内嵌动画。
- 停止状态下的游戏/场景预览中，项目相机一律强制光栅化，不启用**光线追踪**；只有点击**开始**加载生成的运行时后，运行时相机才按项目的**光线追踪**设置执行光追。
- 预览的物体、pipes 与编辑器相机必须比 `Engine` 生命周期更长。
- 预览不修改 `Objects/`，也不自动保存。
- 场景预览与运行预览使用不同的 shader 集：引擎需要支持“SDK 默认 shader 集”与“项目 `Assets/Shaders`”两套解析（切换模式时切换或重建相应资源）；v4 不做 shader 热重载，运行预览中的 shader 修改需要重新打开项目，或等待后续加入资源重载。

#### 7.3 输入

- 场景窗口工具条提供**观察**、**移动**、**旋转**、**缩放**（顶部工具菜单已移除）；移动与旋转使用世界轴，缩放使用物体本地轴，三轴保持 Unity 风格的红/绿/蓝；移动有三轴箭头与三个带透视的平面移动方块，缩放有三轴方块、三个带透视的平面缩放方块以及中心整体缩放方块，旋转有三轴旋转环；工具拖拽基于相机射线与屏幕投影计算。
- 右键拖拽环视、WASD/QE 移动、中键平移、滚轮推拉（场景预览）；左键拖拽非操纵器区域可环绕相机（无论是否选中物体）；单击场景中的网格物体（或灯光/相机图标）会选中它，单击空白处取消选择，Esc 也可以取消选择；网格拾取使用相机射线与模型三角面求交，选中最近的交点。
- 选中的 3D 物体会绘制细线、半透明的橙色世界空间包围盒高亮（若选中的是 Group，则合并其子树中所有网格的包围盒）；选中的灯光或相机则在场景图标外绘制高亮环。
- ImGui 捕获输入时相机不动；运行预览不提供自由相机。
- 输入由引擎回调维护；ImGui 后端回调链式安装在 Engine 之后。

#### 7.4 动画预览

- 模型导入后，编辑器从 `Mesh::skeleton` / `Mesh::clips` 读取骨骼与 clip 名称，供检视器的 clip 下拉框使用；`.egm` 尚无骨骼/动画数据（会给出提示）。
- 添加 `animator` 属性时默认为 `clip=""`、`speed=1.0`、`loop=true`、`autoplay=true`；空 clip 显示静止姿态，编辑器不自动选择第一个 clip。
- 预览物体由引擎的 `Engine::update` 推进 `AnimatorProp`；检视器提供 clip/speed/loop/autoplay 编辑与播放控制（play/pause/stop/seek），并只读显示 `time()/duration()/playing()/finished()`；不做时间轴或关键帧编辑。
- 预览不执行脚本，因此不显示脚本在 `onInit` 中动态加载的模型或动态生成的 clip；这些只在构建并运行时出现。
- 场景预览的 SDK 默认 shader 已含蒙皮变体；运行预览使用项目的 `Assets/Shaders`，若配置缺少可用的 `skinVertex`，蒙皮网格会回退到绑定姿态并给出警告（详见[骨骼动画系统设计（引擎侧）](skeletal-animation.md)）。

### 8. 构建、运行与 SDK

- 编辑器随发行版提供 SDK：`engineg.dll`（只打包 DLL，不打包导入库）、头文件、`EngineGConfig.cmake` 与默认资产；**CMake、gcc、glslc 不打包**。
- 项目的 `CMakeLists.txt` 使用 `find_package(EngineG CONFIG REQUIRED)` 与 `engineg_add_project(<target>)`，无需 EngineG 源码树。
- 构建流程：

- 构建中间文件位于 `Bin/build`；最终 exe 与 `engineg.dll`/依赖位于 `Bin/`；`Bin/` 不导出；构建目标递归编译 `Generated/**/*.cpp` 与 `Scripts/**/*.cpp`，`Scripts/` 只作为源码与 include 根，不拷贝到 `Bin/`。
- 运行 `Bin/<target>.exe`；生成程序按 exe 路径定位 `Assets`（优先 exe 同目录，否则父目录，以兼容 `Bin/` 布局与运行包布局），不依赖编辑器设置的当前工作目录。
- 内置光追使用 compute 着色器：设备支持 Vulkan 1.2 以及 `VK_KHR_acceleration_structure`/`VK_KHR_ray_query` 时，使用 BLAS/TLAS + ray query 的硬件遍历（`rt_hw.comp.spv`）；否则回退到 `rt.comp.spv` 的软件三角形求交。当前硬件路径每帧重建加速结构；自定义 RT compute shader 仍按自定义管线运行。
- 游戏打包：**项目 → 打包游戏（到...）** 选择项目之外、已存在的空文件夹；先完成完整代码生成与构建，再把 `<target>.exe`、`Bin/` 中的运行期 DLL（排除 `<target>Runtime`）与 `Assets/` 复制到目标文件夹；目标文件夹本身即可运行，不包含编辑器、CMake、编译器、`Generated/`、`Scripts/`、`Objects/`，不做单文件封装。
- 目标工具链必须与 SDK 的 `engineg.dll` 一致（C++17、相同的 MinGW 版本与运行库）；编辑器在构建前校验并报错。
- CMake、gcc、glslc 使用本机安装，并在编辑器设置中指定路径；当前不打包，也不自动下载。
- 发布阶段自动获取（以后实现，详见[项目结构设计](project-structure.md#54-发布阶段工具自动获取以后实现)第 5.4 节）：按地区/语言选择本地镜像，失败时回退到 fastgit.cc 类代理，再回退到 GitHub；每个工具固定版本并校验校验和或签名，安装到编辑器工具缓存。
- 默认 shader 在创建项目时复制进 `Assets/Shaders`（包括 `mesh.json` 的 `skinVertex` 与 `mesh_skin.vert.spv`）；若用户修改 shader 源文件，构建时用系统 glslc 重新生成 `.spv`；默认蒙皮变体按引擎约定用 `-DSKINNING=1` 编译。
- ImGui 通过 LibraryLoader 的 `imgui` 包提供（docking 分支；后端源码随包安装在 `imgui/backends`）；编辑器构建开关 `ENGINEG_BUILD_EDITOR` 默认为 ON。

### 9. 导出与导入压缩包

> 状态：规划中的目标设计（尚未实现）。当前编辑器支持 **项目 → 打包游戏（到...）**，但不支持项目压缩包导出/导入。

- 菜单为**文件 → 导出项目...** / **导入项目...**；导出文件名为 `<ProjectName>.engineg.zip`。
- 导出前保存 `data.json`、`Objects/`、`Assets/` 与 `Scripts/`。
- 导出内容：`Assets/**`、`Scripts/**`、`Objects/**`、`data.json`；**不包含** `Bin/`、`Generated/`、`CMakeLists.txt`、`.gitignore` 与 SDK；`Scripts/**` 属于项目源码，进入导出包，但不进入运行期拷贝。
- 导入：解压到临时目录 → 校验（无绝对路径、`..` 与符号链接；校验 `data.json` 与 `Objects/engine.json` 的格式/版本）→ **选择一个新的空文件夹新建项目**（不覆盖、不合并已有项目）→ 移入 → 打开项目（加载 Objects 数据、校验、重新生成 `Generated/`、`CMakeLists.txt`、`.gitignore`；`Scripts/` 可以为空，缺失时创建空目录）。
- 导入不执行脚本或可执行文件；由用户确认后再构建或运行。
- ZIP 使用 zlib；临时包写入后原子替换；不包含 SDK。

### 10. 脚本（摘要）

- 项目脚本固定放在根目录 `Scripts/`（编译期源码，不放进 `Assets/`，也不进入运行期拷贝）；编辑器之前的样例位于 `src/test/scripts/`；仓库根 `scripts/` 仅存放 Python 工具。
- 3D 脚本继承 `MonoBehavior`，2D 脚本继承 `MonoBehavior2D`；生成的类按 `behavior` 路径通过 `registerProperty` 混入。
- `onInit` 在 `Engine` 构造早期、窗口与 Vulkan 创建之前调用（可准备网格/clip，不要调用依赖 `Impl` 的 `Engine` 方法）；`onStart` 在首帧之前；`onDestroy` 在 `Engine` 析构内；`onUpdate/onRender` 与后序 `onReversedUpdate/onReversedRender` 按树遍历；生命周期由 `Engine` 拥有。
- 脚本不在编辑器预览中运行；生成的项目默认使用双线程。
- 完整规则见[脚本设计](script.md)。

### 11. ImGui 集成

- ImGui 通过 LibraryLoader 的 `imgui` 包下载并编译（`IMGUI_DOCKING=ON` 选择 docking 分支）；应用只编译需要的 GLFW/Vulkan 后端源码，`ENGINEG_BUILD_EDITOR` 默认为 ON。
- 初始化顺序：预览根与 `Engine`（窗口、Vulkan）→ ImGui 上下文 → GLFW 后端 → 描述符池 → Vulkan 后端（RenderPass = 引擎合成 pass）。
- 覆盖层在合成 pass 的 `drawUiRects` 之后绘制；栅格与光追两条路径都覆盖。
- 使用 `DockSpaceOverViewport(..., PassthruCentralNode)`。
- 字体：先查 `src/editor/resources/fonts/`，再回退到系统的 `msyh.ttc`，最后回退到默认字体。
- 关闭顺序：ImGui 后端 Shutdown → 描述符池 → `Engine` 析构 → 预览世界析构。
- 多视口已关闭；接受 IME 与组合输入串的限制。

### 12. 引擎侧改动（编辑器前提）

| 改动 | 内容 |
| --- | --- |
| 共享库化 | `engineg` 已是 SHARED；剩余工作：导出 `ENGINEG_API`、SDK 安装/导出、`EngineGConfig.cmake`（让 `EngineG::engineg` 直接指向 DLL，MinGW 直接链接，不打导入库）；编辑器发行版带 `engineg.dll` 与头文件 |
| 资产根 | `engineg::setAssetRoot(path)`（SDK 自由函数）；接入模型与纹理查找；未设置时保留旧的 cwd 行为；SDK 默认 shader 集与项目 shader 集两套解析，供场景预览与运行预览使用 |
| 项目属性与引擎组成（规划） | 公共头文件 `<engine/EngineProperties.hpp>`；`Engine` 持有 `EngineProperties`，由图像部分 `GraphicsSystem` 与音频部分 `AudioSystem` 组成；生成 `Generated/EngineProperties.hpp`；`data.json` v2（v1 迁移）——详见[项目属性与引擎组成](project-properties.md) |
| 编辑器接入点 | `window()`、`EngineRenderContext` + `renderContext()`、`setUiOverlay()`、`root2D()`、`reloadSceneAssets()`、`setSceneRoots()`、`setPreviewCamera()`、`setPaused()`（均已实现；前四项用于 ImGui 覆盖层，中间三项用于场景/游戏预览切换，`setPaused()` 用于游戏预览的开始/停止） |
| 工具链一致性 | SDK 记录 MinGW/C++17/运行库标识，编辑器在构建前校验 |
| 动画接入（编辑器剩余） | 读取模型骨骼/clip 列表；预览物体使用 `AnimatorProp`；检视器提供控制与运行态只读显示；校验 `skinVertex`；SDK 头文件中打包 `Skeleton.hpp`/`AnimatorProp.hpp`；`.egm` 骨骼/动画块后续实现 |
| 日志（可选） | 引擎错误/告警回调，供 `ConsolePanel` 显示 |

已有：双根构造、行为生命周期（含 `onInit` 与后序回调）、`update(dt)`、2D 绘图、光线追踪开关、`sceneMutex_`、Assimp 路径骨骼/蒙皮/动画与 `AnimatorProp`/`AnimationRuntime`、GPU/CPU 蒙皮、默认 shader 蒙皮变体。

### 13. 里程碑

| 里程碑 | 内容 | 验收 |
| --- | --- | --- |
| P0 数据层 | `Objects/` schema、读写与校验、对象面板 | 新建项目生成所需目录与文件；可保存并重新打开 |
| P1 共享库与 SDK | engineg.dll、导出宏、CMake 配置、资产根 | 外部项目仅依靠 SDK 即可编译并运行 |
| P2 生成器 | Objects → Generated/Classes + EngineState + main | 生成的项目可以编译，3D、2D 与 pipe 工作正确 |
| P3 编辑器壳 | ImGui、预览、资产根切换 | 空项目可以预览并编辑 |
| P4 编辑闭环 | 面板、撤销、管线、脚本、生成、构建与运行 | 从空项目搭建并运行 |
| P5 导出导入（规划） | zip 导出/导入、新建项目 | 在另一台机器上导入到新文件夹后，可重新生成并构建 |
| P6 模型与动画 | 编辑器侧非 egm 导入（依赖复制、骨骼/clip 列表）、`AnimatorProp` 的检视器/预览与 `skinVertex` 校验 | 带骨骼动画的模型可以导入、生成并运行 |
| P7 打磨 | 模型/动画检视器、2D 手柄、验收 | 见各节 |
| P8 管线图（基础已完成） | Camera → GraphicPipe → Canvas 节点图；image/int 类型端口、两个圆角区域、单入单出、箭头、右键切断、属性管道与映射图传入渲染器 | 图与数据及校验一致；图可编辑、保存并重新打开，代码生成正确 |
| P9 图像工具（已实现） | 右键菜单中的**反相** / **混合** / **分离** / **复制**与固定输入**颜色** / **数值** / **图像**节点；管线持久化与拓扑排序；离屏图像渲染图；剩余限制：仅光栅路径、无缩略图、无筛选资源选择器 | 工具节点可连线、校验与保存；预览与运行时按图显示处理后的图像 |
| P10 项目属性与引擎组成（规划） | `EngineProperties` 公共类型、`Engine` 拆为图像/音频两部分、`data.json` v2 与 v1 迁移、`EngineProperties.hpp` 生成 | 生成程序按项目属性创建窗口与音频；`Engine` 两部分的接口贯通；编辑器的往返与迁移测试通过 |
| P11 音视频导出与能力查询（规划） | 相机/录音器的 Preview (Default) / Export (Default) 配置与属性块右上角下拉；Engine 的 `hardwareRayTracingAvailable()` / `dlssAvailable()` 查询；相机的 `tryHardwareRayTracing` 与 `dlssMode`；导出任务参数（采样率、逻辑帧率、渲染帧率、模拟帧数/时间）与默认窗口大小输出（详见[音视频导出设计](audio-video-export.md)） | 预览只用预览配置、导出只用导出配置；能力查询驱动 UI 与校验；导出任务按指定参数产出音视频文件且输出大小等于默认窗口大小 |
| P12 Git 检视面板（`1.1.0` 规划） | 仓库状态、更改、提交和历史入口；只读文本/图像差异、物品级差异与冲突合并视图；本机 Git 与编辑器保存/重新加载的协调（详见[Git 检视面板](git-review.md)） | 面板流程、物品级差异（结构、物品整体、属性增减和属性修改）与冲突安全状态通过验收 |

### 14. 风险与待确认

- **骨骼/动画范围**：引擎已实现 Assimp 路径的内嵌 clip、`AnimatorProp` 与 LBS 蒙皮；`.egm` 骨骼/动画块、编辑器与 SDK 接入后续实现；混合树、IK、morph、外部动画文件与根运动不在当前范围内。
- **SDK 工具链**：CMake、gcc 与 glslc 不打包；发布阶段按地区镜像 → 代理 → GitHub 的顺序自动获取，具体版本与校验方案待定。
- **场景预览使用默认 shader、运行预览使用项目 shader**：需要引擎支持两套 shader 解析；v4 不做运行预览热重载；自定义 shader 的 `skinVertex` 变体编译规则待定。
- **模型导入**：非 egm 格式的覆盖清单与依赖文件（纹理等）的复制规则需要在实现前确定；`.egm` 骨骼动画晚于编辑器首版。

## 功能

- [编辑器功能设计：项目管理、对象/属性/脚本编辑、管线、预览、构建与运行时集成。](editor-function.md)
- [编辑器 UI：停靠式界面、面板、菜单、首选项、本地化与编辑视图。](editor-ui.md)
