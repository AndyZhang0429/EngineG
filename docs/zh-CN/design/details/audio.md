# EngineG 音频系统设计

> 语言：简体中文 · [English (United States)](../../../en-US/design/details/audio.md)
> 状态：已实现（2026-12-26 更新；声音后端采用 OpenAL Soft）
> 相关文档：[音视频导出设计](audio-video-export.md) · [项目属性与引擎组成](project-properties.md)

## 概述

音频系统为 3D 发声体、2D 声源与录音器提供统一的混音与声学效果，输出后端采用 OpenAL Soft。声学追踪利用场景 BVH 估算遮挡与透射，并通过射线追踪和下一事件估计估算早期反射与混响尾音；空间化与多普勒由 OpenAL 处理。

## 设计细节

- 3D 发声体、2D 声源、录音器与物体声学性质是可在同一物体上组合的独立属性。
- 录音器建立场景的声学监听点；3D 声源经录音器进入声学路径，2D 声源直接进入混音总线。
- 音频管线由全局管线配置定义；声源输出经总线、效果发送与主输出混合。
- 声学射线追踪在独立工作线程上使用场景快照计算遮挡、反射与尾音，平滑后的结果驱动声学效果。
- 引擎负责声源与声学语义、音频解码和追踪；OpenAL 负责设备输出、空间化、效果与多普勒。
- 无可用音频设备时，音频系统降级为静音，引擎与编辑器继续运行。

### 1. 目标与边界

目标：

- 场景中的 3D 物体可通过 `audioEmitter` 发声；2D 物体可通过专用的 `audioSource2D` 声源物体发声（非空间化）。
- 以一个录音器（`recorder`，`RecorderProp`）作为场景的声学接收点并驱动混音；3D 声音具备距离衰减、方向性、遮挡、反射和多普勒效应。
- 3D 发声体与 2D 声源接入同一张混音图（总线、效果链、发送与 `Master`），2D 声源不经过声学与多普勒路径。
- 声音后端采用 **OpenAL Soft**：设备输出、混音、3D 空间化、多普勒以及 EFX 混响、滤波与总线发送均由 OpenAL 处理。
- 支持物体级声学材质，由**声学射线追踪**计算直达声的透射与遮挡、早期反射和混响尾音。
- 全局**音频管线**（总线、效果链、发送与主输出）可配置。
- 与现有 `Objects/`、属性组件组合方式、代码生成、编辑器、SDK 和打包流程保持一致。
- 没有音频设备、没有射线追踪或 CPU 性能较弱时，引擎仍可使用，并会明确降级。

本设计中的“音频追踪”专指**声学射线追踪**，即在场景几何上追踪声路，与渲染光追无关。渲染所用的 `VK_KHR_ray_query` BLAS/TLAS 只服务于画面，音频不读取也不依赖它们。

v1 不包含：

- 波动声学、边缘衍射、完整房间模态。
- 多录音器或分屏的独立混音（v1 仅支持单录音器）。
- 任意带反馈的 DSP 节点图（v1 仅使用 OpenAL EFX 可表达的发送与效果槽子集）。
- 强制要求 HRTF 或 Ambisonics（OpenAL Soft 支持时可选 HRTF；默认使用标准立体声 3D 空间化）。
- 对动态蒙皮网格做精确的逐三角形声学追踪（先用代理或包围盒代替）。

### 2. 总体架构

```mermaid
flowchart TB
    logic["逻辑线程：Engine::update(dt)<br/>变换 / 行为"]
    snapshot["AudioSceneSnapshot<br/>3D 发声体 / 2D 声源 / 录音器 / 声学物体"]
    acoustic["AcousticWorker<br/>CPU BVH，射线追踪"]
    service["音频服务线程<br/>命令消费 / 流式解码 / 声源调度"]
    openal["OpenAL Soft<br/>3D 声源 / 2D 相对源 / EFX 混音 / 多普勒"]
    device["音频设备"]

    logic -->|"发布快照 + 命令队列"| snapshot
    snapshot --> acoustic
    snapshot --> service
    acoustic -->|"双缓冲 AcousticResponse"| service
    service -->|"PCM 缓冲区队列 + 声源/监听器/EFX 属性"| openal
    openal -->|"混音输出"| device
```

实现边界：

- **OpenAL 后端**：引入 **OpenAL Soft**（OpenAL 1.1 + EFX）作为统一音频后端，由它负责设备与上下文、声源混音、3D 空间化、距离衰减、方向性、多普勒、HRTF（可选）以及 EFX 滤波、效果和辅助发送；引擎不再自行实现设备回调混音器和 3D 空间化。
- **解码层**：OpenAL 不解码容器格式；引擎侧解码器（可复用 LibraryLoader 中的 `miniaudio`，只用其解码能力，不用其设备与混音功能）把 WAV、FLAC、OGG 等格式解码为 PCM，再写入 OpenAL 缓冲区队列；流式播放通过多个缓冲区排队实现。
- 内部解码统一为 48 kHz PCM（根据 OpenAL 与扩展支持选择 16-bit 或 32-bit float 缓冲区）；设备采样率、声道布局和输出格式由 OpenAL 负责。
- **引擎职责**：声源与声学语义、PCM 解码和缓冲区队列、逻辑总线图到 OpenAL EFX 的编译、声学射线追踪，以及把射线结果映射到 OpenAL 直接滤波器、辅助声源和 EFX 发送。
- **线程边界**：OpenAL Soft 拥有内部混音线程与设备线程；引擎的音频服务线程负责消费快照和命令、进行流式解码以及更新 OpenAL 状态。逻辑线程和声学工作线程不直接操作 OpenAL 的声源、缓冲区与效果；OpenAL 混音线程不访问场景物体，也不等待 `sceneMutex_`。
- v1 仅使用一个录音器。2D 声源直接进入混音图的总线，不经过录音器、声学和多普勒路径。

### 3. 物体组件与数据模型

沿用“物体能力由属性组件集合决定”的现有模型，新增四个属性组件：

| `props` 键 | C++ 类型 | 3D/2D | 作用 |
| --- | --- | --- | --- |
| `audioEmitter` | `AudioEmitterProp` | 3D | 3D 发声体：声源、播放、空间化、衰减、总线 |
| `audioSource2D` | `AudioSource2DProp` | 2D | 2D 声源：声源、播放、音量/音高/声像、总线 |
| `acoustic` | `AcousticProp` | 3D | 物体声学性质：吸收、透射、散射 |
| `recorder` | `RecorderProp` | 3D | 录音器：位置/朝向/速度，场景的声学接收点 |

