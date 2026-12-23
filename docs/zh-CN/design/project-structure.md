# EngineG 项目结构设计

> 语言：简体中文 · [English (United States)](../../en-US/design/project-structure.md)
> 状态：v4 草案（2026-12-23 更新）。取代 v3。
> 相关文档：[项目属性与引擎组成](project-properties.md) · [编辑器设计](editor-design.md) · [代码生成规范](codegen-spec.md) · [脚本设计](script-design.md) · [骨骼动画系统设计（引擎侧）](skeletal-animation-design.md) · [音频系统设计](audio-design.md) · [音视频导出设计](media-export-design.md)
> 本版变化：**没有 scene 概念**；物体与引擎状态存 `Objects/`；`Generated/` 生成代码；`Scripts/` 放脚本（独立于运行期 `Assets/`）；编辑器自带 `engineg.dll` SDK；项目 zip 导出/导入工作流为规划内容，尚未实现；接入已实现的骨骼/蒙皮/动画系统（`AnimatorProp`、`skinVertex`、`onInit`）。

## 1. 项目目录

编辑器打开的项目目录固定为：

```text
<Project>/
├─ Assets/
│  ├─ Images/                  # 图像资源（导入/管理）
│  ├─ Models/                  # 模型（.egm/.obj/.gltf/.fbx…）
│  ├─ Shaders/                 # 着色器配置 *.json 与 *.spv
│  ├─ Skyboxes/                # 天空盒 JSON、六面贴图与天空盒着色器 *.spv
│  └─ ...                      # 运行期资产子目录
├─ Scripts/                    # 行为源码（.hpp/.cpp；编译期使用，不复制到运行期）
├─ Bin/                        # 可执行文件、engineg.dll、运行期 DLL（生成物）
├─ Generated/                  # 生成的 C++（生成物）
│  ├─ Classes/                 # 每个物体一个类
│  ├─ EngineState.hpp/.cpp     # 物体实例、层级、GraphicPipe 绑定
│  ├─ main.cpp
│  └─ .manifest.json
├─ Objects/                    # 真源：物体数据 + 引擎状态
│  ├─ engine.json
│  └─ <id>.json                # 每个物体一个文件
├─ data.json                   # 项目属性（name/target）+ 引擎属性（engine：graphics/audio）
├─ CMakeLists.txt              # 构建入口（不导出，导入/打开时生成）
└─ .gitignore
```

必需项：`Assets/Images`、`Assets/Skyboxes`、`Scripts`、`Bin`、`Generated`、`Objects`、`data.json`、`.gitignore`。
`Assets/Models`、`Assets/Shaders` 是引擎当前需要的资产目录；`CMakeLists.txt` 是编译入口；`Assets/` 是运行期资产根，`Scripts/` 是编译期源码（不随运行期拷贝）。
**没有 `project.engineg`、没有 `scenes/`、没有 Scene 类。**

编辑器默认**不打开任何项目**；以上目录在新建、打开或导入项目后才存在。未打开项目时只显示欢迎界面，项目操作、构建与预览均禁用。

职责划分：

- `data.json`：项目属性（名称、target）与引擎属性（`engine`：`graphics.window` 默认窗口属性、`audio` 默认音频配置）；
- `Objects/engine.json`：引擎状态（3D/2D 根 id、管线）；
- `Objects/<id>.json`：物体数据（层级、props、行为路径、Transform）；
- `Scripts/`：行为源码，编译进 exe；**不在 `Assets/` 内，也不通过资产根读取**。

运行期分发只拷贝 `Bin/` 与 `Assets/`（保持 `<Root>/Bin/<exe>` 与 `<Root>/Assets/` 的相对布局）；`Scripts/` 编译进 exe，不需要随运行期拷贝，但仍属于项目源码，导出和版本控制都要包含。

## 2. `Objects/`：物体与引擎状态（真源）

### 2.1 根目录 `data.json`（项目属性，v2 规划）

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

| 字段 | 说明 |
| --- | --- |
| `format` / `version` | `engineg.data` / 2；更高版本拒绝打开；v1（顶层 `window`）读取时自动迁移到 v2 |
| `name` / `target` | 显示名 / CMake 目标名（`[A-Za-z_][A-Za-z0-9_]*`） |
| `engine.graphics.window` | 默认窗口属性：`x`/`y`（null 表示在主显示器居中）、`width`/`height`、`title`（默认项目名）、`resizable` |
| `engine.audio` | 默认音频配置：`pipeline`（相对 `Assets/`，默认 `Audio/pipeline.json`）、`masterVolume`（[0,1]，默认 0.85）、`muted`（默认 false） |

