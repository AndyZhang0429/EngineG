# EngineG 音视频导出设计

> 语言：简体中文 · [English (United States)](../../../en-US/design/details/audio-video-export.md)
> 状态：规划草案（2026-12-24 更新）
> 相关文档：[开发计划](../plan.md) · [编辑器设计](editor.md) · [音频系统设计](audio.md) · [项目属性与引擎组成](project-properties.md)

## 概述

音视频导出定义相机与录音器的预览/导出配置、Engine 能力查询、相机渲染选项和导出任务参数。

## 设计细节

- 每个相机与录音器保存预览和导出两套完整配置；预览和导出各自使用对应配置集。
- 旧单套配置在读取时迁移为两套配置，初始值相同。
- 检视器属性块的下拉框决定当前编辑的配置集；预览与导出行为保持不变。
- Engine 能力查询反映当前设备、驱动与构建；查询结果用于界面提示、选项状态与校验，已保存配置保持不变。
- 相机配置提供尝试硬件光追与 DLSS 模式选项；导出前执行能力与参数校验。
- 导出任务指定采样率、逻辑帧率、渲染帧率与模拟帧数/时间，输出尺寸使用项目默认窗口大小；文件容器、编码器与导出界面留待后续。

### 1. 目标与边界

目标：

- 为未来的音视频导出提供统一的配置模型：`CameraProp` 与 `RecorderProp` 各自保存两套配置——**Preview (Default)** 与 **Export (Default)**。
- 预览（Preview (Default)）配置只用于项目预览；导出（Export (Default)）配置只用于音视频导出。
- 两套配置互不回退、互不合并，也不会自动同步。
- `Engine` 提供硬件光追与 DLSS 可行性的查询接口。
- 相机配置增加 `tryHardwareRayTracing` 与 `dlssMode` 选项。
- 编辑器在 Camera 与 Recorder 属性块右上角各提供一个下拉框，用于切换当前查看与编辑的配置集。
- 导出任务显式指定音频采样率、逻辑帧运行频率、渲染帧运行频率和模拟帧数/时间；导出输出大小使用项目默认窗口大小。

本稿不定义：

- 导出容器、视频/音频编码器、码率与输出路径；
- 导出界面、进度显示与取消规则；
- DLSS 的具体接入方式、缩放倍率、Ray Reconstruction 等附加模式；
- 两套内置配置之外的命名配置集合。

“Preview (Default)”与“Export (Default)”中的“Default”是内置配置集的名称，不是“恢复默认值”的动作。

### 2. 术语与不变量