组合规则：

- `audioEmitter` 只能挂载到 3D 物体上，`audioSource2D` 只能挂载到 2D 物体上。
- 一个物体最多有一个 `audioEmitter`、一个 `audioSource2D`、一个 `acoustic` 和一个 `recorder`。
- `acoustic` 不要求物体带 `audioEmitter`；墙、门、玻璃等静态物体只需挂载 `acoustic`。
- 只有带 `audioEmitter` 或 `audioSource2D` 的物体才作为声源进入管线；`audioSource2D` 始终走非空间化分支，只进入混音图，不经过 `recorder`、声学和多普勒。
- 只有带 `recorder` 的物体（或编辑器预览录音器）才作为 3D 声学接收点；2D 声源的输出不依赖 `recorder`。
- `audioEmitter` 与 `audioSource2D` 都通过 `bus` 字段接入同一张混音图，`bus` 必须在管线中定义。

#### 3.1 3D 发声体 `AudioEmitterProp`

3D 发声体只能挂载到 3D 物体上。以下均为生成到物体类中的作者字段，不包含运行态字段：

| 字段 | 类型 | 默认 | 说明 |
| --- | --- | --- | --- |
| `clip` | string | `""` | 相对 `Assets/Audio/` 的音频片段路径 |
| `autoplay` | bool | `true` | 构造完成后自动开始播放 |
| `loop` | bool | `true` | 音频片段循环播放 |
| `volume` | float | `1.0` | 声源增益 |
| `pitch` | float | `1.0` | 基础音高（再乘多普勒系数） |
| `bus` | string | `"SFX"` | 目标音频总线，必须在管线中定义 |
| `attenuationModel` | `"inverse"` / `"linear"` / `"exponential"` | `"inverse"` | 距离衰减模型 |
| `minDistance` | float | `1.0` | 该距离内不衰减 |
| `maxDistance` | float | `100.0` | 超过后静音，可作为剔除距离 |
| `rolloff` | float | `1.0` | 衰减强度 |
| `innerAngle` | float（度） | `360` | 方向性内锥，全增益 |
| `outerAngle` | float（度） | `360` | 方向性外锥；之外为 `outerGain` |
| `outerGain` | float [0,1] | `1.0` | 外锥增益 |
| `doppler` | float [0,2] | `1.0` | 多普勒缩放，0 为关闭 |
| `occlusion` | bool | `true` | 是否启用直达声遮挡/透射追踪 |
| `reflections` | bool | `true` | 是否启用早期反射/混响尾音追踪 |

- 发射轴采用物体本地的 **-Z**，与相机和灯光一致。
- 3D 发声体的世界位置由所属物体的 `Transform` 决定；多普勒和位置更新由引擎从世界变换自动推导，用户无需编写速度字段。
- 字段到 OpenAL 声源的映射为：`volume` → `AL_GAIN`、`pitch` → `AL_PITCH`、`attenuationModel`/`minDistance`/`maxDistance`/`rolloff` → 距离衰减参数、`innerAngle`/`outerAngle`/`outerGain` → `AL_CONE_*`、`doppler` → 多普勒控制；位置、速度与方向由引擎在每个控制周期更新。
- 运行态只读接口：`playing()`、`paused()`、`time()`、`duration()`、`finished()`。
- 播放控制：`play()`、`pause()`、`stop()`、`seek(seconds)`、`setClip(path)`；修改在下一个音频块生效。多普勒和空间化由引擎内部处理，不要求脚本轮询。

示例（普通音频片段发声体）：

```json
"props": {
  "mesh": { "source": "...", "color": [1.0, 1.0, 1.0] },
  "shader": { "config": "mesh.json" },
  "audioEmitter": {
    "clip": "Clips/engine_loop.ogg",
    "autoplay": true,
    "loop": true,
    "volume": 0.9,
    "bus": "SFX",
    "attenuationModel": "inverse",
    "minDistance": 1.0,
    "maxDistance": 80.0,
    "rolloff": 1.0,
    "doppler": 1.0,
    "occlusion": true,
    "reflections": true
  }
}
```

#### 3.2 2D 声源 `AudioSource2DProp`

2D 声源供 2D 开发使用，是非空间化声源，不经过 `recorder`、声学 BVH、多普勒或 3D 空间化路径；它与 3D 发声体共用同一套音频管线，并通过 `bus` 接入混音图：

| 字段 | 类型 | 默认 | 说明 |
| --- | --- | --- | --- |
| `clip` | string | `""` | 相对 `Assets/Audio/` 的音频片段路径 |
| `autoplay` | bool | `true` | 构造完成后自动开始播放 |
| `loop` | bool | `true` | 音频片段循环播放 |
| `volume` | float | `1.0` | 声源增益 |
| `pitch` | float | `1.0` | 基础音高 |
| `pan` | float [-1,1] | `0.0` | 立体声声像：-1 最左，0 居中，+1 最右 |
| `bus` | string | `"SFX"` | 目标音频总线，必须在管线中定义 |

- 运行态只读接口与 3D 发声体一致：`playing()`、`paused()`、`time()`、`duration()`、`finished()`；控制方法为 `play()`、`pause()`、`stop()`、`seek(seconds)`、`setClip(path)`。
- 2D 声源的声音不随物体在 `Layout2D` 中的位置或尺寸变化；它没有方向性、距离衰减、遮挡、反射或声学追踪。
- 2D 声源映射为 OpenAL 的非空间化相对源（`AL_SOURCE_RELATIVE`）；声像通过相对位置或立体声角度实现，`volume`/`pitch` 映射到 `AL_GAIN`/`AL_PITCH`，`bus` 映射到对应的 OpenAL EFX 发送与滤波配置。
- 2D 声源作为混音图的输入源接入 `bus`，经过该总线的 OpenAL EFX 效果、滤波与总线增益，并与 3D 发声体一同由 OpenAL 混音器输出；二者共享声部上限（`maxVoices`）、声部虚拟化、命令队列和总线路由。
- 与 3D 发声体一样，运行态字段不写入 `Objects/<id>.json`；音频片段解码失败只影响该声源并记录警告，不阻止其他声源混音。
- 编辑器为 2D 声源提供 **2D Audio Source** 物体预设（见 §9.2）：创建 2D 物体并添加 `audioSource2D`，无需渲染属性即可发声。

示例：

