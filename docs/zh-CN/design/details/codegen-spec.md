# EngineG 代码生成规范

> 语言：简体中文 · [English (United States)](../../../en-US/design/details/codegen-spec.md)
> 状态：v4 草案（2026-12-23 更新）。v4 取代 v3。
> 代码文档：[CodeGenerator](../../help/develop/src/editor/codegen/CodeGenerator.md)
> 相关文档：[项目结构设计](project-structure.md) · [脚本设计](script-design.md) · [编辑器设计](editor-design.md)

## 概述

代码生成器读取项目数据与脚本源码信息，按固定模板生成可由 SDK 编译的项目源码；相同输入产生相同的生成结果。

## 设计细节

- 项目没有场景概念；生成的源码由物体类、引擎状态、项目属性与入口程序组成。
- 对象类的能力由属性组件集合决定，属性基类按固定顺序组合。
- 生成器读取行为脚本信息，并将脚本混入对象类。
- 生成前校验输入并报告错误；生成物仅在内容变化时重写，陈旧生成物会被清理。
- 生成物、脚本系统、引擎与 SDK 共享同一套命名与运行契约。

### 1. 输入与输出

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

不生成 `CMakeLists.txt`、`.gitignore`、脚本和资产。

### 2. 输入格式

#### 2.1 根目录 `data.json`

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

- `version` 当前为 2。读取 v1 时，顶层的 `window` 会迁移到 `engine.graphics.window`（`x`/`y` 为 null，`resizable` 为 true），`engine.audio` 取默认值；保存与生成统一写为 v2。
- `engine.graphics.window`：`x`/`y` 为 null 或整数（null 表示在主显示器的工作区中居中），`width`/`height` 大于 0，`title` 为字符串，`resizable` 为布尔值。
- `engine.audio`：`pipeline` 为相对 `Assets/` 的路径（默认 `"Audio/pipeline.json"`），`masterVolume` 的取值范围为 [0,1]，`muted` 为布尔值；`pipeline.json` 描述混音图，输出总音量的初值位于项目属性中。
- 生成器不会把项目属性拆散成 `main.cpp` 的构造实参，而是生成 `EngineProperties.hpp`；细节见[项目属性与引擎组成](project-properties.md)。

#### 2.2 `Objects/engine.json`（引擎状态）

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

- `data.json` 接受 `version` 1（读取时自动迁移）与 2，高于 2 即拒绝；`Objects/engine.json` 接受 1，高于 1 即拒绝。
- `roots.world3D` / `roots.ui2D` 必须指向对应世界的根物体。
- `pipes` 只定义图像 `GraphicPipe`（id）；图像管道没有固定尺寸，**没有名字，也不保存相机/画布绑定**。
- `propertyPipes` 定义整数属性管道（id、源物体/端口、目标物体/端口），当前用于把画布的实际宽高送入相机的目标宽高。
- `pipelineTools` / `pipelineLinks` 可选，定义图像工具、固定输入源节点及其类型化连线；工具节点使用负 id，连线可引用物体 id 或工具 id。
- 绑定记录在物体的 props 上：3D 相机的 `props.graphicPipeInput.pipe` 与 2D 画布的 `props.canvas.pipe` 指向 `pipes[].id`。
- 每个相机/画布最多绑定一个 pipe；每个 pipe 最多被一个相机和一个画布引用（`GraphicPipe` 为单 input/output）。

#### 2.3 `Objects/<id>.json`

公共字段：`id`（与文件名一致，且项目内唯一）、`name`、`class`（物体类名，必须保留）、`world`（`3d`/`2d`）、`parent`、`children`（按顺序）、`props`（属性对象）、`behavior`（脚本路径数组，按顺序）。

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

**没有 `kind`。** 物体能力完全由 `props` 决定，可以同时拥有多个：

