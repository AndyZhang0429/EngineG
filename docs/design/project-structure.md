# EngineG 项目结构设计（v4）

> 状态：v4 草案（2026-12-22 更新）。取代 v3（[归档](archive/project-structure-v3.md)）。
> 配套：[项目属性与引擎组成](project-properties.md) · [编辑器设计](editor-design.md) · [生成代码规范](codegen-spec.md) · [脚本设计](script-design.md) · [骨骼动画系统（引擎侧）](skeletal-animation-design.md) · [音频系统设计](audio-design.md)
> 本版变化：**没有 scene 概念**；物体与引擎状态存 `Objects/`；`Generated/` 生成代码；`Scripts/` 放脚本（独立于运行期 `Assets/`）；编辑器自带 `engineg.dll` SDK；工程可导出/导入 zip；接入已实现的骨骼/蒙皮/动画系统（`AnimatorProp`、`skinVertex`、`onInit`）。

## 1. 工程目录

编辑器打开的工程目录固定为：

```text
<Project>/
├─ Assets/
│  ├─ Images/                  # 图片资源（导入/管理）
│  ├─ Models/                  # 模型（.egm/.obj/.gltf/.fbx…）
│  ├─ Shaders/                 # 着色器配置 *.json 与 *.spv
│  ├─ Skyboxes/                # 天空盒 JSON、六面贴图与天空盒 shader *.spv
│  └─ ...                      # 运行时资产子目录
├─ Scripts/                    # behavior 源码（.hpp/.cpp；编译期用，不拷到运行期）
├─ Bin/                        # 可执行文件、engineg.dll、运行期 DLL（生成物）
├─ Generated/                  # 生成的 C++（生成物）
│  ├─ Classes/                 # 每个物体一个类
│  ├─ EngineState.hpp/.cpp     # 物体实例、层级、pipe 绑定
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

编辑器默认**不打开任何工程**；以上目录在新建、打开或导入工程后才存在。未打开工程时只有欢迎界面，工程操作/构建/预览均禁用。

职责划分：

- `data.json`：项目属性（名称、target）与引擎属性（`engine`：`graphics.window` 默认窗口属性、`audio` 默认音频配置）；
- `Objects/engine.json`：引擎状态（3D/2D 根 id、pipes）；
- `Objects/<id>.json`：物体数据（层级、props、behavior 路径、Transform）；
- `Scripts/`：behavior 源码，编译进 exe；**不在 `Assets/` 内，也不通过资产根读取**；

运行期分发只拷贝 `Bin/` 与 `Assets/`（保持 `<Root>/Bin/<exe>` 与 `<Root>/Assets/` 的相对布局）；`Scripts/` 编译进 exe，不需要随运行期拷贝，但仍属于工程源码，导出/版本控制要包含。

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

`engine` 是**引擎属性**：由 `Engine` 持有并通过 `engine.properties()` 只读访问，生成器将其嵌入 `Generated/EngineProperties.hpp`。完整字段、迁移规则和 `Engine` 两部件结构见[项目属性与引擎组成](project-properties.md)；`Objects/engine.json` 仍是引擎状态（roots/pipes），不存放这些属性。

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
| `pipes` | 图像 `GraphicPipe` 的定义：只有 id；图像大小在运行时由端口决定，**没有名字、不存绑定** |
| `propertyPipes` | 可选；整数属性管道。id 全局唯一，记录源物体/端口到目标物体/端口 |
| `pipelineTools` | 可选；图像工具/固定输入源节点（Invert/Blend/Split/Copy/Color/Value/Image）及参数 |
| `pipelineLinks` | 可选；涉及工具节点的类型化连接，节点 id 可为负（工具）或正（物体） |

**绑定方向：相机/Canvas 去关联图像 pipe。** `GraphicPipe` 只描述资源；相机物体用属性 `graphicPipeInput.pipe`、Canvas 物体用属性 `canvas.pipe` 指向 pipe id。每个相机/Canvas 最多一个图像 pipe；每个 pipe 的输入/输出各只有一个，因此每个 pipe 最多被一个相机和一个 Canvas 引用。

相机 IO 的 `targetWidth` / `targetHeight` 输入和 Canvas 的 `actualWidth` / `actualHeight` 属性输出通过 `propertyPipes` 连接；Canvas 的 `image` 输入与相机的 `image` 输出通过图像 pipe 连接。未连接的必需输入由校验报错。

没有场景名、场景列表、场景切换；工程就是"一组物体 + 引擎状态"。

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

- 文件名 = `<id>.json`；`id` 工程内唯一、不复用；根物体 `parent = 0`，由 `engine.json.roots` 引用；
- `children` 保存兄弟顺序；必须与各子物体 `parent` 一致；
- `world`：`3d` / `2d`，决定物体基类、可用 props 和 behavior 类型；
- **没有 `kind`**：物体能力由 `props` 集合决定，可同时拥有多个 props，例如 `mesh + shader + animator`、`camera + graphicPipeInput`；
- `props` 是对象：键为属性名，值为属性数据；属性名与生成基类对应：

| props 键 | 3D/2D | C++ 属性 | 字段 |
| --- | --- | --- | --- |
| `mesh` | 3D | `MeshProp` | `source`（相对 `Assets/Models/`）、`color` |
| `shader` | 3D | `ShaderProp` | `config`（相对 `Assets/Shaders/`） |
| `camera` | 3D | `CameraProp` | `fov/near/far/rayTracing/rayTracingSupersampling/raytracingShader/skyboxMode/skybox/skyboxTime/skyboxVariant/clearColor`（超采样为**正整数**：1=关闭，2=2×2；`raytracingShader` 为空=内置 `rt.comp`，否则指向 `Assets/Shaders/` 下声明 `shader` 计算 spv 的 JSON；天空盒字段见[天空盒设计](skybox-design.md)） |
| `light` | 3D | `LightProp` | `type/color/intensity/range` |
| `graphicPipeInput` | 3D | `GraphicPipeInputProp` | `pipe`（pipe id） |
| `animator` | 3D | `AnimatorProp` | `clip/speed/loop/autoplay`（默认 `""/1.0/true/true`） |
| `rect` | 2D | `Rect2DProp` | `color` |
| `canvas` | 2D | `CanvasProp` | `pipe`（pipe id） |

- `transform`（3D）/`transform2D`（2D）是物体固有字段（对应 `TransformProp`/`Transform2DProp`），不放进 `props`；
- `behavior` 是**脚本路径数组**，按顺序调用；路径是工程相对的头文件词干（不带扩展名或 `.hpp` 均可，编辑器统一存不带扩展名），例如 `Scripts/CameraOrbit`；生成器要求对应的 `.hpp`/`.cpp` 存在，类名 = 文件名；脚本可放在 `Scripts/` 子目录；
- 管道绑定：相机 props 里的 `graphicPipeInput.pipe`、Canvas props 里的 `canvas.pipe` 指向 `engine.json.pipes[].id`；pipe 没有名字，用 id 标识；
- `props.animator` 的 `clip` 为空表示静止姿态（引擎**不会**自动选择第一个 clip）；`speed` 为 `float`（负值倒放，0 不推进）；`loop`/`autoplay` 为 bool；
- `mesh.source` 相对 `Assets/Models/`，`shader.config` 和相机 `raytracingShader` 相对 `Assets/Shaders/`；相机 `skybox` 相对 `Assets/Skyboxes/`；栅格化用物体自己的 `shader`，光追用相机 `raytracingShader`（为空则用内置 `rt.comp.spv`）；
- 相机光追配置 JSON 的 `shader` 字段指向一个计算 spv；该 shader 使用与 `rt.comp` 相同的描述符集、push constant 和 `resultImage` 输出约定，超采样从 push constant 的 `counts.z` 读取；

### 2.4 写入规则

- 编辑器原子写：先写 `*.tmp`，再替换；删除物体同时删除其 `<id>.json`（子树先删）；
- `Objects/` 是用户工程数据，应纳入版本控制（不要放进 `.gitignore`）；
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
├─ EngineProperties.hpp      # data.json.engine 生成的 EngineProperties（窗口/音频默认）
├─ main.cpp                  # 逻辑线程/渲染线程启动
└─ .manifest.json
```