```json
"props": {
  "audioSource2D": {
    "clip": "Clips/ui_confirm.ogg",
    "autoplay": false,
    "loop": false,
    "volume": 1.0,
    "pitch": 1.0,
    "pan": 0.0,
    "bus": "UI"
  }
}
```

#### 3.3 物体声学性质 `AcousticProp`

`AcousticProp` 使物体进入声学 BVH。不带该属性组件的物体对声音透明，因此旧项目不受影响。

| 字段 | 类型 | 默认 | 说明 |
| --- | --- | --- | --- |
| `enabled` | bool | `true` | 关闭后不参与追踪 |
| `geometry` | `"auto"` / `"mesh"` / `"box"` | `"auto"` | `auto`：有网格时用网格，否则用盒体 |
| `absorption` | float[3] [0,1] | `[0.15, 0.15, 0.15]` | 低/中/高频吸收能量比例 |
| `transmission` | float[3] [0,1] | `[0.0, 0.0, 0.0]` | 穿透后保留的能量比例 |
| `scattering` | float [0,1] | `0.2` | 反射从镜面到漫反射的比例 |

- **频段**（v1）：低 < 500 Hz；中 500–2000 Hz；高 > 2000 Hz。三个系数数组都按这个顺序。
- 每个频段的反射能量为 `1 - absorption - transmission`，负值钳到 0；不允许 `absorption[i] + transmission[i] > 1`（校验时报错）。
- `transmission` 全为 0 表示不透声的墙；玻璃、窗帘等可设置部分透射。直达声多次穿过时逐次相乘。
- `scattering` 只改变反射方向分布，不改变能量守恒。
- `mesh` 使用 `MeshProp` 的三角面；`box` 使用物体局部单位立方体经 `Transform` 缩放后的 6 个面。`auto` 在没有网格时退化为盒体。
- 声学属性是**物体级**的，v1 不按 `Mesh` 子网格或材质分别计算；蒙皮网格在 v1 中使用包围盒或代理，避免逐帧重建完整 BVH。
- 每个物体提供一个声学材质；声学追踪通过命中物体的 id 查表获取三个频段的材质参数。

常用预设（仅作为编辑器的填充值，仍可编辑）：

| 预设 | absorption（低/中/高） | transmission（低/中/高） | scattering |
| --- | --- | --- | --- |
| 混凝土 | 0.02 / 0.03 / 0.05 | 0 / 0 / 0 | 0.20 |
| 木头 | 0.15 / 0.10 / 0.08 | 0 / 0 / 0 | 0.15 |
| 玻璃 | 0.05 / 0.03 / 0.02 | 0.80 / 0.70 / 0.50 | 0.05 |
| 金属 | 0.02 / 0.01 / 0.02 | 0 / 0 / 0 | 0.10 |
| 窗帘 | 0.35 / 0.55 / 0.70 | 0.05 / 0.02 / 0.00 | 0.50 |
| 地毯 | 0.25 / 0.45 / 0.65 | 0 / 0 / 0 | 0.70 |

示例（一堵墙）：

```json
"props": {
  "mesh": { "source": "architecture/wall.obj", "color": [0.8, 0.8, 0.8] },
  "shader": { "config": "mesh.json" },
  "acoustic": {
    "enabled": true,
    "geometry": "mesh",
    "absorption": [0.05, 0.10, 0.18],
    "transmission": [0.00, 0.00, 0.00],
    "scattering": 0.20
  }
}
```

#### 3.4 录音器 `RecorderProp`

录音器是场景的声学接收点，负责接收空间化与声学追踪的结果，是混音与录音的接收端：

- 可挂载到 3D 相机或任意 3D 物体上；位置、朝向和速度由世界变换得到。
- v1 只保留一个有效 `recorder`。存在多个 `recorder` 时，编辑器发出警告，运行时取场景遍历中的第一个；没有录音器时，3D 声音静音并给出一次警告，2D 声音不受影响。
- 编辑器场景预览可使用编辑器相机作为临时录音器；游戏预览与由“开始”启动的运行使用项目的 `recorder`。只有当前获得焦点的预览视图驱动声音。

> 规划中的音视频导出将 RecorderProp 的配置同样拆分为 Preview (Default) 与 Export (Default) 两套；项目预览与音视频导出分别只读取对应配置集，互不回退。详见[音视频导出设计](audio-video-export.md)。

### 4. 音频管线

#### 4.1 信号路径

```mermaid
flowchart TB
    subgraph engine["引擎（解码 / 声学 / 调度）"]
        clip3d["音频片段（3D 发声体）"] --> decode3d["解码 / PCM 缓冲区队列"]
        clip2d["音频片段（2D 声源）"] --> decode2d["解码 / PCM 缓冲区队列"]
        acoustics["AcousticResponse<br/>直达遮挡/透射、早期反射、尾音"]
    end
    subgraph openal["OpenAL Soft"]
        src3d["3D 主声源<br/>滤波/增益/空间化/多普勒"]
        taps["早期反射抽头声源<br/>延时/方向/增益"]
        src2d["2D 相对源<br/>音量/音高/声像"]
        efx["EFX 滤波器 / 效果槽 / 辅助发送"]
        mixer["OpenAL 混音器"]
    end
    decode3d --> src3d
    decode3d -.->|"缓冲区复制 + 延时"| taps
    acoustics -->|"直达路径滤波/增益"| src3d
    acoustics -->|"每抽头延时/方向/增益"| taps
    acoustics -.->|"尾音发送参数"| efx
    decode2d --> src2d
    src3d --> efx
    taps --> efx
    src2d --> efx
    efx --> mixer
    mixer --> device["音频设备"]
```

2D 声源经 PCM 解码后写入 OpenAL 相对源，跳过录音器、多普勒和声学路径，经音量、音高、声像及 `bus` 对应的 EFX 滤波与发送进入 OpenAL 混音器。3D 发声体写入 OpenAL 3D 源，空间化、衰减、方向性和多普勒由 OpenAL 处理；声学追踪结果映射为主源的直接滤波与增益、额外的延时反射抽头声源，以及尾音的 EFX 发送参数。两类声源共用同一个 OpenAL 混音器和 EFX 管线，并输出到音频设备。

#### 4.2 全局管线资产

管线定义位于 `Assets/Audio/pipeline.json`（运行期资产，随包复制；路径由项目属性 `data.json.engine.audio.pipeline` 指定，默认为 `Audio/pipeline.json`）。引擎把其中可由 OpenAL EFX 表达的总线与效果编译为声源直接滤波器、辅助发送和 EFX 效果槽；文件缺失时使用内置默认管线：