| props 键 | 世界 | C++ 属性 | 字段 |
| --- | --- | --- | --- |
| `mesh` | 3D | `MeshProp` | `source`（相对 `Assets/Models/`）、`color:[r,g,b]` |
| `shader` | 3D | `ShaderProp` | `config`（相对 `Assets/Shaders/`） |
| `camera` | 3D | `CameraProp` | `fov, near, far, rayTracing, rayTracingSupersampling, raytracingShader, skyboxMode, skybox, skyboxTime, skyboxVariant, clearColor`（超采样为正整数，1 表示关闭，2 表示 2×2；`raytracingShader` 可省略，空则使用内置 `rt.comp`，否则为 `Assets/Shaders/` 下含 `shader` 字段的 JSON，该字段指向计算 SPIR-V 文件；`skyboxMode` 为 `solidColor`/`cubemap`/`shader`，`skybox` 相对 `Assets/Skyboxes/`，`skyboxTime`/`skyboxVariant` 为有符号 32 位整数，`clearColor` 为 RGBA） |
| `light` | 3D | `LightProp` | `type, color, intensity, range` |
| `graphicPipeInput` | 3D | `GraphicPipeInputProp` | `pipe`（pipe id） |
| `animator` | 3D | `AnimatorProp` | `clip, speed, loop, autoplay`（默认 `""/1.0f/true/true`） |
| `rect` | 2D | `Rect2DProp` | `color:[r,g,b,a]` |
| `canvas` | 2D | `CanvasProp` | `pipe`（pipe id） |

- `transform`（3D）/ `transform2D`（2D）不是 props，而是物体的固有字段，由 `BasicObject` / `BasicObject2D` 的 Transform 基类提供。
- props 与 behavior 的任意组合都允许（生成时按固定顺序组合基类）；`graphicPipeInput` 没有 `camera`、`animator` 没有 `mesh`、`mesh` 没有 `shader` 等组合一般无效，生成器会给出警告。
- `behavior` 是项目相对的脚本路径数组：每项是根目录 `Scripts/` 下头文件的词干（不带扩展名或带 `.hpp`；编辑器保存时不带扩展名），例如 `"Scripts/CameraOrbit"`。对应的 `<path>.hpp` 与 `<path>.cpp` 必须存在，类名 = 文件名。
- `props.mesh.source` 支持 `.egm` 与非 `.egm` 格式（glTF/GLB、FBX、OBJ、PMX/PMD 等），且相对 `Assets/Models/`；骨骼、蒙皮与动画当前通过 Assimp 路径支持，`.egm` 的骨骼/动画块尚未实现。
- `props.animator`：`clip` 可以为空（静止姿态）；非空 clip 对应模型内嵌的动画片段，可能由脚本的 `onInit` 注入；`speed` 为 float（负值倒放），`loop`/`autoplay` 为 bool；生成器不会自动选择第一个 clip。
- 图像 pipe 绑定：`props.graphicPipeInput.pipe`（相机）与 `props.canvas.pipe`（画布）引用 `engine.json.pipes[].id`；每个 pipe 最多有一个相机输入和一个画布输出。
- 相机 IO 的 `targetWidth` / `targetHeight` 是必需输入，通过 `propertyPipes` 从画布的 `actualWidth` / `actualHeight` 属性输出接入；未连接时校验报错。
- **规划中的音视频导出**：相机与录音器属性将拆分为 `preview` / `export` 两套配置，并增加 `tryHardwareRayTracing` / `dlssMode`；当前生成模板仍按单套字段描述，未来变更见[音视频导出设计](media-export-design.md)。

### 3. 命名