- **没有 `Scene`、`Scene3D_*`、`Scene2D_*`、`Scene_Main` 类**；原来的"场景装配"改为 `EngineState`；
- `EngineState` 持有所有物体（3D DFS 序 + 2D DFS 序）与 `GraphicPipe` 成员，暴露 `root3D()` / `root2D()`；
- `EngineProperties.hpp` 由生成器从 `data.json.engine` 生成，提供 `projectEngineProperties()`，由 `main.cpp` 传给 `Engine` 构造；工程属性不进入物体类；
- 每个物体一个类（3D：`BasicObject` 派生；2D：`BasicObject2D` 派生；2D 根用 `Root2D`），类名 = 文件名；
- 3D 相机/2D Canvas 若 `props.graphicPipeInput.pipe` / `props.canvas.pipe` 非空，则生成 `GraphicPipeInputProp`/`CanvasProp` 并绑定到对应 pipe；2D Canvas 始终有 `CanvasProp`；
- `Generated/` 完全由生成器重建（`.manifest.json` 记录所有权）；不手改；
- 生成代码不依赖编辑器，只依赖 EngineG SDK 头文件 + `engineg.dll`。

## 4. `Assets/`

| 目录 | 内容 | 说明 |
| --- | --- | --- |
| `Images/` | 图片 | 仅编辑器管理的资源目录；**不设计引擎侧 Image 属性/API** |
| `Models/` | 模型 | `.egm` 与 Assimp 非 egm（glTF/GLB、FBX、OBJ、PMX/PMD…）；**骨骼/蒙皮/动画当前由 Assimp 路径支持**，`.egm` 骨骼/动画块后续 |
| `Shaders/` | 着色器配置与 spv | 配置可含 `vertex/fragment`、可选 `skinVertex/skinFragment`，以及供相机光追使用的 `shader`（计算 spv）；新建工程从 SDK 模板复制（含 `mesh_skin.vert.spv`），可修改 |
| 其它 | 音频、数据… | 用户自定义 |