- `Master`
- `SFX`、`Music`、`Voice`、`UI` 都直接送 `Master`
- `Master` 是隐式的最终输出总线；主输出音量与静音分别由项目属性 `engine.audio.masterVolume` / `muted` 初始化，运行期通过 `AudioControl` 修改，不保存在 `pipeline.json` 中
- 音频质量默认为 `medium`，约 64 个活动声部

```json
{
  "format": "engineg.audiopipeline",
  "version": 1,
  "sampleRate": 48000,
  "maxVoices": 64,
  "acoustics": {
    "quality": "medium",
    "maxDistance": 100.0
  },
  "doppler": {
    "enabled": true,
    "speedOfSound": 343.0,
    "metersPerUnit": 1.0,
    "maxShift": 0.5
  },
  "buses": [
    {
      "name": "Music",
      "parent": "Master",
      "gain": 0.70,
      "effects": [
        { "type": "highpass", "frequency": 60.0 }
      ],
      "sends": [
        { "bus": "Hall", "gain": 0.20 }
      ]
    },
    {
      "name": "SFX",
      "parent": "Master",
      "gain": 1.0,
      "effects": [],
      "sends": []
    },
    {
      "name": "Hall",
      "parent": "Master",
      "gain": 0.50,
      "effects": [
        { "type": "reverb", "room": 0.70, "damping": 0.50, "wet": 1.0 }
      ],
      "sends": []
    }
  ]
}
```

管线语义（v1，编译到 OpenAL EFX）：

- 逻辑上，总线仍是命名的混音路由（每个总线有唯一的 `name`，`Master` 为隐式的最终输出总线）；v1 只支持可映射到 OpenAL EFX 的管线，不再承诺任意 DSP 节点图、嵌套效果链或反馈图。
- 编译规则：
  - 滤波器类效果（`lowpass` / `highpass` / `bandpass`）编译为 OpenAL 声源的直接滤波器或辅助发送滤波器；
  - 效果类（`reverb`、`echo`、`chorus`、`flanger`、`compressor`、`equalizer` 等 OpenAL Soft 支持的 EFX 效果）各占一个 EFX 效果槽；
  - `sends` 编译为 `AL_AUXILIARY_SEND_FILTER`；`gain` 与 `parent` 折入声源 `AL_GAIN` 和发送增益；
  - 主输出音量 `engine.audio.masterVolume`（或运行期的 `setMasterVolume`）与 `muted` 由引擎折入所有声源与发送增益（v1 不实现母带限幅器）。
- OpenAL EFX 资源约束：每个声源的辅助发送数受 `AL_MAX_AUXILIARY_SENDS` 限制，效果槽数量由 OpenAL 设备或 OpenAL Soft 决定；超限、带环或需要多个串联效果才能表达的总线，在编辑器校验时报错或给出降级警告。
- `convolver`（`ir` 目录）、自定义 DSP 链、母带限幅器、`snapshots` 以及 OpenAL 混音过程中的动态节点图不在 v1 范围内，后续可通过 OpenAL Soft 扩展或引擎后置处理补充。
- 禁止环（包括 `parent` 与 `send` 组合形成的环）；编辑器校验会阻止构建，运行期加载失败则回退到内置管线。
- 每个 3D 发声体和 2D 声源的 `bus` 都必须在管线中；未知 `bus` 在运行期回退到 `Master` 并给出警告。
- 总线与效果参数由音频服务线程写入 OpenAL，并在约 10–20 ms 内平滑；静音和切换使用短淡化，避免采样级跳变。
- 不在 OpenAL 混音线程中增删声源或效果槽；编辑器修改管线后，由音频服务线程在安全点更新 EFX 配置并交叉淡入。

#### 4.3 各声源的音频路径

- **3D 发声体**：PCM 写入 OpenAL 3D 声源，由 OpenAL 完成空间化、距离衰减、方向性、多普勒以及 HRTF（可选）。声学直达响应映射为该声源的直接滤波器与增益；早期反射抽头映射为额外的延时、方向、增益 OpenAL 声源；尾音通过 EFX 混响发送。
- **2D 声源**：PCM 写入 OpenAL 相对源，跳过录音器、多普勒与声学路径；经 `AL_GAIN`、`AL_PITCH`、声像以及 `bus` 对应的 EFX 滤波与发送进入 OpenAL 混音器，并与 3D 发声体共享混音输出和声部预算。
- **混响尾音**：由 OpenAL EFX reverb 实现，参数由射线统计映射（见 §5）；声学尾音与总线上作为创意效果的混响分开配置，避免重复叠加。
- **声部限制**：超过 `maxVoices` 时，引擎按有效响度、距离和优先级对相应的 OpenAL 声源做虚拟化或淡出；被剔除的声部保留播放位置，恢复时淡入，同时受 OpenAL 可用声源和 EFX 槽位上限约束。

#### 4.4 管线控制 API

脚本通过 `engine().audio()` 访问全局控制（运行时语义，具体签名在实现阶段定稿）：

- `setMasterVolume(v)`、`setMuted(bool)`；
- `setBusGain(name, v)`、`setBusMuted(name, bool)`；
- 调整声学质量或关闭追踪（用于设置菜单或性能降级）。

发声体与 2D 声源的播放、暂停由对应属性组件自身的方法完成；命令经逻辑线程到音频服务线程的队列传递，由音频服务线程转换为 OpenAL 声源、缓冲区和 EFX 更新。逻辑线程不直接调用 OpenAL，OpenAL 混音线程也不操作引擎物体。

`setMasterVolume()` 与 `setMuted()` 的初始值来自项目属性 `data.json.engine.audio`；运行期修改只改变引擎音频部分的状态，不回写项目属性。

### 5. 声学射线追踪

#### 5.1 几何与 BVH

- 从 `AcousticProp.enabled` 为真的物体收集声学几何：`mesh` 使用世界变换后的三角形；`box` 使用单位盒；`auto` 按 §3.3 选择。
- 构建独立的 CPU BVH（三角形加物体 id 与材质 id）。静态物体的 BVH 只构建一次；物体世界变换变化时按脏集合更新。
- 声学 BVH 与渲染光追场景完全独立：无论渲染 RT 资源被关闭、使用软件回退还是在 GPU 上运行，声学系统都能工作。
- 每帧或每个控制周期，逻辑线程发布 `AudioSceneSnapshot`（包含录音器、3D 发声体、2D 声源和声学物体的变换、材质、脏标记，以及声源播放状态）；声学工作线程在副本上追踪，不触碰场景物体树。
- 移动的蒙皮网格在 v1 中通过包围盒或静态代理参与，避免在声学工作线程中重建完整的蒙皮三角形。
- 自遮挡：射线起点从发声体或录音器的世界位置沿法线或任意方向偏移少量 epsilon；发声体所属物体默认不遮挡自身的直达声。