- **项目预览**：编辑器中的 Scene、Game、2D Layout 预览，以及通过 Game 面板 **开始**/**停止** 启动的编辑器内运行时。项目预览只读取 Preview (Default) 配置。
- **音视频导出**：未来由编辑器发起的离线音视频渲染任务。导出只读取 Export (Default) 配置。
- **配置集**：`CameraProp` 与 `RecorderProp` 各自拥有的完整字段集合。JSON 键为 `preview` 与 `export`，C++ 成员为 `preview` 与 `exportConfig`（`export` 是 C++ 关键字）。编辑器下拉框显示 **Preview (Default)** 与 **Export (Default)**；简体中文界面显示为 **预览（默认）** 与 **导出（默认）**。
- **编辑视图**：属性块右上角的下拉框只决定当前显示和编辑哪一套配置，不决定预览或导出实际使用哪一套配置。

不变量：

1. 预览路径只解析 Preview (Default) 配置；导出路径只解析 Export (Default) 配置。
2. 任意一套配置缺失或字段非法时，只按该配置集自己的默认值处理或报告校验错误；不得从另一套配置回退、补齐或复制。
3. 在检视器中切换下拉框不会改变预览或导出行为；编辑一套配置不会修改另一套配置。
4. 物体级共享数据不复制：`transform`/`transform2D`、层级、`behavior` 与脚本仍只有一份。
5. 能力查询只读、无副作用；查询结果不写入项目配置。

### 3. 两套配置的数据模型

#### 3.1 CameraProp

`props.camera` 由当前的单套字段对象改为包含 `preview` 与 `export` 两个对象；每个对象保存完整的相机字段集合，并增加 §6 定义的相机选项。旧单套格式在读取时按 §3.3 迁移。

```json
{
  "camera": {
    "preview": {
      "fov": 1.0471975511965976,
      "near": 0.1,
      "far": 1000.0,
      "rayTracing": false,
      "tryHardwareRayTracing": true,
      "rayTracingSupersampling": 1,
      "dlssMode": "off",
      "raytracingShader": "",
      "skyboxMode": "solidColor",
      "skybox": "",
      "skyboxTime": 0,
      "skyboxVariant": 0,
      "clearColor": [0.0, 0.0, 0.0, 0.0]
    },
    "export": {
      "fov": 1.0471975511965976,
      "near": 0.1,
      "far": 1000.0,
      "rayTracing": false,
      "tryHardwareRayTracing": true,
      "rayTracingSupersampling": 1,
      "dlssMode": "off",
      "raytracingShader": "",
      "skyboxMode": "solidColor",
      "skybox": "",
      "skyboxTime": 0,
      "skyboxVariant": 0,
      "clearColor": [0.0, 0.0, 0.0, 0.0]
    }
  }
}
```

- 相机字段 `fov`/`near`/`far`/`rayTracing`/`rayTracingSupersampling`/`raytracingShader`/天空盒字段/`clearColor` 全部属于配置集；两套配置各自保存、互不影响。
- 新增字段 `tryHardwareRayTracing` 与 `dlssMode` 的定义见 §6。
- 物体 ID、名称、类名、父级、子级、`behavior`、`transform` 等共享字段不会复制到两套配置中。

#### 3.2 RecorderProp

`props.recorder` 同样由单套对象改为包含 `preview` 与 `export` 两个对象，每个对象保存 RecorderProp 的完整可序列化字段集合：

```text
"recorder": {
  "preview": { ...RecorderProp 可序列化字段... },
  "export":  { ...RecorderProp 可序列化字段... }
}
```

- 当前音频设计中的 `RecorderProp` 只有由 Transform 派生的位置、朝向与速度，没有独立的可序列化字段；因此首版两套配置可以为空对象，今后的录音器字段必须同时加入两套配置。
- 录音器在项目预览中使用 `preview` 配置，在音视频导出中使用 `export` 配置；位置与朝向仍来自共享的世界变换。

#### 3.3 默认值与迁移

- 新建物体的两套配置都使用各自字段的出厂默认值；其中 `tryHardwareRayTracing` 默认为 `true`，`dlssMode` 默认为 `"off"`。
- 读取旧的单套 `camera` 或 `recorder` 属性时，在内存中把它迁移为 `preview`，并把同一组值复制给 `export` 作为初始值；此后两套配置独立编辑与保存。
- 写回时总是写出完整的两套配置；缺失的一套配置不得从另一套推断或补齐。
- 缺省或损坏的配置集只使用该配置集自身的默认值或报告校验错误，不回退到另一套配置。

#### 3.4 C++ 表示（规划）

- 将现有相机字段提取为 `CameraConfig`；该类型同时包含 `tryHardwareRayTracing` 与 `dlssMode`。
- `Camera` 持有 `CameraConfig preview` 与 `CameraConfig exportConfig`；`CameraProp` 仍然暴露 `Camera camera`，脚本通过 `camera.preview.*` / `camera.exportConfig.*` 访问两套配置。
- `RecorderConfig`、`Recorder` 与 `RecorderProp` 采用同样的模式。
- 旧脚本中的单套访问方式（如 `camera.rayTracing`）需要迁移到对应配置集；是否提供只读兼容别名不在本稿范围内。

### 4. 检视器中的配置集切换

- Camera 与 Recorder 属性块的标题栏右上角各有一个下拉框，选项为 **Preview (Default)** 与 **Export (Default)**；简体中文界面显示为 **预览（默认）** 与 **导出（默认）**。
- 选择哪一项只决定当前显示与编辑的配置集：选择 **Export (Default)** 时，字段编辑写入 `export`；选择 **Preview (Default)** 时写入 `preview`。
- 打开属性块时默认显示 **Preview (Default)**。下拉框的选择是编辑器界面状态，不写入项目数据，也不进入代码生成。
- 两套配置互不影响；切换下拉框不会复制、同步或恢复默认值。
- 预览与导出实际使用的配置集由执行路径决定，与下拉框当前选项无关。

### 5. Engine 能力查询

`Engine` 增加两个只读查询；它们只报告当前 `Engine` 实例所创建设备与构建的能力，不改变状态：

| 接口 | 含义 |
| --- | --- |
| `bool hardwareRayTracingAvailable() const` | 当前设备与构建是否可使用硬件光追路径（Vulkan 1.2 + `VK_KHR_acceleration_structure` + `VK_KHR_ray_query`，且硬件光追着色器与管线初始化成功）。 |
| `bool dlssAvailable() const` | 当前设备、驱动与构建是否可使用 DLSS。未编译 DLSS 支持、缺少所需 DLSS/NGX 运行时，或设备不支持时返回 `false`。 |

- 既有的 `bool rayTracingAvailable() const` 保留，表示引擎的光追管线是否可用（包含软件与硬件路径）；它不是硬件光追的专用查询。
- 查询在 `Engine` 构造完成后有效，结果在该 `Engine` 实例生命周期内保持稳定；未取得设备时返回 `false`。
- 查询是只读的，不初始化或切换硬件光追、DLSS，也不修改项目配置。
- 编辑器使用查询结果显示提示、禁用或标注当前不可用的选项；不会因为查询结果为 `false` 而自动改写已保存的配置。

### 6. 相机的硬件光追与 DLSS 选项

DLSS 指 NVIDIA DLSS 超分辨率；本稿只定义模式字段与目标行为，实际接入由后续实现完成。

以下字段位于 `CameraConfig`，因此 Preview (Default) 与 Export (Default) 各有一份：

| 字段 | 类型 | 默认 | 语义 |
| --- | --- | --- | --- |
| `tryHardwareRayTracing` | bool | `true` | 在 `rayTracing` 开启时尝试使用硬件光追。若 `hardwareRayTracingAvailable()` 为 `false`，或硬件路径初始化失败，则回退到内置软件光追路径；为 `false` 时不尝试硬件路径。 |
| `dlssMode` | enum | `"off"` | DLSS 模式：`off`、`quality`、`balanced`、`performance`、`ultraPerformance`。 |

- `tryHardwareRayTracing` 默认为 `true`，以保持当前引擎优先尝试硬件光追的行为；它只在 `rayTracing` 为 `true` 时生效。
- `dlssMode` 只在 `dlssAvailable()` 为 `true` 时生效；设置为非 `off` 而 DLSS 不可用时：
  - 编辑器显示校验警告，但保留已保存的值；
  - 项目预览回退为 `off`，并给出一次警告；
  - 音视频导出在预检阶段失败，不静默降级为 `off`，避免导出结果与 Export (Default) 不一致。
- DLSS 模式与 `rayTracing`/`tryHardwareRayTracing` 独立存储；DLSS 可适用的渲染路径（光栅、光追或两者）由 DLSS 接入实现决定。
- `DlssMode` 枚举值为 `Off`、`Quality`、`Balanced`、`Performance`、`UltraPerformance`；JSON 使用对应的全小写模式名。

### 7. 导出任务参数

导出任务是独立于预览配置和相机/录音器配置集的运行时任务；以下参数属于导出任务本身，不属于 `CameraProp`、`RecorderProp` 或 `EngineProperties`。

| 参数 | 类型/单位 | 语义 |
| --- | --- | --- |
| `sampleRate` | 正整数，Hz | 导出音频的采样率；只影响导出结果，不改变实时预览的音频设备采样率。 |
| `logicFrameRate` | 正数（double），Hz | 逻辑模拟帧运行频率，可为小数；每个逻辑步固定推进 `1 / logicFrameRate` 秒，与渲染帧率无关。 |
| `renderFrameRate` | 正整数，fps | 输出视频的渲染帧频率；逻辑帧与渲染帧可以不是 1:1。 |
| `simulationFrames`（等价的 `simulationTime`） | 正整数帧 / 秒 | 模拟长度。规范值为模拟帧数；`simulationTime = simulationFrames / logicFrameRate` 秒。导出界面可以输入模拟帧数或时间，按逻辑帧率换算为整数模拟帧。 |

- 输出宽度和高度使用项目属性中的默认窗口宽度与高度（规划中的 `data.json.engine.graphics.window.width` / `height`；当前 v1 对应 `data.json` 顶层的 `window.width` / `height`），导出任务不提供单独的输出大小设置。
- 输出大小不使用编辑器当前窗口、Game 面板预览大小或用户运行期调整后的窗口大小。
- 模拟帧数与时间采用同一长度的两种输入方式；存储和运行时以整数模拟帧数为准。
- 逻辑帧、渲染帧与音频采样之间的精确对齐与取整规则由导出实现确定。

### 8. 音视频导出流程（规划）

- 音视频导出是独立的离线任务，使用 Export (Default) 配置渲染每个相机并混合录音器音频；不读取 Preview (Default) 配置。
- 项目预览（含 Game 面板的开始/停止）只读取 Preview (Default) 配置，不读取 `export`。
- 导出任务在启动时固定使用当时的导出配置；运行中的导出不受之后编辑的影响。
- 导出任务按 §7 指定采样率、逻辑帧率、渲染帧率和模拟长度；输出大小固定为项目默认窗口大小。文件容器、编码器、码率、输出路径、音画同步的精确取整细节与离线确定性策略留待后续导出设计。

### 9. 代码生成与校验影响

- 代码生成器读取并写出 `camera` 与 `recorder` 的两套配置；生成的初始化代码分别设置 `preview` 与 `exportConfig` 的字段，包括 `tryHardwareRayTracing` 与 `dlssMode`。
- 生成代码使用 `CameraConfig`/`RecorderConfig`、`preview`/`exportConfig`；JSON 使用 `preview`/`export`。
- 相机/录音器字段按配置集分别校验；错误路径带有 `preview` 或 `export` 配置集前缀。
- 校验 `dlssMode` 枚举与 `tryHardwareRayTracing` 类型；DLSS 不可用时不得自动改写已保存的配置；导出预检对不可用的 DLSS 模式报错。
- 旧单套数据按 §3.3 迁移；旧脚本对 `camera.*`/`recorder.*` 的访问需要迁移到对应配置集。
- 新的公共类型与 Engine 查询接口按[项目结构设计](project-structure.md) §5.1 的导出方案进入 SDK 公共头。

### 10. 测试与验收

- 旧的单套相机/录音器数据迁移为两套配置，初始值一致，之后独立编辑。
- 修改 `export` 配置不影响 Scene/Game/2D Layout 预览及 **开始**/**停止** 使用的 `preview` 配置；修改 `preview` 配置不影响导出结果。
- 检视器下拉框只切换编辑视图；切换后保存并重新打开项目，两套配置内容保持不变。
- `tryHardwareRayTracing` 在硬件可用时使用硬件路径；硬件不可用或初始化失败时回退软件路径；为 `false` 时不尝试硬件路径。
- 查询接口在支持/不支持硬件光追与 DLSS 的环境中返回正确结果，且不改变设备状态。
- DLSS 模式在可用时生效；不可用时预览回退、导出预检失败，且不静默降级。
- 导出任务的采样率、逻辑帧率、渲染帧率与模拟长度按指定值生效；模拟帧数与时间换算正确。
- 导出输出大小等于项目默认窗口的宽度和高度，不随编辑器窗口或预览窗口尺寸变化。
- 导出的音视频使用 Export (Default) 配置；项目预览始终使用 Preview (Default) 配置。