- `Scripts/` 放在工程根（不在 `Assets/` 下）；运行期只使用 `Assets/`，`Scripts/` 不拷贝到 `Bin/` 或运行期资产目录；
- 生成类按 behavior 路径 `#include "Scripts/<Name>.hpp"`，构建时工程根加入 include path，同时保留 `Scripts` include 根；
- 运行期资产根是 `<Project>/Assets`；模型路径相对 `Models/`，shader 配置相对 `Shaders/`；
- 场景预览使用 SDK 默认 shader；运行预览/生成工程使用 `Assets/Shaders`；修改 shader 源文件时由编辑器调用本机 `glslc` 生成 `.spv`（glslc 不随 SDK 打包）；默认 `mesh.json` 带 `skinVertex`，对应 `mesh_skin.vert.spv`；
- **仓库根 `scripts/` 是 Python 工具**，`src/test/scripts/` 是编辑器前样例脚本，工程内脚本固定为根目录 `Scripts/`，三者互不冲突；

### 4.1 资产根

引擎新增/使用资产根（`engineg` 提供设置接口，生成 main 在构造物体前设置）：

```cpp
engineg::setAssetRoot(projectRoot / "Assets");
EngineState state;
Engine engine(state.root3D(), state.root2D(), projectEngineProperties());
```

- 窗口位置/尺寸/标题/可调整大小与默认音频配置来自 `projectEngineProperties()`（即 `data.json.engine`），由 `Engine` 的图像部分与音频部分分别消费；
- 模型、shader 配置、纹理查找从资产根开始，不再依赖进程 cwd；
- 没设置时保持旧行为（从 cwd 向上找 `assets/...`），兼容 `src/test`；
- 编辑器预览打开工程时同样切换资产根并重载纹理/网格资源；
- 编辑器**场景预览固定使用 SDK 默认 shader**（不加载工程 `Assets/Shaders` 的自定义修改）；**运行预览**与生成工程正常使用工程 `Assets/Shaders`；

### 4.2 模型导入、骨骼与动画