#### 5.2 直达声：遮挡与透射

对每个启用 `occlusion` 的 3D 发声体：

1. 取发声体到录音器的线段；沿线处理所有声学命中（可能穿过玻璃、窗帘等透射面），逐次累乘各频段的 `transmission`。
2. 若所有频段的能量都低于阈值或全为 0，直达声被遮挡；否则得到直达声的三频段传输增益。
3. 叠加上距离衰减、空气吸收和方向性，得到直达路径的方向、延迟（路径长度除以声速）以及三频段增益。
4. 遮挡状态在约 80–150 ms 内交叉淡化，避免录音器或物体移动时在边界抖动产生爆音。

OpenAL 映射：直达路径的遮挡/透射结果写入 3D 主声源的直接滤波器与增益；v1 用 OpenAL 滤波器（以低通为主）加增益来近似三频段响应，精确的三频段滤波留待后续 DSP 或扩展。

#### 5.3 早期反射与尾音

采用**录音器发射路径追踪 + 对发声体的下一事件估计（NEE，next-event estimation）**：

1. 每个控制周期，从录音器按低差异序列发射 `N` 条射线，最多经过 `B` 次反射（v1 建议 1–3 次，按质量档位）。
2. 射线命中声学表面后，按 `absorption`、`transmission`、`scattering` 采样反射分支（镜面或漫反射）或透射分支，并按频段衰减能量。
3. 在每个命中点，向每个活动 3D 发声体执行一次可见性/透射 NEE；若路径成立，按反射率、立体角或距离、方向性累计成一条早期反射声路。该声路的到达方向取录音器到首个反射面的方向，延时取总路径长度。
4. 声路数量和每帧能量均有有限预算；每个发声体保留固定上限的早期反射抽头（例如 8–16 个），按延时和能量聚类，超出部分并入混响尾音。
5. 剩余能量由射线统计参数生成**混响尾音**：三频段衰减率和能量根据路径命中统计估算，映射为 OpenAL EFX reverb 参数，并通过辅助发送混入；卷积 IR 作为后续增强，不阻塞 v1。
6. 射线只命中带 `AcousticProp` 的物体；没有该属性组件的物体视为空气，不阻断声音。

特性：

- 早期反射和直达声都是同一发声体在不同时间与频率上的抽头；延时、三频段增益和方向共同决定空间感与可懂度。
- 射线使用低差异序列并在多个控制周期内累积，以降低随机噪声；移动或遮挡切换时，新旧响应交叉淡化。
- 所有追踪都在 CPU 工作线程上执行，结果以双缓冲的 `AcousticResponse` 发布；音频服务线程只读取平滑后的响应并更新 OpenAL。
- 频率上限与射线判定：每条声路只保留三频段增益；三频段滤波由 2 个分频器（crossover）加增益实现，实时早期反射不做完整的逐频点卷积。
- **OpenAL 映射**：直达路径写入 3D 主声源的直接滤波器与增益；早期反射抽头编译为额外的延时 OpenAL 声源（共享解码缓冲区，带独立的延时、方向和增益）；尾音参数写入 EFX reverb 辅助发送。受 EFX 单个直接滤波器与有限辅助发送的限制，v1 对抽头做滤波与增益近似，逐抽头的三频段 DSP 留待后续。
- 不计算衍射；墙角和门缝处的绕射留待后续。

#### 5.4 更新率、预算与质量档

| 档位 | 直达声 | 早期反射 | 尾音 | 射线/更新约定（默认） |
| --- | --- | --- | --- | --- |
| `off` | 仅距离/方向性，不查询 BVH | 无 | 无 | 无射线 |
| `low` | 每个发声体一条直达线段 | 无 | 无 | 30–60 Hz |
| `medium` | 直达 + 透射 | 录音器射线 16 条，1 次反射 | EFX reverb（射线统计） | 约 20 Hz |
| `high` | 直达 + 透射 | 录音器射线 64 条，1–2 次反射 | EFX reverb（更细统计，IR 后置） | 约 20–30 Hz |

以上数字是可配置的初始预算，最终由性能测试确定。参数位于 `pipeline.json.acoustics`。

预算保护：

- 按 `maxDistance`、静音状态、`occlusion`/`reflections` 标志和活动声部优先级挑选参与追踪的发声体；
- 反射追踪使用共享的录音器射线，成本不会按发声体数量直接倍增；NEE 只对预算内的发声体执行；
- 声学工作线程未能及时完成时沿用上一批平滑结果并减少下一批射线数，避免阻塞 OpenAL 混音或音频服务线程，或使其欠载；
- 场景规模过大或 CPU 性能不足时自动降档，并在 Console/Profiler 中给出警告。

#### 5.5 多普勒与路径延迟

路径长度决定到达延时（早期反射抽头和可选的直达声延时），而运动会改变路径长度。v1 的多普勒由 OpenAL 根据声源和监听器速度与声速计算（§6）；早期反射抽头的路径延时只决定到达时间，随控制周期更新并平滑，不额外叠加第二套多普勒。若将来需要精确模拟“传播延迟造成的多普勒”，应关闭 OpenAL 原生多普勒，并把路径延时改为逐样本可变延迟线；二者只能取其一。

### 6. 多普勒效应

#### 6.1 OpenAL 多普勒

- 多普勒由 OpenAL 计算。每个控制周期，音频服务线程把 3D 发声体与录音器的世界位置和速度写入 OpenAL 声源和监听器（`AL_POSITION`/`AL_VELOCITY`）；速度由相邻快照的世界变换求得并做低通平滑，未来接入物理系统后可直接读取刚体线速度。
- 声速与全局开关：`AL_SPEED_OF_SOUND = pipeline.doppler.speedOfSound / metersPerUnit`；`pipeline.doppler.enabled=false` 时关闭 OpenAL 多普勒（`AL_DOPPLER_FACTOR=0`）。
- `AudioEmitterProp.doppler` 作为每声源的缩放：`0` 关闭该声源的多普勒；其余值按 `1 + (raw - 1) * doppler` 的语义缩放声源速度或音高，并受 `pipeline.doppler.maxShift` 限幅，最后与 `pitch` 相乘；结果在约 20–50 ms 内平滑。
- `RecorderProp` 映射为 OpenAL 监听器，其速度由变换自动得到；2D 声源使用相对源且速度为零，不参与多普勒。
- OpenAL 使用的物理模型等价于（`d` 为录音器到发声体的单位向量，`v_s`、`v_l` 分别为发声体和录音器的速度）：