`engine` 是**引擎属性**：由 `Engine` 持有，通过 `engine.properties()` 只读访问；生成器将其嵌入 `Generated/EngineProperties.hpp`。完整字段、迁移规则和 `Engine` 的两部件结构见[项目属性与引擎组成](project-properties.md)；`Objects/engine.json` 仍是引擎状态（roots/pipes），不存放这些属性。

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

| 字段 | 说明 |
| --- | --- |
| `format` / `version` | `engineg.engine` / 1；更高版本拒绝打开 |
| `roots` | 3D 根物体 id、2D 根物体 id（各恰好一个） |
| `pipes` | 图像 `GraphicPipe` 的定义：只有 id；图像尺寸在运行期由端口决定，**没有名字、不存绑定** |
| `propertyPipes` | 可选；整数属性管线。id 全局唯一，记录源物体/端口到目标物体/端口 |
| `pipelineTools` | 可选；图像工具/固定输入源节点（反相/混合/分离/复制/颜色/数值/图像）及参数 |
| `pipelineLinks` | 可选；涉及工具节点的类型化连接，节点 id 可为负（工具）或正（物体） |

**绑定方向：由相机和画布关联图像管线。** `GraphicPipe` 只描述资源；相机物体用属性 `graphicPipeInput.pipe`、画布物体用属性 `canvas.pipe` 指向管线 id。每个相机/画布最多一个图像管线；每个管线的输入和输出各只有一个，因此每个管线最多被一个相机和一个画布引用。

相机 IO 的 `targetWidth` / `targetHeight` 输入和画布的 `actualWidth` / `actualHeight` 属性输出通过 `propertyPipes` 连接；画布的 `image` 输入与相机的 `image` 输出通过图像管线连接。未连接的必需输入由校验报错。

没有场景名、场景列表或场景切换；项目就是“一组物体 + 引擎状态”。

### 2.3 `Objects/<id>.json`

```json
{
  "id": 3,
  "name": "Table",
  "class": "Table",
  "world": "3d",
  "parent": 1,
  "children": [],
  "transform": {
    "translate": [0.0, 0.0, 0.0],
    "rotate": [0.0, 0.0, 0.0, 1.0],
    "scale": [1.0, 1.0, 1.0]
  },
  "props": {
    "mesh": { "source": "table_scene/table_scene.egm", "color": [1.0, 1.0, 1.0] },
    "shader": { "config": "mesh.json" }
  },
  "behavior": ["Scripts/Spin"]
}
```

```json
{
  "id": 4,
  "name": "MainCamera",
  "class": "MainCamera",
  "world": "3d",
  "parent": 1,
  "children": [],
  "transform": { "translate": [2.4, 2.1, 3.6], "rotate": [0.0, 0.0, 0.0, 1.0], "scale": [1.0, 1.0, 1.0] },
  "props": {
    "camera": { "fov": 1.0471975511965976, "near": 0.1, "far": 1000.0,
                "rayTracing": false, "rayTracingSupersampling": 1,
                "skyboxMode": "cubemap", "skybox": "studio/studio.json",
                "skyboxTime": 0, "skyboxVariant": 0,
                "clearColor": [0.0, 0.0, 0.0, 1.0] },
    "graphicPipeInput": { "pipe": 1 }
  },
  "behavior": ["Scripts/CameraOrbit"]
}
```

```json
{
  "id": 12,
  "name": "GameCanvas",
  "class": "GameCanvas",
  "world": "2d",
  "parent": 2,
  "children": [],
  "transform2D": { "position": [0.05, 0.05, 0.0], "width": 0.5, "height": 0.5 },
  "props": {
    "canvas": { "pipe": 1 }
  },
  "behavior": []
}
```

- 文件名 = `<id>.json`；`id` 在项目内唯一且不复用；根物体 `parent = 0`，由 `engine.json.roots` 引用；
- `children` 保存兄弟顺序，必须与各子物体的 `parent` 一致；
- `world`：`3d` / `2d`，决定物体基类、可用 props 与行为类型；
- **没有 `kind`**：物体能力由 `props` 集合决定，同一个物体可以拥有多个 props，例如 `mesh + shader + animator`、`camera + graphicPipeInput`；
- `props` 是一个对象：键为属性名，值为属性数据；属性名与生成基类对应：