1. 物体类名取自 `class` 字段，必须是合法标识符、在项目内唯一（包括脚本与生成的 `EngineState`），且不是保留名。
2. 根物体类：3D 根类继承 `BasicObject`，2D 根类继承 `Root2D`；其余 3D 物体继承 `BasicObject`，其余 2D 物体继承 `BasicObject2D`。
3. `EngineState` 成员名为类名的 lowerCamel 形式加 `_`，冲突或与关键字重名时追加后缀；3D/2D 根成员分别由 `root3D()` / `root2D()` 返回。
4. 生成文件路径：`Generated/Classes/<Class>.hpp|.cpp`。
5. 保留名（大小写不敏感）：C++ 关键字、`EngineState` 与引擎公开类型：

    ```text
    Engine BasicObject BasicObject2D Transform TransformProp Transform2D Transform2DProp
    Mesh MeshProp Camera CameraProp Light LightProp Shader ShaderProp
    MonoBehavior MonoBehavior2D Canvas CanvasProp Canvas2D Root2D GraphicPipe
    GraphicPipeInputProp Rect2DProp AnimatorProp Face SubMesh MeshMaterial MeshTexture AlphaMode LightType
    ```

6. behavior 路径规则见[脚本设计](script-design.md)：`behavior` 数组项是项目相对的头文件词干（如 `Scripts/CameraOrbit`），类名 = 文件名；生成类写入 `#include "<path>.hpp"`，项目根目录加入 include path。

### 4. 模板

文件头：

仅写项目相对路径，不写盘符或绝对路径；UTF-8 无 BOM、LF 换行、4 空格缩进。

#### 4.1 3D 物体类

`mesh + Spin`：

带 `animator` 的网格（模型可包含骨骼、蒙皮与动画；`mesh.source` 也可以是非 `.egm` 格式，如 `.glb`）：

- 只有存在 `animator` 时才包含 `<engine/objects/properties/AnimatorProp.hpp>` 并生成 `registerProperty(AnimatorProp)`；否则不生成该属性。
- `AnimatorProp` 作为基类混入；生成的构造函数直接给 `clip`/`speed`/`loop`/`autoplay` 赋值（没有 `animator.` 前缀）。
- 生成代码只写入这四个控制字段，缺省值为 `""/1.0f/true/true`；不写入 `time()`/`duration()`/`playing()`/`finished()` 等运行期只读值。
- 动画是引擎属性：`Engine::update` 在**该物体的 behavior 执行 `onUpdate` 之后、子物体更新之前**推进动画并更新调色板；在 `onInit`/`onStart`/构造函数中完成的设置于首次动画步生效，在 `onReversedUpdate`/`onRender` 中的修改于下一步生效；脚本可通过 `dynamic_cast<AnimatorProp*>(owner())` 控制播放（`play/pause/stop/seek` 命令在下一个动画步被消费）。
- 切换 clip 会直接重置时间，不做交叉淡化；不提取根运动；`clip` 为空或不存在时回退到静止姿态；模型没有骨骼时 `AnimatorProp` 发出警告并跳过。
- 骨骼、蒙皮与动画 clip 由引擎从模型加载；默认 shader（`mesh.json`）包含 `skinVertex: mesh_skin.vert.spv`，覆盖光栅 GPU 蒙皮、OIT 与光追 CPU 蒙皮；自定义 shader 必须在配置中声明 `skinVertex`，否则蒙皮网格回退到绑定姿态并发出警告。
- 当前只支持模型内嵌的动画片段和 LBS（每顶点影响数不设上限）；外部动画文件、混合树/状态机、IK、morph 与重定向留待后续实现。

相机（物体 props 包含 `graphicPipeInput` 时增加 `GraphicPipeInputProp`）：

- 基类顺序：`BasicObject`/`Root2D` → 按固定顺序排列的 props 基类（`mesh`→`MeshProp`，`shader`→`ShaderProp`，`camera`→`CameraProp`，`light`→`LightProp`，`graphicPipeInput`→`GraphicPipeInputProp`，`animator`→`AnimatorProp`）→ 按 `behavior` 数组顺序排列的 behavior。
- 没有 `kind`；物体类名由 `class` 决定；2D 根类继承 `Root2D`，其余 3D 物体继承 `BasicObject`，其余 2D 物体继承 `BasicObject2D`；没有 props 的物体是空节点。
- 只有 `behavior` 非空时才生成四个 `using` 与析构函数；没有 behavior 时不生成 behavior 相关代码；`onInit` 不是聚合方法，生成的类不需要为它生成 `using`，脚本可以自行 override。