```text
raw = (c + dot(v_l, d)) / (c + dot(v_s, d))
```

  引擎不自行重采样多普勒，只负责设置声源和监听器速度、声速与缩放参数，并在测试中验证输出音高变化。

#### 6.2 v1 近似

- 多普勒作用于发声体的 OpenAL 主声源与反射抽头声源的整体输出，使用同一音高系数。
- 早期反射路径已有各自的延时；v1 不按每条反射路径的不同相对速度分别计算多普勒。
- 后续如需逐路径多普勒或传播延迟多普勒，可关闭 OpenAL 原生多普勒并改用可变延迟线；这会引入更大的延迟线，并需要处理路径拓扑切换。

### 7. 线程、生命周期与 Engine 集成

#### 7.1 线程模型

| 线程 | 职责 |
| --- | --- |
| 逻辑线程 | `Engine::update`、物体变换与行为、音频属性组件更新、发布场景、录音器、3D 发声体和 2D 声源快照与命令 |
| 音频服务线程（引擎） | 消费快照和命令；流式解码与 OpenAL 缓冲区队列；更新 OpenAL 声源、监听器和 EFX 状态；读取 `AcousticResponse` 并更新直接滤波器、反射抽头声源与尾音 EFX 发送 |
| 声学工作线程 | BVH 更新、直达与反射追踪、尾音参数估计；写入双缓冲 `AcousticResponse` |
| OpenAL Soft 内部混音线程 | 混合 OpenAL 声源，执行 3D 空间化、多普勒、EFX 滤波与效果以及设备输出；不访问引擎物体 |

实时约束：

- 音频服务线程、声学工作线程和 OpenAL 混音线程不访问 `BasicObject`，不持有 `sceneMutex_`，也不等待场景锁；它们只处理值类型的快照和命令。
- OpenAL API 调用集中在音频服务线程；逻辑线程和声学工作线程不直接操作 OpenAL 的声源、缓冲区与 EFX 资源。
- 每个 3D 发声体和 2D 声源的命令队列是 SPSC 环形缓冲区；流式解码的缓冲区队列由音频服务线程提前填充，避免 OpenAL 声源欠载。
- 混音、空间化与 EFX 的实时处理由 OpenAL Soft 内部线程完成；引擎不在混音线程中解码、分配内存或等待锁。
- 场景快照由 `Engine::update` 发布；音频服务线程在两次发布之间对位置、增益和音高进行插值，并更新 OpenAL。

#### 7.2 Engine 生命周期

- `Engine` 由**图像部分**（窗口、Vulkan、渲染）与**音频部分**（`AudioSystem`）组成，构造时持有项目属性中的 `EngineProperties`（见[项目属性与引擎组成](project-properties.md)）；音频部分使用其中的 `audio.pipeline`、`audio.masterVolume` 和 `audio.muted` 作为启动配置。
- 构造流程中，场景根和录音器就绪后初始化 `AudioSystem` 以及 OpenAL 设备与上下文，并应用项目属性的初始音量和静音状态；析构时先于图像部分和物体树销毁音频服务线程与 OpenAL 上下文。
- `Engine::update(dt)` 在行为更新后发布音频快照；`onInit` 中设置的属性组件在首个音频周期生效；`onStart` 时创建或恢复 OpenAL 声源并开始播放。
- `setPaused(true)` 暂停音频逻辑与输出（保持设备打开或静音，取决于配置）；`reloadSceneAssets()` 清理并重建音频场景、BVH 和资产；`setSceneRoots()` 停止旧场景的声音并重建。
- 编辑器内嵌预览使用编辑器自身的预览属性与 **Audio Preview** 开关；生成的游戏运行时使用项目的 `EngineProperties`，默认使用项目的 `RecorderProp`（映射为 OpenAL 监听器）。
- 没有音频设备或 OpenAL 初始化失败时，优先使用 OpenAL Soft 的 null 输出设备，否则禁用音频服务；引擎与编辑器继续运行并输出一次警告，所有音频 API 变为安全的空操作。

### 8. 资产与项目结构

新增运行期资产根目录：

```text
Assets/
└─ Audio/
   ├─ pipeline.json              # 全局管线、质量、多普勒与声学设置
   ├─ Clips/                     # 3D 发声体与 2D 声源使用的音频文件
   └─ IR/                        # 可选的卷积混响脉冲响应（后续扩展）
```

- 3D 发声体与 2D 声源的 `clip` 都相对 `Assets/Audio/`。
- 支持的音频文件由解码层决定（OpenAL 只接收 PCM）；初始目标是 WAV、FLAC、OGG Vorbis，MP3、Opus 可按需启用。解码失败只影响该声源并记录警告。
- 项目导出与游戏打包已递归复制 `Assets/**`，因此音频资产会自动随包；运行包不需要带入 `Objects`。
- `pipeline` 是运行期资产，不经过代码生成；编辑器读取同一文件进行校验、在检视器中给出提示并编辑管线。

依赖：

- **OpenAL Soft**：OpenAL 1.1 + EFX 后端实现，提供设备与上下文、混音、3D 空间化、距离衰减、方向性、多普勒、EFX 滤波、效果与辅助发送，以及可选的 HRTF（`ALC_SOFT_HRTF`）。需要作为 LibraryLoader 包或随 SDK 分发的动态库引入；Windows 上通常为 `OpenAL32.dll`，编辑器与运行包必须携带同一份运行时。
- `miniaudio`（LibraryLoader 已有包）：只使用解码能力把音频文件解码为 PCM（不创建输出设备，也不做混音）；在引擎内由一个 `.cpp` 定义 `MINIAUDIO_IMPLEMENTATION`。也可替换为其他解码库，不影响 OpenAL 后端。
- 引擎不再自行实现设备回调混音器、3D 空间化、多普勒和 EFX 效果；保留声学射线追踪、总线图到 OpenAL EFX 的编译、PCM 流式缓冲与声源调度。
- 不改变渲染光追依赖。