| props 键 | 3D/2D | C++ 属性 | 字段 |
| --- | --- | --- | --- |
| `mesh` | 3D | `MeshProp` | `source`（相对 `Assets/Models/`）、`color` |
| `shader` | 3D | `ShaderProp` | `config`（相对 `Assets/Shaders/`） |
| `camera` | 3D | `CameraProp` | `fov/near/far/rayTracing/rayTracingSupersampling/raytracingShader/skyboxMode/skybox/skyboxTime/skyboxVariant/clearColor`（超采样为**正整数**：1=关闭，2=2×2；`raytracingShader` 为空=内置 `rt.comp`，否则指向 `Assets/Shaders/` 下通过 `shader` 声明计算 spv 的 JSON；天空盒字段见[天空盒与相机背景设计](skybox-design.md)） |
| `light` | 3D | `LightProp` | `type/color/intensity/range` |
| `graphicPipeInput` | 3D | `GraphicPipeInputProp` | `pipe`（管线 id） |
| `animator` | 3D | `AnimatorProp` | `clip/speed/loop/autoplay`（默认 `""/1.0/true/true`） |
| `rect` | 2D | `Rect2DProp` | `color` |
| `canvas` | 2D | `CanvasProp` | `pipe`（管线 id） |

- `transform`（3D）/`transform2D`（2D）是物体固有字段（对应 `TransformProp`/`Transform2DProp`），不放进 `props`；
- `behavior` 是**脚本路径数组**，按顺序调用；路径是项目相对的头文件词干（不带扩展名或带 `.hpp` 均可，编辑器统一存不带扩展名），例如 `Scripts/CameraOrbit`；生成器要求对应的 `.hpp`/`.cpp` 存在，类名 = 文件名；脚本可放在 `Scripts/` 子目录；
- 管线绑定：相机 props 里的 `graphicPipeInput.pipe`、画布 props 里的 `canvas.pipe` 指向 `engine.json.pipes[].id`；管线没有名字，只用 id 标识；
- `props.animator` 的 `clip` 为空表示静止姿态（引擎**不会**自动选择第一个动画片段）；`speed` 为 `float`（负值倒放，0 不推进）；`loop`/`autoplay` 为 bool；
- `mesh.source` 相对 `Assets/Models/`，`shader.config` 和相机的 `raytracingShader` 相对 `Assets/Shaders/`；相机的 `skybox` 相对 `Assets/Skyboxes/`；栅格化用物体自己的 `shader`，光追用相机的 `raytracingShader`（为空则用内置 `rt.comp.spv`）；
- 相机光追配置 JSON 的 `shader` 字段指向一个计算 spv；该着色器使用与 `rt.comp` 相同的描述符集、push constant 和 `resultImage` 输出约定，超采样从 push constant 的 `counts.z` 读取。
- **规划中的音视频导出**：相机与录音器属性将拆分为 `preview` 与 `export` 两套配置，并增加相机字段 `tryHardwareRayTracing` / `dlssMode`；本节当前 schema 仍按单套描述，迁移与字段定义见[音视频导出设计](media-export-design.md)。

### 2.4 写入规则

- 编辑器采用原子写：先写 `*.tmp`，再替换；删除物体时同时删除其 `<id>.json`（子树先删）；
- `Objects/` 是用户项目数据，应纳入版本控制（不要放进 `.gitignore`）；
- 生成器只读 `Objects/`，不写它。

## 3. `Generated/`：生成代码

```text
Generated/
├─ Classes/
│  ├─ Root3D.hpp/.cpp
│  ├─ MainCamera.hpp/.cpp
│  ├─ Sun.hpp/.cpp
│  ├─ Table.hpp/.cpp
│  ├─ UiRoot.hpp/.cpp
│  ├─ GameCanvas.hpp/.cpp
│  └─ Panel.hpp/.cpp
├─ EngineState.hpp/.cpp      # 所有物体实例 + 层级装配 + GraphicPipe 绑定
├─ EngineProperties.hpp      # 由 data.json.engine 生成的 EngineProperties（窗口/音频默认）
├─ main.cpp                  # 逻辑线程/渲染线程启动
└─ .manifest.json
```