- 模型支持 `.egm` 和**非 egm** 导入：glTF/GLB、FBX、OBJ、PMX/PMD 等（具体覆盖范围由 engine 的 assimp 构建决定）；不需要转换成 `.egm`；
- 导入时编辑器把模型文件及其引用的纹理/依赖复制到 `Assets/Models/<asset>/`（保持相对路径），`Objects/<id>.json` 的 `mesh.source` 相对 `Assets/Models/`；
- 导入的模型可带**骨骼（skeleton）**、**蒙皮权重**与**内嵌动画片段**；当前由 Assimp 路径支持（glTF/GLB、FBX、PMX/PMD 等）；**`.egm` 的骨骼/动画数据块尚未实现**，目前 `.egm` 只作静态模型导入；
- 带 `mesh` prop 的物体可在 `props` 里加 `animator`：

```json
"props": {
  "mesh": { "source": "character/character.glb", "color": [1.0, 1.0, 1.0] },
  "shader": { "config": "mesh.json" },
  "animator": { "clip": "Walk", "speed": 1.0, "loop": true, "autoplay": true }
},
"behavior": ["Scripts/Spin"]
```

- `props.animator` 可省略字段，默认 `clip=""`、`speed=1.0`、`loop=true`、`autoplay=true`；`clip` 为空表示静止姿态，引擎**不自动选择第一个 clip**；
- 有 `props.animator` 的物体生成类增加 `AnimatorProp`；没有时不生成该属性。模型带骨骼且 shader 支持蒙皮时，没有 `AnimatorProp` 的网格由引擎用静止姿态 palette 渲染；
- 动画参数语义（已实现）：
  - 可写字段：`clip`（string）、`speed`（float，负值倒放、0 不推进）、`loop`、`autoplay`；
  - 只读运行态：`time()`、`duration()`、`playing()`、`finished()`；
  - 控制方法：`play(name)`、`pause()`、`stop()`、`seek(seconds)`，由下一个动画步消费；同一帧多条命令按引擎语义覆盖/合并；
  - 切换 clip 直接重置时间，不做交叉淡化；根运动不提取；
  - 无骨骼/无 clip 或 clip 不存在时告警并回退/静止，不崩溃；
- 推进时机（已实现）：`Engine::update` 对每个 3D 物体执行 `behavior.onUpdate → stepAnimator(该物体) → 子物体更新 → onReversedUpdate`；所以 `onUpdate` 中对 `AnimatorProp` 的修改当帧生效，`onReversedUpdate`/`onRender` 里的修改下一步生效；`onInit`/`onStart`/构造函数中的修改在首次动画步生效；
- 动画器与 Mesh 懒绑定（`Mesh*` + `revision`）：脚本在 `onInit` 里 `mesh.loadModel(...)` 或向 `mesh.clips` 添加 clip 后，首个动画步会重新解析；没有 `MeshProp` 的 `AnimatorProp` 告警一次并跳过；
- 渲染（已实现）：光栅化为 GPU 蒙皮（含 OIT 透明路径），光线追踪为 CPU 蒙皮，两者共用同一 palette；骨骼数/每顶点影响数不设固定上限；
- shader 约定：配置增加可选 `skinVertex` 与 `skinFragment`；`skinVertex` 非空即声明蒙皮能力；默认 `mesh.json` 为 `"skinVertex": "mesh_skin.vert.spv"`；缺少 `skinVertex` 的 shader 对蒙皮网格告警并回退绑定姿态；
- 引擎侧状态：Assimp 路径的加载、`AnimatorProp`/`AnimationRuntime`、光栅/光追蒙皮与默认 shader 变体已实现；`.egm` 骨骼/动画块、编辑器/SDK 接入尚未实现；详细方案见 [骨骼动画系统设计](skeletal-animation-design.md)；
- 编辑器导入时读取模型的骨骼/clip 列表供 Inspector 选择；运行时由 engine 自己从模型加载，不依赖编辑器；非 egm 导入模型需复制其引用的纹理/依赖；
- 编辑器预览：场景预览用 SDK 默认蒙皮 shader，运行预览用工程 `Assets/Shaders`；预览不跑脚本，但带 `AnimatorProp` 的物体仍会随 `Engine::update` 播放模型内嵌 clip（脚本注入的 clip 不会在预览中出现）；
- `AnimatorProp` 是引擎属性，不是脚本；脚本可以 `dynamic_cast<AnimatorProp*>(owner())` 控制播放；
- 不在当前范围：动画状态机/混合树/交叉淡化、IK、morph、重定向、外部动画文件、根运动、2D 骨骼、非蒙皮节点跟随骨骼。