### 9. 代码生成、编辑器与 SDK

#### 9.1 数据与代码生成

- `Objects/<id>.json` 支持 `props.audioEmitter`、`props.audioSource2D`、`props.acoustic`、`props.recorder`。
- 生成类按现有方式继承对应的属性组件类型；生成的初始化只写作者字段，不写运行态只读字段（与 `AnimatorProp` 的约定相同）。
- 生成器从 `data.json.engine.audio` 生成 `Generated/EngineProperties.hpp` 的音频字段；`main.cpp` 通过 `EngineProperties` 把它们传给 `Engine`，音频部分在 `setAssetRoot` 后按 `audio.pipeline` 解析管线。
- `Assets/Audio/pipeline.json` 与音频文件是运行期资产，不生成 C++；引擎在 `setAssetRoot` 后解析。
- 生成器默认值与 C++ 默认值一致；未知字段在校验时报错，可选字段缺省时使用默认值。
- 脚本通过 `dynamic_cast<AudioEmitterProp*>(owner())`、`dynamic_cast<AudioSource2DProp*>(owner())` 等方式访问；全局混音通过 `engine().audio()`。

#### 9.2 编辑器

- 检视器新增四类组件块，字段按 §3 渲染：
  - `AudioEmitter`：文件、播放、音量、音高、空间化、`bus`、衰减、方向性、多普勒、遮挡/反射开关；
  - `AudioSource2D`：文件、播放、音量、音高、声像、`bus`（无空间化、衰减、多普勒或声学字段）；
  - `Acoustic`：材质预设、三频段 `absorption`/`transmission`、`scattering` 与 `geometry`；
  - `Recorder`：将 3D 物体标记为录音器或声学接收点。
- 对象面板的右键菜单新增 **Audio Emitter** 与 **2D Audio Source** 预设：前者用于 3D 物体（需要遮挡时再手动添加 `acoustic`）；后者在 2D 根下创建带 `audioSource2D` 的 2D 物体（无需渲染属性即可发声，需要可见元素时可再添加 `rect` 或 `canvas`）。
- 文件面板支持把音频片段拖到 3D 发声体或 2D 声源的 Clip 字段，也支持把管线 JSON 拖到项目属性字段。
- 新增 **Audio** 面板（或复用可停靠面板），用于编辑 `pipeline.json` 中的总线、发送和效果链（限制在 OpenAL EFX 可表达的范围内），并显示总线电平与活动声部；v1 不做任意节点图连线。
- 编辑器的 **Audio Preview** 开关默认静音，开启后输出声音；场景预览使用编辑器相机作为临时录音器，游戏预览和运行时使用项目的 `recorder`。只有当前获得焦点的预览视图驱动声音，且只有一个录音器。
- 2D 声源不依赖 `recorder`，在游戏预览与由“开始”启动的运行中始终按 `bus` 进入混音图并输出；在编辑器的场景预览中同样参与混音。
- 场景的声学调试层（可选开关）绘制录音器射线、直达路径、反射点、遮挡状态以及每个发声体的延时与多普勒；不参与运行时渲染。

#### 9.3 校验

构建前至少校验以下内容：

- 音频片段文件存在，且格式可解码；
- `audioEmitter` 只能挂载到 3D 物体，`audioSource2D` 只能挂载到 2D 物体；世界不匹配时报错；
- `audioEmitter` / `audioSource2D` 的 `bus` 在管线中存在；管线总线无重名、无环，`parent`/`send` 目标存在，效果类型和参数合法，且能编译到 OpenAL EFX（效果与滤波器受 OpenAL Soft 支持，发送数不超过设备的 `AL_MAX_AUXILIARY_SENDS`，效果槽数量不超限）；
- 一个场景最多有一个活动录音器（否则警告并给出确定性回退）；3D 发声体没有录音器时给出警告；
- 2D 声源不需要 `recorder`，也不参与 `acoustic`、多普勒或声学 BVH；
- `acoustic` 的数组长度与值域合法，`absorption + transmission ≤ 1`；声学几何可解析；
- 蒙皮物体或无几何物体的声学代理降级在使用时给出警告。

#### 9.4 SDK 与运行时

- 新的属性组件头文件、`EngineProperties` 与 `AudioControl` 接口进入引擎公共头；仍需按[项目结构设计](project-structure.md) §5.1 的 `ENGINEG_API` 导出方案导出对应类和自由函数。
- 生成的项目不需要额外链接库（miniaudio 解码已编译进 `engineg.dll`）；**OpenAL Soft 运行时动态库**随 SDK 与运行包分发（编辑器与生成的项目共用同一份），按现有运行时 DLL 规则打包；链接导入库还是运行时加载，由实现阶段确定。
- `Engine` 的构造与析构仍由生成的 `main.cpp` 驱动；`main.cpp` 传入由 `data.json.engine` 生成的 `EngineProperties`，音频部分据此初始化；无需额外生成参数。

### 10. 性能、质量与测试

#### 10.1 质量档与预算

- 质量档与射线预算见 §5.4；`off` 只做非射线的声学设置，`low` 保证弱 CPU 可用，`medium` 为默认，`high` 用于展示或高端机器。
- 默认 `maxVoices` 约为 64；声道以立体声为主，活动声部超过预算时按有效响度、距离和优先级虚拟化。
- 声学工作线程数可配置（v1 为 1–2 个线程）；静态 BVH 复用，动态物体按脏标记更新。
- 性能指标包括 OpenAL Soft 混音与声源开销、流式缓冲区欠载次数、声学追踪每批耗时、活动声部与射线数、EFX 槽位与辅助发送使用量；编辑器的 Profiler/Console 可显示这些指标。

#### 10.2 测试