#### 4.2 2D 物体类

`rect + UiHover`：

画布：

- 2D 根类继承 `Root2D`；其余 2D 物体继承 `BasicObject2D`。
- props 基类：`rect` → `Rect2DProp`；`canvas` → `CanvasProp`。
- 脚本只能派生自 `MonoBehavior2D`。
- 有脚本时才生成四个 `using` 与析构函数；`onInit` 不需要生成。

#### 4.3 `EngineState`

- 成员顺序：3D 根 DFS 先序 → 2D 根 DFS 先序 → pipes（按 `engine.json` 顺序）。
- 成员名由类名生成 lowerCamel 形式；根类名示例为 `Root3D` / `Root2D`。
- `const_children` 按 `children` 数组顺序装配。
- 绑定方向：相机/画布 props 中的 `graphicPipeInput.pipe` / `canvas.pipe` 指向 pipe id；`EngineState` 据此查找对应的 `pipe<id>_` 成员，并赋给 `GraphicPipeInputProp::pipe` / `CanvasProp::canvas.pipe`。
- 没有 `pipe` 的相机不添加 `GraphicPipeInputProp`，没有 `pipe` 的画布不写指针赋值。
- `EngineState::pipelineMappingGraph()` 生成与编辑器相同的类型化映射图（图像 + 整数管道）；`main.cpp` 在创建 `Engine` 后调用 `engine.setPipelineMappingGraph(...)`，编辑器内的运行时则通过动态库导出 `engineg_runtime_configure_pipeline` 完成同样的事情。
- 没有 `Scene`/`Scene_Main` 类。

#### 4.4 `main.cpp`

- 初始窗口位置、尺寸、标题和可调整大小属性来自 `data.json.engine.graphics.window`，初始音频配置来自 `data.json.engine.audio`；两者通过生成的 `projectEngineProperties()` 传入 `Engine`，由图像部分与音频部分分别消费。
- `x`/`y` 为 null 时，由图像部分在主显示器的工作区内居中；`masterVolume`/`muted` 是启动默认值，运行期可通过 `engine.audio()` 修改，但不会回写项目。
- 资产根为 `<exe 所在 Bin 目录的父目录>/Assets`；应在构造 `EngineState` 之前设置（模型的 `loadModel` 需要它）。
- `EngineState` 必须先于 `Engine` 声明（`Engine` 先析构，从而触发 behavior 的 `onDestroy`）。
- 逻辑线程固定以 1/60 步长运行，渲染线程调用 `render()`；异常处理与 `src/test/main.cpp` 一致。
- 需要 `Threads::Threads`，并链接 SDK 的 `engineg.dll`（MinGW 可以直接将 DLL 作为链接输入；SDK 不提供导入库）。

#### 4.5 `EngineProperties.hpp`

由 `data.json.engine` 生成、由 `main.cpp` 包含的只读配置头（完全由生成器重建）：

- `EngineProperties` 定义在 SDK 公共头 `<engine/EngineProperties.hpp>` 中；生成头只填值，不重复声明结构体。
- `Engine` 的构造签名扩展为 `Engine(BasicObject* root3D, BasicObject2D* root2D, const EngineProperties& properties)`；旧的宽高/标题构造保留为过渡重载，供样例与编辑器预览使用。
- 字段、默认值、v1 迁移及 `Engine` 的两部件结构以[项目属性与引擎组成](project-properties.md)为准。

### 5. 再生成策略

1. 读取并完整校验 `Objects/`（失败时不写盘）。
2. 在内存中生成全部文件。
3. 写入 `Generated/**`：每个文件先写 `.tmp` 再替换；重建后按 `.manifest.json` 删除旧的类文件（对应物体改名、删除或更换类）。
4. `.manifest.json` 记录 `generator`、`version=1` 与文件列表（相对 `Generated/`）。
5. 生成器永不写入 `Objects/`、`Assets/`、`CMakeLists.txt` 和 `.gitignore`。
6. `--check` 模式只比较，不写盘。