- **没有 `Scene`、`Scene3D_*`、`Scene2D_*`、`Scene_Main` 类**；原来的“场景装配”改为 `EngineState`；
- `EngineState` 持有所有物体（3D DFS 序 + 2D DFS 序）与 `GraphicPipe` 成员，暴露 `root3D()` / `root2D()`；
- `EngineProperties.hpp` 由生成器从 `data.json.engine` 生成，提供 `projectEngineProperties()`，由 `main.cpp` 传给 `Engine` 构造；项目属性不进入物体类；
- 每个物体一个类（3D：`BasicObject` 派生；2D：`BasicObject2D` 派生；2D 根用 `Root2D`），类名 = 文件名；
- 3D 相机或 2D 画布若 `props.graphicPipeInput.pipe` / `props.canvas.pipe` 非空，则生成 `GraphicPipeInputProp`/`CanvasProp` 并绑定到对应管线；2D 画布始终有 `CanvasProp`；
- `Generated/` 完全由生成器重建（`.manifest.json` 记录所有权），不手改；
- 生成代码不依赖编辑器，只依赖 EngineG SDK 头文件与 `engineg.dll`。

## 4. `Assets/`

| 目录 | 内容 | 说明 |
| --- | --- | --- |
| `Images/` | 图像 | 仅由编辑器管理的资源目录；**不设计引擎侧 Image 属性/API** |
| `Models/` | 模型 | `.egm` 与 Assimp 支持的非 egm 格式（glTF/GLB、FBX、OBJ、PMX/PMD…）；**骨骼/蒙皮/动画当前由 Assimp 路径支持**，`.egm` 骨骼/动画块后续实现 |
| `Shaders/` | 着色器配置与 spv | 配置可含 `vertex/fragment`、可选 `skinVertex/skinFragment`，以及供相机光追使用的 `shader`（计算 spv）；新建项目从 SDK 模板复制（含 `mesh_skin.vert.spv`），可修改 |
| 其它 | 音频、数据… | 用户自定义 |

- `Scripts/` 放在项目根（不在 `Assets/` 下）；运行期只使用 `Assets/`，`Scripts/` 不复制到 `Bin/` 或运行期资产目录；
- 生成类按行为路径 `#include "Scripts/<Name>.hpp"`；构建时项目根加入 include path，同时保留 `Scripts` include 根；
- 运行期资产根是 `<Project>/Assets`；模型路径相对 `Models/`，着色器配置相对 `Shaders/`；
- 场景预览使用 SDK 默认着色器；游戏预览和生成的项目使用 `Assets/Shaders`；修改着色器源文件时，编辑器调用本机 `glslc` 生成 `.spv`（glslc 不随 SDK 打包）；默认 `mesh.json` 带 `skinVertex`，对应 `mesh_skin.vert.spv`；
- **仓库根 `scripts/` 是 Python 工具**，`src/test/scripts/` 是编辑器前样例脚本，项目内脚本固定为根目录 `Scripts/`，三者互不冲突。

### 4.1 资产根

引擎新增并使用资产根（`engineg` 提供设置接口，生成的 main 在构造物体前设置）：

```cpp
engineg::setAssetRoot(projectRoot / "Assets");
EngineState state;
Engine engine(state.root3D(), state.root2D(), projectEngineProperties());
```

- 窗口位置、尺寸、标题、可调整大小与默认音频配置来自 `projectEngineProperties()`（即 `data.json.engine`），由 `Engine` 的图像部分与音频部分分别消费；
- 模型、着色器配置和纹理查找从资产根开始，不再依赖进程 cwd；
- 未设置资产根时保持旧行为（从 cwd 向上查找 `assets/...`），兼容 `src/test`；
- 编辑器预览打开项目时同样切换资产根，并重载纹理/网格资源；
- 编辑器**场景预览固定使用 SDK 默认着色器**（不加载项目 `Assets/Shaders` 的自定义修改）；**游戏预览**与生成的项目正常使用项目的 `Assets/Shaders`。

### 4.2 模型导入、骨骼与动画

- 模型支持 `.egm` 和**非 egm** 导入：glTF/GLB、FBX、OBJ、PMX/PMD 等（具体覆盖范围由引擎的 Assimp 构建决定）；不需要转换成 `.egm`；
- 导入时，编辑器把模型文件及其引用的纹理/依赖复制到 `Assets/Models/<asset>/`（保持相对路径），`Objects/<id>.json` 的 `mesh.source` 相对 `Assets/Models/`；
- 导入的模型可带**骨骼**、**蒙皮权重**与**内嵌动画片段**；当前由 Assimp 路径支持（glTF/GLB、FBX、PMX/PMD 等）；**`.egm` 的骨骼/动画数据块尚未实现**，目前 `.egm` 只作静态模型导入；
- 带 `mesh` prop 的物体可在 `props` 里添加 `animator`：