### 11. 待确认

1. RecorderProp 的两套配置具体包含哪些字段（当前只有 Transform 派生状态；是否需要音频导出专用字段）。
2. 构建后的独立可执行文件与游戏运行包应使用 Preview (Default) 还是 Export (Default) 配置。
3. DLSS 适用的渲染路径（光栅、光追或两者）、是否支持 Ray Reconstruction 或 DLAA，以及完整模式列表。
4. 除每个属性块右上角的下拉框外，是否还需要全局联动的配置集切换入口。
5. 音视频导出的容器、编码器、码率、输出路径、音画同步的精确取整细节与离线确定性策略。
6. 导出任务参数（采样率、逻辑帧率、渲染帧率、模拟帧数/时间）的允许范围与默认值。

## 事项

- [ ] 实现相机与录音器的预览/导出两套配置、独立编辑与旧数据迁移。
- [ ] 在属性块右上角提供下拉框，用于切换当前编辑的配置集。
- [ ] 让项目预览与导出只使用各自的配置集，互不回退、互不同步。
- [ ] 让 Engine 提供硬件光追与 DLSS 可行性查询。
- [ ] 为相机配置提供尝试硬件光追与 DLSS 模式选项，并定义不可用时的行为。
- [ ] 让导出任务支持指定采样率、逻辑帧率、渲染帧率与模拟帧数/时间。
- [ ] 让导出输出的尺寸使用项目默认窗口宽度与高度。
- [ ] 在编辑器中实现音视频导出的流程与校验，并设计导出容器、编码器与导出界面。