### 6. 校验

| 情况 | 处理 |
| --- | --- |
| `data.json` / `Objects/engine.json` 缺失、格式错误或版本过高 | 拒绝；`data.json` 接受 v1（迁移）与 v2，更高版本拒绝 |
| `engine.graphics.window` 的 `width/height <= 0`、`x/y` 不是整数或 null、`resizable` 不是布尔值 | 拒绝 |
| `engine.audio.pipeline` 为绝对路径或逃出 `Assets/`；`masterVolume` 不在 `[0,1]` 内；`muted` 不是布尔值 | 拒绝 |
| `engine.audio.pipeline` 指向的管线文件缺失、不可读或无法映射到 OpenAL EFX | 缺失时警告（运行期回退到内置管线）；存在但非法时校验报错 |
| `Objects` 文件 id 与文件名不符，或缺少字段 | 拒绝 |
| 根 id 不存在、不是根、存在多个根，或有物体不可达 | 拒绝 |
| `parent`/`children` 不一致或成环 | 拒绝 |
| `world` 与 props 不匹配（如 3D 物体出现 `rect`/`canvas`，2D 物体出现 `mesh`/`camera`）；出现未知 props 键 | 拒绝 |
| 类名非法、是保留名或重复（包括脚本与 `EngineState`） | 拒绝 |
| `mesh` 缺少 `source`；`camera` 参数非法；`light` 字段缺失；`shader` 缺少 `config` | 拒绝 |
| 带有 `animator` 的物体没有 `mesh` prop | 警告（引擎告警一次并跳过） |
| `animator.clip` 非空但模型中没有对应 clip；模型无骨骼/动画；`.egm` 使用 `animator` | 警告（clip 可能由脚本的 `onInit` 注入；引擎回退到静止姿态；`.egm` 的骨骼/动画尚未实现） |
| `props` 中出现未知键、`props` 不是对象、`behavior` 不是路径数组 | 拒绝 |
| 蒙皮网格使用的 shader 缺少可用的 `skinVertex` | 警告（默认 shader 包含蒙皮变体；否则回退到绑定姿态） |
| 2D `width/height <= 0`；`rect` 缺少 color | 拒绝 |
| `props.graphicPipeInput.pipe` / `props.canvas.pipe` 指向不存在的 pipe；同一个 pipe 被多个相机或多个画布引用 | 拒绝 |
| 画布的 `image` 输入、相机的 `targetWidth`/`targetHeight` 输入未连接 | 拒绝 |
| `propertyPipes` 指向不存在的物体/端口，或端口类型不匹配；同一端口被多条管道连接；动态 image 连接成环 | 拒绝 |
| 带 `graphicPipeInput` 的物体没有 `camera` prop；带 `canvas` prop 的物体不是 2D | 拒绝/警告（见上） |
| behavior 路径对应的脚本不存在、类名不匹配、基类与 world 不符、重复挂载或不在 `Scripts/` 下 | 拒绝 |
| `mesh` 没有 `shader` prop | 警告（引擎不会渲染该网格） |
| 物体挂载多个重复脚本，或存在仅大小写不同的重名 | 拒绝 |
| `rayTracingSupersampling` 不是 ≥ 1 的整数 | 拒绝 |
| 相机的 `raytracingShader` 配置不存在、不是 JSON、缺少 `shader` 字段或计算 SPIR-V 不存在 | 警告 |
| `skyboxMode` 不是已知值；`skyboxTime`/`skyboxVariant` 不是 int32；`clearColor` 不是四个有限数；`clearColor.a` 不在 `[0,1]` 内；`skybox` 为绝对路径或逃出 `Assets/Skyboxes/` | 拒绝 |
| `cubemap`/`shader` 模式下 `skybox` 为空；JSON 不存在、不可读或格式不匹配；cubemap 面路径无效，或路径非空但文件缺失；shader JSON 缺少 `fragment` 或引用的 SPV 缺失 | 警告（渲染器回退） |
| 相机没有 `graphicPipeInput` / pipe 为空，或画布没有 `canvas.pipe` | 警告 |
| 2D 同一组（rect / canvas）内 z 重复 | 警告（行为未定义） |
| 没有 3D 相机 | 警告（引擎默认相机） |
| 灯光超过 8 个、纹理超过 16 个 | 警告（引擎上限） |
| 模型/shader 文件不存在 | 警告（构建或运行可能失败） |
| `Assets/Images` 为空或不存在 | 不出错；生成器只使用 `Scripts/`，不读取 Images |
| `pipes` 中存在旧版的 `imageWidth`/`imageHeight` | 读取时接受并忽略；图像大小在运行时由画布/相机端口决定 |