```json
"props": {
  "mesh": { "source": "character/character.glb", "color": [1.0, 1.0, 1.0] },
  "shader": { "config": "mesh.json" },
  "animator": { "clip": "Walk", "speed": 1.0, "loop": true, "autoplay": true }
},
"behavior": ["Scripts/Spin"]
```

- `props.animator` 的字段可省略，默认 `clip=""`、`speed=1.0`、`loop=true`、`autoplay=true`；`clip` 为空表示静止姿态，引擎**不自动选择第一个动画片段**；
- 有 `props.animator` 的物体，其生成类增加 `AnimatorProp`；没有时不生成该属性。模型带骨骼且着色器支持蒙皮时，没有 `AnimatorProp` 的网格由引擎用静止姿态调色板渲染；
- 动画参数语义（已实现）：
  - 可写字段：`clip`（string）、`speed`（float，负值倒放、0 不推进）、`loop`、`autoplay`；
  - 只读运行态：`time()`、`duration()`、`playing()`、`finished()`；
  - 控制方法：`play(name)`、`pause()`、`stop()`、`seek(seconds)`，由下一个动画步消费；同一帧的多条命令按引擎语义覆盖/合并；
  - 切换动画片段直接重置时间，不做交叉淡化；根运动不提取；
  - 无骨骼、无动画片段或动画片段不存在时告警并回退/保持静止，不崩溃；
- 推进时机（已实现）：`Engine::update` 对每个 3D 物体执行 `behavior.onUpdate` → `stepAnimator(object)` → 子物体更新 → `onReversedUpdate`；所以 `onUpdate` 中对 `AnimatorProp` 的修改当帧生效，`onReversedUpdate`/`onRender` 里的修改下一步生效；`onInit`/`onStart`/构造函数中的修改在首次动画步生效；
- 动画器与网格采用懒绑定（`Mesh*` + `revision`）：脚本在 `onInit` 里 `mesh.loadModel(...)` 或向 `mesh.clips` 添加动画片段后，首个动画步会重新解析；没有 `MeshProp` 的 `AnimatorProp` 告警一次并跳过；
- 渲染（已实现）：光栅化为 GPU 蒙皮（含 OIT 透明路径），光线追踪为 CPU 蒙皮，两者共用同一调色板；骨骼数和每顶点影响数不设固定上限；
- 着色器约定：配置增加可选的 `skinVertex` 与 `skinFragment`；`skinVertex` 非空即声明蒙皮能力；默认 `mesh.json` 为 `"skinVertex": "mesh_skin.vert.spv"`；缺少 `skinVertex` 的着色器对蒙皮网格告警并回退到绑定姿态；
- 引擎侧状态：Assimp 路径的加载、`AnimatorProp`/`AnimationRuntime`、光栅/光追蒙皮与默认着色器变体已实现；`.egm` 骨骼/动画块、编辑器/SDK 接入尚未实现；详细方案见 [骨骼动画系统设计（引擎侧）](skeletal-animation-design.md)；
- 编辑器导入时读取模型的骨骼/动画片段列表，供检视器选择；运行期由引擎自己从模型加载，不依赖编辑器；非 egm 导入模型需复制其引用的纹理/依赖；
- 编辑器预览：场景预览用 SDK 默认蒙皮着色器，游戏预览用项目 `Assets/Shaders`；预览不跑脚本，但带 `AnimatorProp` 的物体仍会随 `Engine::update` 播放模型内嵌动画片段（脚本注入的动画片段不会在预览中出现）；
- `AnimatorProp` 是引擎属性，不是脚本；脚本可以用 `dynamic_cast<AnimatorProp*>(owner())` 控制播放；
- 不在当前范围：动画状态机/混合树/交叉淡化、IK、morph、重定向、外部动画文件、根运动、2D 骨骼、非蒙皮节点跟随骨骼。

## 5. 编辑器发行版与 SDK（engineg.dll）

编辑器必须能独立编译项目，发行版自带编译好的引擎库与头文件；项目构建不依赖 EngineG 源码树。**SDK 只打包 `engineg.dll`，不打包导入库**（MinGW 可直接把 DLL 作为链接输入）：