## 5. 编辑器发行版与 SDK（engineg.dll）

编辑器必须能独立编译工程，发行版自带编译好的引擎库与头文件；工程构建不依赖 EngineG 源码树。**SDK 只打包 `engineg.dll`，不打包导入库**（MinGW 可直接把 DLL 作为链接输入）：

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

- `engineg` 已是 SHARED（产物 `engineg.dll`，target `PREFIX ""`）；仍需新增导出宏 `ENGINEG_API`（`__declspec(dllexport/dllimport)`），公共类/自由函数全部导出：`Engine`、`BasicObject`/`BasicObject2D`、`MonoBehavior`/`MonoBehavior2D`、属性类型（含 `AnimatorProp`/`Skeleton` 等）、`Canvas`/`GraphicPipe`/`Root2D`、`setAssetRoot` 等；
- 生成类通过 DLL 继承引擎类并做 `dynamic_cast`/RTTI，因此**编译器和运行库必须与 engineg.dll 一致**；SDK 记录 `toolchain.json`（MinGW-w64 版本、C++17、运行库策略），编辑器校验/选择同一工具链；不一致时拒绝构建并提示；
- 运行库统一（动态 libstdc++/libgcc，DLL 随 SDK 分发，或全部静态且由同一工具链构建）；不允许引擎 DLL 与工程混用不同运行库；
- SDK 的 `EngineGConfig.cmake` 提供 `EngineG::engineg` 与辅助函数 `engineg_add_project(target)`；`EngineG::engineg` 是带 include 路径的接口目标，**直接把 `sdk/bin/engineg.dll` 作为 MinGW 链接输入**（不依赖导入库）；该 profile 固定为 MinGW，若未来支持 MSVC 再单独提供 `.lib` 导入库；
- 编辑器自身也用同一 `engineg.dll`；`src/test` 等仓库目标已链接共享库。可选示例目标 `engineg_samples`（`-DENGINEG_BUILD_SAMPLES=ON` 时构建，`animation <model> [clip]` 为动画演示模式）与测试目标 `animation_tests`（`-DENGINEG_BUILD_TESTS=ON` 时构建，默认关闭）用于引擎侧动画验证；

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
    "${CMAKE_CURRENT_SOURCE_DIR}"              # behavior 路径 #include "Scripts/X.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Generated"
    "${CMAKE_CURRENT_SOURCE_DIR}/Scripts")