### 7. 与引擎/SDK 的契约

| 生成代码依赖 | 提供者 |
| --- | --- |
| 引擎公共头（`<engine/...>`）、`EngineG::engineg` 导入目标 | 编辑器自带的 SDK（`engineg.dll`） |
| `BasicObject`/`BasicObject2D`/`Root2D`、属性类型、`MonoBehavior`/`MonoBehavior2D`、`GraphicPipe`/`Canvas` | `engineg.dll`（已设为 SHARED；导出与 SDK 打包待完成） |
| 四个聚合方法（含 `onReversedUpdate`/`onReversedRender`）与 `using` 消歧 | 已有 |
| `onInit` 与六钩子 behavior 生命周期（含后序回调） | 已有（`onInit` 在窗口与 Vulkan 创建之前执行） |
| `AnimatorProp`、`Skeleton`、`Mesh` 骨骼/影响/clip、`AnimationRuntime`、光栅/光追蒙皮 | 已有（Assimp 路径）；`.egm` 骨骼/动画待实现 |
| `EngineProperties`/`EngineWindowProperties`/`EngineGraphicsProperties`/`EngineAudioProperties`（`<engine/EngineProperties.hpp>`） | 规划新增（见[项目属性与引擎组成](project-properties.md)） |
| `Engine(BasicObject*, BasicObject2D*, const EngineProperties&)`、`properties()`、`graphics()`、`audio()`、`update(dt)`、`render()` | 构造与两部件接口规划新增；旧的 `(w,h,title)` 构造保留为过渡重载 |
| `engineg::setAssetRoot(path)` | 新增（SDK 导出的自由函数） |
| 工具链一致：C++17、同一 MinGW 运行库、`engineg.dll` 与生成项目的 ABI 匹配 | SDK 的 `toolchain.json` |

生成的项目使用 `find_package(EngineG CONFIG REQUIRED)` + `engineg_add_project(Demo)`，不访问 EngineG 源码树。

### 8. 示例

根目录 `data.json`：`name=Demo, target=Demo`，`engine.graphics.window` 默认 1600x900、位置居中、可调整大小，`engine.audio` 使用默认管线与音量/静音设置。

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

### 9. 扩展点（不在 v4）

- 生成代码的单线程选项；
- 图片资产属性（`Assets/Images` 的引擎侧消费）；
- 代码生成对 `Objects` 文件变更的增量输出（当前为全量重写）；
- 通过 SDK 版本协商的 ABI 检查与运行时版本查询。

## 功能

- [读取项目数据与脚本源码信息，生成 3D/2D 物体类、`EngineState`、引擎属性与 `main.cpp`。](../../help/develop/src/editor/codegen/CodeGenerator.md)
- [按 `props` 组合属性基类，生成相机、画布等组件的绑定。](../../help/develop/src/editor/codegen/CodeGenerator.md)
- [统一命名、保留名、模板与再生成规则。](../../help/develop/src/editor/codegen/CodeGenerator.md)
- [生成前校验输入并报告错误，维护与脚本系统、引擎和 SDK 的契约。](../../help/develop/src/editor/codegen/CodeGenerator.md)
- [支持增量再生成与陈旧生成物清理。](../../help/develop/src/editor/codegen/CodeGenerator.md)