```text
EngineGEditor/                      # 编辑器安装目录（示意）
├─ engineg_editor.exe
├─ engineg.dll                      # 编辑器自身运行
├─ libstdc++-6.dll / libgcc_s_seh-1.dll / libwinpthread-1.dll / vulkan-1.dll ...
├─ sdk/
│  ├─ include/engine/...            # 引擎公共头（含模板）
│  ├─ bin/engineg.dll + 运行期依赖  # 只打包 DLL，不打包导入库
│  ├─ share/EngineG/EngineGConfig.cmake
│  ├─ assets/                       # 默认模板资产（Shaders 等）
│  └─ templates/project/            # CMakeLists、.gitignore、Assets 骨架、空 Scripts/
└─ tools/                           # 暂不打包 CMake/gcc/glslc；使用系统安装/设置路径
```

SDK **不打包 CMake、MinGW(gcc)、glslc**；它们由本机安装并在编辑器设置中指定。发布阶段是否自动下载这些工具以后再定；当前版本不尝试下载。

### 5.1 引擎库改共享库

- `engineg` 已是 SHARED（产物 `engineg.dll`，target `PREFIX ""`）；仍需新增导出宏 `ENGINEG_API`（`__declspec(dllexport/dllimport)`），公共类和自由函数全部导出：`Engine`、`BasicObject`/`BasicObject2D`、`MonoBehavior`/`MonoBehavior2D`、属性类型（含 `AnimatorProp`/`Skeleton` 等）、`Canvas`/`GraphicPipe`/`Root2D`、`setAssetRoot` 等；
- 生成类通过 DLL 继承引擎类并使用 `dynamic_cast`/RTTI，因此**编译器和运行库必须与 engineg.dll 一致**；SDK 记录 `toolchain.json`（MinGW-w64 版本、C++17、运行库策略），编辑器校验并选择同一工具链；不一致时拒绝构建并给出提示；
- 运行库统一（动态 libstdc++/libgcc，DLL 随 SDK 分发，或全部静态且由同一工具链构建）；不允许引擎 DLL 与项目混用不同运行库；
- SDK 的 `EngineGConfig.cmake` 提供 `EngineG::engineg` 与辅助函数 `engineg_add_project(target)`；`EngineG::engineg` 是带 include 路径的接口目标，**直接把 `sdk/bin/engineg.dll` 作为 MinGW 链接输入**（不依赖导入库）；该配置固定为 MinGW，若未来支持 MSVC 再单独提供 `.lib` 导入库；
- 编辑器自身也使用同一个 `engineg.dll`；`src/test` 等仓库目标已链接共享库。可选示例目标 `engineg_samples`（`-DENGINEG_BUILD_SAMPLES=ON` 时构建，`animation <model> [clip]` 为动画演示模式）与测试目标 `animation_tests`（`-DENGINEG_BUILD_TESTS=ON` 时构建，默认关闭）用于引擎侧动画验证；

### 5.2 SDK 的 CMake 包

```cmake
find_package(EngineG CONFIG REQUIRED)   # 编辑器传入 -DEngineG_DIR=<sdk>/share/EngineG
engineg_add_project(Demo)
```

`engineg_add_project(target)` 等价于：

```cmake
set(_sources)
file(GLOB_RECURSE _sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Generated/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Scripts/*.cpp")
add_executable(${target} ${_sources})
target_include_directories(${target} PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"              # 行为路径 #include "Scripts/X.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Generated"
    "${CMAKE_CURRENT_SOURCE_DIR}/Scripts")
target_link_libraries(${target} PRIVATE EngineG::engineg Threads::Threads)
target_compile_features(${target} PRIVATE cxx_std_17)
set_target_properties(${target} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/Bin")
engineg_copy_runtime(${target})   # 把 engineg.dll 及运行期依赖复制到 Bin/
```

项目根的 `CMakeLists.txt`（新建或导入项目时生成；可提交；不进入导出包）：

```cmake
cmake_minimum_required(VERSION 3.20)
project(Demo LANGUAGES CXX)
find_package(EngineG CONFIG REQUIRED)
engineg_add_project(Demo)
```

### 5.3 编译器与 CMake

- 编辑器发行版带 SDK（engineg.dll、头文件、CMake config、默认资产；不含导入库）；**CMake、MinGW(gcc)、glslc 不打包**，使用系统安装并在设置中指定路径（自动获取/打包留到发布阶段再定，当前不下载）；
- 构建命令由编辑器执行：`cmake -S <Project> -B <Project>/Bin/build -G "MinGW Makefiles" -DEngineG_DIR=<sdk>/share/EngineG` → `cmake --build <Project>/Bin/build`；
- 构建中间文件放 `Bin/build/`，最终 exe 与 DLL 放在 `Bin/`；`Bin/` 整体忽略；
- 若编译器或 CMake 缺失，或与 SDK 工具链不一致，编辑器在构建前报错；**当前版本不自动下载**。