- **离线混音测试**（OpenAL Soft 的 loopback/null 输出）：用固定 PCM 注入 3D 发声体与 2D 声源，渲染到内存 PCM，验证空间化、总线增益、发送、EFX 滤波与效果、淡化以及 2D/3D 路由；不依赖声卡。
- **2D 声源**：验证 `audioSource2D` 的 `clip` 播放、循环、`seek(seconds)`、暂停，OpenAL 相对源的 `volume`、`pitch`、`pan`，总线/EFX 路由，声部上限与命令队列；确认没有录音器时仍能输出，不进入声学 BVH 或多普勒路径，也不增加声学工作线程负载。
- **多普勒**：给定 3D 发声体与录音器的速度和方向，通过 OpenAL 输出的音高变化验证方向、缩放、限幅与平滑；验证停止、关闭多普勒以及 2D 声源情况下不产生多普勒变化。
- **声学追踪**：用一个盒子或两面墙的已知几何，验证直达遮挡、玻璃透射、延迟与路径长度一致以及反射次数；检查遮挡切换不会产生爆音。
- **声学材质**：校验 `absorption`/`transmission` 与反射率计算、三频段滤波输出。
- **线程与生命周期**：`setSceneRoots`、`reloadSceneAssets`、开始/停止、无音频设备以及销毁顺序。
- **OpenAL 后端集成**：OpenAL Soft 设备与上下文创建、null 设备回退、EFX 槽位与辅助发送上限、流式缓冲区欠载与恢复、动态库缺失时的安全降级。
- **编辑器**：3D 发声体、2D 声源（含 2D Audio Source 预设）、`acoustic`、`recorder` 的属性组件序列化/生成/校验往返；`pipeline.json` 编译到 OpenAL EFX 的合法性校验；音频资源路径在项目导出/打包中保留。

#### 10.3 验收场景

1. 在房间中放置声源和录音器，打开或关闭一扇玻璃门，直达声与早期反射随门的状态变化。
2. 声源高速掠过录音器，音高连续变化，不产生爆音。
3. 在 2D 布局中放置 2D 声源并指定 `UI`/`SFX` 总线，调节总线效果或发送后，输出随之变化；项目没有 `recorder` 时，2D 声源仍能正常发声。
4. 将 3D 发声体与 2D 声源指定到不同总线，调节总线与效果后输出变化；销毁或更换根后旧声音停止。
5. 没有音频设备或 GPU 光追时仍能启动；声学追踪可单独关闭。

### 11. 实施阶段

| 阶段 | 内容 | 验收 |
| --- | --- | --- |
| A0 基础 | OpenAL Soft 接入与 null/loopback、PCM 解码层、`pipeline.json` → OpenAL EFX 映射、3D 发声体、2D 声源（`audioSource2D`）、录音器、音频片段播放、基本总线/EFX | 无设备也能运行；3D 发声体与 2D 声源都能定位到总线并混音输出 |
| A1 声学直达 | `AcousticProp`、CPU BVH、直达声遮挡/透射、映射到 OpenAL 3D 声源的直接滤波器与增益、质量档 | 墙后声音变闷；关闭或打开门后效果生效 |
| A2 多普勒与空间化 | 3D 发声体与录音器速度、OpenAL 多普勒、可选 HRTF、录音器 UI 参数、编辑器预览录音器 | 运动中音高连续变化；2D 声源不受影响 |
| A3 反射/尾音 | 录音器射线 NEE、早期反射抽头声源、EFX reverb 尾音、交叉淡化、调试显示 | 早期反射延时与路径一致；默认质量档可实时运行 |
| A4 编辑器/管线 | Audio 面板、检视器（含 2D Audio Source 预设）、OpenAL EFX 管线校验、SDK 头文件与导出、OpenAL Soft 运行时打包、资源拖放 | 项目从 Objects 到运行包全程可用 |
| A5 扩展 | Opus、卷积 IR、更完整的 HRTF 配置、GPU 声学追踪、OpenAL 之外的自定义 DSP 链 | 按需求另行排期，不阻塞 A0–A4 |

### 12. 风险与待确认问题

1. **OpenAL Soft 依赖与分发**：需要新增 OpenAL Soft 包，并把运行时动态库（如 `OpenAL32.dll`）随 SDK 与游戏包分发；需确认版本、许可证说明以及跨平台构建与动态加载方式。
2. **EFX 管线映射边界**：OpenAL EFX 的辅助发送槽数量、效果类型和单个直接滤波器限制会影响 `pipeline.json` 的表达能力；v1 是否接受只支持可映射子集？超限或不支持的效果如何降级？
3. **单录音器**：v1 的单录音器是否足够？若需要分屏或多相机同时监听，则需要每个录音器独立的混音视图。
4. **尾音与混响精度**：v1 用射线统计映射 EFX reverb；是否需要逐声源卷积 IR（以及是否引入卷积混响扩展）？
5. **声学几何质量**：动态蒙皮物体或可破坏物体在 v1 使用代理包围盒是否可接受？
6. **空间化与 HRTF**：OpenAL 标准立体声 3D 加可选 HRTF 是否足够，还是需要 Ambisonics/B-format？
7. **预算**：最大活动声部、每批射线数、OpenAL 声源与 EFX 槽位以及控制率，需要根据目标机器实测后冻结。

## 实现说明

- 运行时代码位于 `src/engine/audio/`（`AudioPipeline`、`AudioSystem`、`AudioAcoustics`），属性组件位于 `src/engine/objects/properties/`。
- 经典 OpenAL EFX 滤波器没有截止频率参数；`pipeline.json` 中滤波器的 `frequency` 会保留并通过校验警告提示，实际映射使用增益参数。
- 早期反射抽头最多渲染 8 个，每个抽头使用整段解码 PCM 作为静态 OpenAL 缓冲区；超过 15 秒的片段只参与混响尾音统计，不创建抽头声源。
- 可选 HRTF 由 `acoustics.hrtf` 配置，通过 `ALC_SOFT_HRTF` 请求；设备不支持时回退到标准立体声空间化。
- 多普勒通过 OpenAL Soft 的每声源 `AL_DOPPLER_FACTOR` 实现；`doppler.maxShift` 由音频服务按预计频移截断。
- 编辑器提供 Audio 面板、Audio Preview 开关、音频属性检视器/预设、资源拖放和管线校验；预览/导出分套配置属于音视频导出设计。

## 事项

- [x] 实现 3D 发声体（`audioEmitter`）：空间化播放、距离衰减、方向性与总线路由。
- [x] 实现 2D 声源（`audioSource2D`）：非空间化混音，不经过录音器、多普勒与声学路径。
- [x] 实现录音器（`recorder`）：作为场景的声学接收点与混音监听端。
- [x] 实现物体声学性质（`acoustic`）：吸收、透射与散射材质。
- [x] 实现音频管线：总线、效果链、发送与主输出，由全局管线资产配置。
- [x] 实现声学射线追踪：直达声遮挡与透射、早期反射与混响尾音。
- [x] 实现多普勒效应与 OpenAL 3D 空间化。
- [x] 实现编辑器、代码生成与 SDK 集成：属性编辑、校验、资源与运行期接入。