target_link_libraries(${target} PRIVATE EngineG::engineg Threads::Threads)
target_compile_features(${target} PRIVATE cxx_std_17)
set_target_properties(${target} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/Bin")
engineg_copy_runtime(${target})   # 把 engineg.dll 及运行期依赖复制到 Bin/
```

工程根的 `CMakeLists.txt`（新建工程/导入工程时生成；可提交；不进入导出包）：

```cmake
cmake_minimum_required(VERSION 3.20)
project(Demo LANGUAGES CXX)
find_package(EngineG CONFIG REQUIRED)
engineg_add_project(Demo)
```

### 5.3 编译器与 CMake

- 编辑器发行版带 SDK（engineg.dll、头文件、CMake config、默认资产；不含导入库）；**CMake、MinGW(gcc)、glslc 不打包**，使用系统安装并在设置中指定路径（自动获取/打包留到发布阶段再定，当前不下载）；
- 构建命令由编辑器执行：`cmake -S <Project> -B <Project>/Bin/build -G "MinGW Makefiles" -DEngineG_DIR=<sdk>/share/EngineG` → `cmake --build <Project>/Bin/build`；
- 构建中间文件放 `Bin/build/`，最终 exe 与 DLL 在 `Bin/`；`Bin/` 整体忽略；
- 若编译器/CMake 缺失或与 SDK 工具链不一致，编辑器在 Build 前报错；**当前版本不自动下载**。

### 5.4 发布阶段：工具自动获取（以后实现）

发布版可在本机缺少 CMake、MinGW(gcc)、glslc 时自动获取；当前开发版不做。来源选择按地区回退：

```mermaid
flowchart LR
    mirror["本地区镜像"] --> proxy["fastgit.cc 类代理"]
    proxy --> github["GitHub 官方"]
```

- 每个工具维护一份版本清单（版本号、校验和/签名、支持的区域与候选 URL）；
- 按系统语言/地区选择首选镜像；镜像失败依次回退到代理、GitHub；
- 下载到编辑器工具缓存（如 `%APPDATA%/EngineG/tools/<component>/<version>/`），校验通过后启用；
- 版本必须与 SDK `engineg.dll` 的 toolchain 记录一致；获取失败给出可手动指定路径的回退；
- 不改变 §5.3 的开发期行为：不联网、不下载。

## 6. `.gitignore`

```gitignore
/Bin/
/Generated/
*.tmp
```

- `Assets/`、`Scripts/`、`Objects/`、`data.json`、`CMakeLists.txt`、`.gitignore` 入库；
- `Generated/` 可重建；`Bin/` 是机器相关产物；导出包带 `Assets/`、`Scripts/`、`Objects/`、`data.json`（见 §7）；`Scripts/` 只作为工程源码打包，不进入运行期拷贝；

## 7. 导出 / 导入压缩包

### 7.1 导出

- 菜单 `File → Export Project…`，生成 `<ProjectName>.engineg.zip`；
- 导出前只需保存 `Objects/`、`data.json`、`Assets/`、`Scripts/`（不导出生成物）；
- 压缩包内容（工程目录相对路径）：
  ```text
  Assets/**
  Scripts/**
  Objects/**
  data.json
  ```
- **不包含**：`Bin/`、`Generated/`、`CMakeLists.txt`、`.gitignore`、SDK；接收方需要编辑器重新生成代码和构建入口；
- 使用标准 ZIP（deflate，zlib 已是本地依赖，不需要下载第三方库）；
- 先写临时包，成功后原子替换目标文件；失败不留下半截包。

### 7.2 导入

1. 选择 zip → 解压到临时目录；
2. 校验：无绝对路径/`..`/符号链接；条目大小与数量上限；必须存在 `data.json`（`format=engineg.data`、`version <= 2`；v1 自动迁移到 v2）、`Objects/engine.json`（`format=engineg.engine`、`version <= 1`）；`Scripts/` 可空，缺失时编辑器创建空目录；
3. **导入 = 新建工程**：选择一个**新的空文件夹**作为目标；不覆盖、不合并已有工程；编辑器在该文件夹创建项目并迁移内容；
4. 原子移入目标目录；
5. 打开工程：加载 `data.json`、`Objects/`，校验物体/管道；重新生成 `Generated/`、`CMakeLists.txt`、`.gitignore`；
6. 用户可再点击 Build/Run；导入本身不执行任何脚本或可执行文件。

导出/导入不包含 SDK；接收方需要同版本编辑器或对应 SDK 才能编译。

### 7.3 游戏运行包（当前平台）

- 菜单 `Project → Package Game (To...)`；目标必须是工程文件夹之外、已存在的空文件夹；
- 打包前先执行完整代码生成和工程构建，成功后复制：
  - `<target>.exe`（当前平台的可执行文件）；
  - 工程 `Bin/` 中的运行期共享库（`engineg.dll` 及其依赖；排除仅供编辑器加载的 `<target>Runtime` 模块）；
  - 工程 `Assets/**`；
- 运行包是文件夹包，不是单文件可执行文件；目标目录布局：
  ```text
  <target>.exe
  engineg.dll + 运行期依赖（其他平台为对应共享库）
  Assets/
  ```
- 不复制 `Generated/`、`Scripts/`、`Objects/`、`data.json`、`CMakeLists.txt`、`Bin/build/`、编辑器、CMake/MinGW/glslc、`<target>Runtime`；
- 生成程序按 exe 路径定位 `Assets`：exe 同目录有 `Assets/` 时使用同目录（运行包布局），否则使用父目录（工程 `Bin/` 布局）；
- 只生成当前平台的二进制；切换到其他平台需要在该平台重新构建。

## 8. 当前仓库与迁移

- 项目属性（`data.json` v2）与 `Engine` 拆分为图像/音频两部分的[规划](project-properties.md)尚未落地到 C++；当前代码仍使用 `data.json` v1 与旧的 `Engine` 构造方式；
- 引擎库已 `add_library(engineg SHARED ...)`（`engineg.dll`）；仍需 `ENGINEG_API`、install/export、SDK 打包；
- 骨骼动画已加入：`src/engine/objects/properties/Skeleton.hpp`、`AnimatorProp.hpp/.cpp`、`src/engine/animation/AnimationRuntime.hpp/.cpp`，`Mesh` 增加骨骼/影响/clip/revision；`engineg_samples animation`/`animation_tests` 仅作为引擎侧样例与测试；
- 引擎已实现 `window()/root2D()/renderContext()/setUiOverlay()` 并接入编辑器 ImGui 覆盖层；`reloadSceneAssets()/setSceneRoots()/setPreviewCamera()/setPaused()` 已用于 Scene/Game 预览；`setAssetRoot` 待 SDK 阶段补上；
- 新增 `src/codegen`（读 `Objects/`，写 `Generated/`）和 `src/editor`；
- `src/test` 继续作为编辑器前样例，脚本位置不变（`src/test/scripts`）；其中 `ArmSwingBehavior` 演示通过 behavior `onInit` 生成 clip 并交给 `AnimatorProp`；
- 仓库根 `scripts/` 继续放 Python 工具；
- 旧的 `build/projects.cmake`、顶层 `add_subdirectory(工程)` 方案取消：工程独立 `find_package(EngineG)` 构建。

## 9. 依赖与离线

- 构建引擎/编辑器仍需现有 LibraryLoader 缓存（Vulkan、GLFW、GLM、assimp、stb、zlib 等）；
- ZIP 导出/导入使用 zlib，不引入新依赖；
- 编辑器发行版打包需要带齐运行期 DLL（engineg.dll、标准运行库、Vulkan loader 等）；不下载；
- 发布阶段的 CMake/MinGW/glslc 自动获取见 §5.4（当前开发版不实现、不联网下载）；
- ImGui 由 LibraryLoader 的 `imgui` 包下载（docking 分支），编辑器入口由 `ENGINEG_BUILD_EDITOR` 控制，默认 ON。

## 10. 待确认

已定：`Objects/` 是数据目录，每物体一个 `<id>.json`（`props` + `behavior` 路径，无 `kind`；管道无名字、由相机/Canvas 的 props 关联 pipe）；SDK 只打包 engineg.dll（不打包 CMake/gcc/glslc，发布阶段按地区镜像/代理/GitHub 自动获取）；默认 shaders 复制进工程（含 `mesh.json` 的 `skinVertex` 与 `mesh_skin.vert.spv`）；场景预览用默认 shader、运行预览正常；`Scripts/` 独立在工程根（behavior 路径如 `Scripts/CameraOrbit`），不放进运行期 `Assets/`、不拷贝到运行期；导出含 `Assets/`、`Scripts/`、`Objects/`、`data.json`，扩展名 `.engineg.zip`；导入新建工程并选择新文件夹；每工程固定一个 3D 根、一个 2D 根；`Assets/Images` 仅编辑器管理，不设计引擎侧 Image 属性；骨骼动画引擎侧（Assimp 路径、`AnimatorProp`/`AnimationRuntime`、GPU/CPU 蒙皮、默认 shader 蒙皮变体）已实现，`onInit` 已加入生命周期。

仍待确认：

1. `.egm` 的骨骼/动画数据块实现时间，以及编辑器何时允许在 `.egm` 上使用 `animator`；
2. 编辑器侧 shader 编译规则：默认 `mesh_skin.vert.spv` 的 `-DSKINNING=1` 约定如何扩展到用户自定义 shader 的 `skinVertex` 变体；
3. 非 egm 导入的格式覆盖清单与纹理依赖复制规则（是否保留原目录结构/是否统一进 Models）；
4. 发布阶段工具清单的版本与校验来源细节。