### 5.4 发布阶段：工具自动获取（以后实现）

发布版可以在本机缺少 CMake、MinGW(gcc)、glslc 时自动获取；当前开发版不做。来源选择按地区回退：

```mermaid
flowchart LR
    mirror["本地区镜像"] --> proxy["fastgit.cc 类代理"]
    proxy --> github["GitHub 官方"]
```

- 每个工具维护一份版本清单（版本号、校验和/签名、支持的区域与候选 URL）；
- 按系统语言/地区选择首选镜像；镜像失败时依次回退到代理、GitHub；
- 下载到编辑器工具缓存（如 `%APPDATA%/EngineG/tools/<component>/<version>/`），校验通过后启用；
- 版本必须与 SDK `engineg.dll` 的 toolchain 记录一致；获取失败时提供可手动指定路径的回退；
- 不改变 §5.3 所述的开发期行为：不联网、不下载。

## 6. `.gitignore`

```gitignore
/Bin/
/Generated/
*.tmp
```

- `Assets/`、`Scripts/`、`Objects/`、`data.json`、`CMakeLists.txt`、`.gitignore` 入库；
- `Generated/` 可重建；`Bin/` 是机器相关产物；导出包带 `Assets/`、`Scripts/`、`Objects/`、`data.json`（见 §7）；`Scripts/` 只作为项目源码打包，不进入运行期拷贝。

## 7. 导出 / 导入压缩包

> 状态：§7.1 与 §7.2 的项目压缩包导出/导入工作流为规划内容，尚未实现；§7.3 的游戏运行包工作流已实现。

### 7.1 导出

- 菜单 **文件 → 导出项目...** 生成 `<ProjectName>.engineg.zip`；
- 导出只包含 `Objects/`、`data.json`、`Assets/` 与 `Scripts/`（不导出生成物）；
- 压缩包内容（项目目录相对路径）：
  ```text
  Assets/**
  Scripts/**
  Objects/**
  data.json
  ```
- **不包含**：`Bin/`、`Generated/`、`CMakeLists.txt`、`.gitignore`、SDK；接收方需要编辑器重新生成代码和构建入口；
- 使用标准 ZIP（deflate；zlib 已是本地依赖，不需要下载第三方库）；
- 先写临时包，成功后原子替换目标文件；失败不留下半截包。

### 7.2 导入

1. 选择 zip，解压到临时目录；
2. 校验：无绝对路径、`..` 或符号链接；条目大小与数量不超过上限；必须存在 `data.json`（`format=engineg.data`、`version <= 2`；v1 自动迁移到 v2）和 `Objects/engine.json`（`format=engineg.engine`、`version <= 1`）；`Scripts/` 可为空，缺失时编辑器创建空目录；
3. **导入 = 新建项目**：选择一个**新的空文件夹**作为目标；不覆盖、不合并已有项目；编辑器在该文件夹创建项目并迁移内容；
4. 原子移入目标目录；
5. 打开项目：加载 `data.json`、`Objects/`，校验物体与管线；重新生成 `Generated/`、`CMakeLists.txt`、`.gitignore`；
6. 用户随后可点击**构建**或**开始**；导入本身不执行任何脚本或可执行文件。

导出和导入都不包含 SDK；接收方需要同版本编辑器或对应 SDK 才能编译。

### 7.3 游戏运行包（当前平台）

- 菜单 **项目 → 打包游戏（到...）**；目标必须是项目文件夹之外、已存在的空文件夹；
- 打包前先执行完整代码生成和项目构建，成功后复制：
  - `<target>.exe`（当前平台的可执行文件）；
  - 项目 `Bin/` 中的运行期共享库（`engineg.dll` 及其依赖；排除仅供编辑器加载的 `<target>Runtime` 模块）；
  - 项目 `Assets/**`；
- 运行包是文件夹包，不是单文件可执行文件；目标目录布局：
  ```text
  <target>.exe
  engineg.dll + 运行期依赖（其他平台为对应共享库）
  Assets/
  ```
- 不复制 `Generated/`、`Scripts/`、`Objects/`、`data.json`、`CMakeLists.txt`、`Bin/build/`、编辑器、CMake/MinGW/glslc、`<target>Runtime`；
- 生成程序按 exe 路径定位 `Assets`：exe 同目录有 `Assets/` 时使用同目录（运行包布局），否则使用父目录（项目 `Bin/` 布局）；
- 只生成当前平台的二进制；切换到其他平台需要在该平台重新构建。

## 8. 当前仓库与迁移

- 项目属性（`data.json` v2）与 `Engine` 拆分为图像/音频两部分的设计尚未落地到 C++（见[项目属性与引擎组成](project-properties.md)）；当前代码仍使用 `data.json` v1 与旧的 `Engine` 构造方式；
- 项目 zip 导出/导入（**文件 → 导出项目...** / **导入项目...**）尚未实现；当前已实现的分发工作流是**项目 → 打包游戏（到...）**（见 §7.3）；
- 引擎库已 `add_library(engineg SHARED ...)`（`engineg.dll`）；仍需 `ENGINEG_API`、install/export、SDK 打包；
- 骨骼动画已加入：`src/engine/objects/properties/Skeleton.hpp`、`AnimatorProp.hpp/.cpp`、`src/engine/animation/AnimationRuntime.hpp/.cpp`，`Mesh` 增加骨骼/影响/动画片段/revision；`engineg_samples animation`/`animation_tests` 仅作为引擎侧样例与测试；
- 引擎已实现 `window()/root2D()/renderContext()/setUiOverlay()` 并接入编辑器 ImGui 覆盖层；`reloadSceneAssets()/setSceneRoots()/setPreviewCamera()/setPaused()` 已用于场景/游戏预览；`setAssetRoot` 待 SDK 阶段补上；
- 新增 `src/codegen`（读 `Objects/`，写 `Generated/`）和 `src/editor`；
- `src/test` 继续作为编辑器前样例，脚本位置不变（`src/test/scripts`）；其中 `ArmSwingBehavior` 演示通过行为 `onInit` 生成动画片段并交给 `AnimatorProp`；
- 仓库根 `scripts/` 继续放 Python 工具；
- 旧的 `build/projects.cmake`、顶层 `add_subdirectory(<Project>)` 方案取消：项目独立 `find_package(EngineG)` 构建。

## 9. 依赖与离线

- 构建引擎/编辑器仍需现有 LibraryLoader 缓存（Vulkan、GLFW、GLM、assimp、stb、zlib 等）；
- ZIP 导出/导入使用 zlib，不引入新依赖；
- 编辑器发行版打包需要带齐运行期 DLL（engineg.dll、标准运行库、Vulkan loader 等）；不下载；
- 发布阶段的 CMake/MinGW/glslc 自动获取见 §5.4（当前开发版不实现、不联网下载）；
- ImGui 由 LibraryLoader 的 `imgui` 包下载（docking 分支）；编辑器入口由 `ENGINEG_BUILD_EDITOR` 控制，默认 ON。

## 10. 待确认

已定：`Objects/` 是数据目录，每个物体一个 `<id>.json`（`props` + `behavior` 路径，无 `kind`；管线没有名字，由相机/画布的 props 关联管线）；SDK 只打包 engineg.dll（不打包 CMake/gcc/glslc，发布阶段按地区镜像/代理/GitHub 自动获取）；默认着色器复制进项目（含 `mesh.json` 的 `skinVertex` 与 `mesh_skin.vert.spv`）；场景预览使用默认着色器，游戏预览使用项目着色器；`Scripts/` 独立在项目根（行为路径如 `Scripts/CameraOrbit`），不放进运行期 `Assets/`，也不拷贝到运行期；导出含 `Assets/`、`Scripts/`、`Objects/`、`data.json`，扩展名 `.engineg.zip`；导入时新建项目并选择新文件夹；每个项目固定一个 3D 根、一个 2D 根；`Assets/Images` 仅由编辑器管理，不设计引擎侧 Image 属性；骨骼动画引擎侧（Assimp 路径、`AnimatorProp`/`AnimationRuntime`、GPU/CPU 蒙皮、默认着色器蒙皮变体）已实现，`onInit` 已加入生命周期。

仍待确认：

1. `.egm` 的骨骼/动画数据块实现时间，以及编辑器何时允许在 `.egm` 上使用 `animator`；
2. 编辑器侧着色器编译规则：默认 `mesh_skin.vert.spv` 的 `-DSKINNING=1` 约定如何扩展到用户自定义着色器的 `skinVertex` 变体；
3. 非 egm 导入的格式覆盖清单与纹理依赖复制规则（是否保留原目录结构、是否统一进 Models）；
4. 发布阶段工具清单的版本与校验来源细节。
