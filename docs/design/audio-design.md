# EngineG 音频系统设计

> 状态：设计草案（2026-12-22 更新，声音后端采用 OpenAL Soft）
> 配套：[开发计划](plan.md) · [项目属性与引擎组成](project-properties.md) · [项目结构](project-structure.md) · [编辑器设计](editor-design.md) · [生成代码规范](codegen-spec.md) · [脚本设计](script-design.md)
> 范围：3D 发声体（audioEmitter）、2D 声源（audioSource2D）、录音器（recorder）、物体声学性质、多普勒效应、音频管线、声学射线追踪。
> 后端：OpenAL Soft（OpenAL 1.1 + EFX）负责设备输出、混音、3D 空间化、多普勒和 EFX 效果；引擎负责声源/声学语义、PCM 解码与声学射线追踪，并把结果映射到 OpenAL。

## 1. 目标与边界

目标：

- 场景中的 3D 物体可以通过 `audioEmitter` 发声；2D 物体可以通过专用的 `audioSource2D` 声源物体发声（非空间化）；
- 用一个录音器（`recorder`，`RecorderProp`）作为场景的声学接收点并驱动混音；3D 声音有距离衰减、方向性、遮挡、反射和多普勒；
- 3D 发声体与 2D 声源都接入同一张混音图（bus、效果链、send、Master），2D 声源不经过声学/多普勒路径；
- 声音后端引入 **OpenAL Soft**：设备输出、混音、3D 空间化、多普勒与 EFX 混响/滤波/总线发送由 OpenAL 处理；
- 支持物体级声学材质，由**声学射线追踪**计算直达声的透射/遮挡、早期反射和混响尾音；
- 全局**音频管线**（bus、效果链、send、master）可配置；
- 与现有 `Objects/`、props 组合、代码生成、编辑器、SDK 和打包流程一致；
- 没有音频设备、没有射线追踪或 CPU 较弱时，引擎仍然可用并明确降级。

本设计中的“音频追踪”专指**声学射线追踪**（在场景几何上追踪声路），与渲染光追无关。渲染的 `VK_KHR_ray_query` BLAS/TLAS 只服务画面，音频不读取或依赖它。

首版不做：

- 波动声学、边缘衍射、完整房间模态；
- 多录音器/splitscreen 独立混音（v1 单录音器）；
- 任意带反馈的 DSP 节点图（v1 使用 OpenAL EFX 可表达的 send/效果槽子集）；
- 强制 HRTF/Ambisonics（OpenAL Soft 可用时可选 HRTF；默认使用标准立体声 3D 空间化）；
- 对动态蒙皮网格做精确逐三角形声学追踪（先使用代理/包围盒）。

## 2. 总体架构

```mermaid
flowchart TB
    logic["逻辑线程：Engine::update(dt)<br/>transform / behaviors"]
    snapshot["AudioSceneSnapshot<br/>3D emitter / 2D 声源 / recorder / 声学物体"]
    acoustic["AcousticWorker<br/>CPU BVH，射线追踪"]
    service["音频服务线程<br/>命令消费 / 流式解码 / 声源调度"]
    openal["OpenAL Soft<br/>3D 源 / 2D 相对源 / EFX 混音 / 多普勒"]
    device["音频设备"]

    logic -->|"发布快照 + 命令队列"| snapshot
    snapshot --> acoustic
    snapshot --> service
    acoustic -->|"双缓冲 AcousticResponse"| service
    service -->|"PCM buffer 队列 + 源/监听器/EFX 属性"| openal
    openal -->|"混音输出"| device
```

实现边界：

- **OpenAL 后端**：引入 **OpenAL Soft**（OpenAL 1.1 + EFX）作为统一音频后端，负责设备/上下文、声源混音、3D 空间化、距离衰减、方向性、多普勒、HRTF（可选）以及 EFX 滤波/效果/辅助发送；引擎不再自己实现设备回调混音器和 3D 空间化。
- **解码层**：OpenAL 不解码容器格式；引擎侧解码器（可复用 LibraryLoader 的 `miniaudio`，仅使用解码能力，不使用其设备/混音）把 WAV/FLAC/OGG 等解码为 PCM，再写入 OpenAL buffer 队列；流式播放使用多 buffer 排队。
- 内部解码统一为 48 kHz PCM（按 OpenAL/扩展支持选择 16-bit 或 32-bit float 缓冲）；设备采样率、声道布局和输出格式由 OpenAL 处理。
- **引擎职责**：声源/声学语义、PCM 解码与 buffer 队列、逻辑总线图到 OpenAL EFX 的编译、声学射线追踪、以及把射线结果映射到 OpenAL 直接滤波器/辅助声源/EFX 发送。
- **线程边界**：OpenAL Soft 拥有内部混音与设备线程；引擎的音频服务线程负责消费快照/命令、流式解码和更新 OpenAL 状态。逻辑线程、声学 worker 不直接操作 OpenAL 对象，OpenAL 混音线程不访问场景对象、不等待 `sceneMutex_`。
- 首版一个录音器。2D 声源直接进混音图的 bus，不经过录音器/声学/多普勒。

## 3. 对象组件与数据模型

沿用现有“物体能力由 props 集合决定”的模型，新增四个 props：

| props 键 | C++ 类型 | 3D/2D | 作用 |
| --- | --- | --- | --- |
| `audioEmitter` | `AudioEmitterProp` | 3D | 3D 发声体：源、播放、空间化、衰减、总线 |
| `audioSource2D` | `AudioSource2DProp` | 2D | 2D 声源：源、播放、音量/音高/声像、总线 |
| `acoustic` | `AcousticProp` | 3D | 物体声学性质：吸收、透射、散射 |
| `recorder` | `RecorderProp` | 3D | 录音器：位置/朝向/速度，场景的声学接收点 |

组合规则：

- `audioEmitter` 只能挂在 3D 物体上，`audioSource2D` 只能挂在 2D 物体上。
- 一个物体最多一个 `audioEmitter`、一个 `audioSource2D`、一个 `acoustic`、一个 `recorder`。
- `acoustic` 不要求物体有 `audioEmitter`；墙、门、玻璃等静态物体只挂 `acoustic`。
- 只有带 `audioEmitter` 或 `audioSource2D` 的物体才会作为源进入管线；`audioSource2D` 始终走非空间化分支，只进入混音图，不经过 `recorder`/声学/多普勒。
- 只有带 `recorder` 的物体（或编辑器预览录音器）才作为 3D 声学接收点；2D 声源的输出不依赖 `recorder`。
- `audioEmitter` 与 `audioSource2D` 都通过 `bus` 字段接入同一张混音图，`bus` 必须在管线中定义。

### 3.1 3D 发声体 `AudioEmitterProp`

3D 发声体只能挂在 3D 物体上，字段如下（均为生成到物体类中的作者字段；运行态字段不写入）：

| 字段 | 类型 | 默认 | 说明 |
| --- | --- | --- | --- |
| `clip` | string | `""` | 相对 `Assets/Audio/` 的文件路径 |
| `autoplay` | bool | `true` | 构造后自动开始 |
| `loop` | bool | `true` | clip 循环 |
| `volume` | float | `1.0` | 源增益 |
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

- 发射轴采用物体本地 **-Z**，与相机/灯光一致。
- 3D 发声体的世界位置由所属物体的 `Transform` 决定；多普勒和位置更新由引擎从世界变换自动推导，不要求用户写速度字段。
- 字段映射到 OpenAL source：`volume`→`AL_GAIN`、`pitch`→`AL_PITCH`、`attenuationModel/minDistance/maxDistance/rolloff`→距离衰减参数、`innerAngle/outerAngle/outerGain`→`AL_CONE_*`、`doppler`→多普勒控制；位置/速度与方向由引擎每控制周期更新。
- 运行态只读：`playing()`、`paused()`、`time()`、`duration()`、`finished()`。
- 传输控制：`play()`、`pause()`、`stop()`、`seek(seconds)`、`setClip(path)`；修改由下一音频块消费。多普勒和空间化在引擎内部，不要求脚本采样。

示例（普通 clip 发声体）：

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

### 3.2 2D 声源 `AudioSource2DProp`

2D 声源供 2D 开发使用，是非空间化声源，不进入 `recorder`、声学 BVH、多普勒或 3D 空间化路径；它与 3D 发声体共用同一套音频管线，按 `bus` 接入混音图：

| 字段 | 类型 | 默认 | 说明 |
| --- | --- | --- | --- |
| `clip` | string | `""` | 相对 `Assets/Audio/` 的文件路径 |
| `autoplay` | bool | `true` | 构造后自动开始 |
| `loop` | bool | `true` | clip 循环 |
| `volume` | float | `1.0` | 源增益 |
| `pitch` | float | `1.0` | 基础音高 |
| `pan` | float [-1,1] | `0.0` | 立体声声像：-1 最左，0 居中，+1 最右 |
| `bus` | string | `"SFX"` | 目标音频总线，必须在管线中定义 |

- 运行时只读状态与 3D 发声体一致：`playing()`、`paused()`、`time()`、`duration()`、`finished()`；控制方法为 `play()`、`pause()`、`stop()`、`seek(seconds)`、`setClip(path)`。
- 2D 声源的声音不随物体在 `Layout2D` 中的位置/尺寸变化；它没有方向性、距离衰减、遮挡、反射或声学追踪。
- 2D 声源映射为 OpenAL 的非空间化相对源（`AL_SOURCE_RELATIVE`）；声像通过相对位置/立体声角度实现，`volume`/`pitch` 映射到 `AL_GAIN`/`AL_PITCH`，`bus` 映射到对应的 OpenAL EFX 发送/滤波配置。
- 2D 声源作为混音图的输入源接入 `bus`：经过 bus 的 OpenAL EFX 效果/滤波与 bus 增益，与 3D 发声体一起由 OpenAL 混音器输出；与其共享声部上限（`maxVoices`）、声部虚拟化、命令队列和总线路由。
- 与 3D 发声体一样，运行态字段不写入 `Objects/<id>.json`；clip 解码失败只影响该声源并记录警告，不阻止其他声源混音。
- 编辑器为 2D 声源提供 **2D Audio Source** 物体预设（见 §9.2）：创建 2D 物体并添加 `audioSource2D`，不需要渲染属性即可发声。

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

### 3.3 物体声学性质 `AcousticProp`

`AcousticProp` 让一个物体进入声学 BVH。没有该 prop 的物体对声音透明，保持旧工程不受影响。

| 字段 | 类型 | 默认 | 说明 |
| --- | --- | --- | --- |
| `enabled` | bool | `true` | 关闭后不参与追踪 |
| `geometry` | `"auto"` / `"mesh"` / `"box"` | `"auto"` | `auto`：有 `mesh` 用网格，否则用盒体 |
| `absorption` | float[3] [0,1] | `[0.15, 0.15, 0.15]` | 低/中/高频吸收能量比例 |
| `transmission` | float[3] [0,1] | `[0.0, 0.0, 0.0]` | 穿透后保留的能量比例 |
| `scattering` | float [0,1] | `0.2` | 反射从镜面到漫反射的比例 |

- **频段**（v1）：低 < 500 Hz；中 500–2000 Hz；高 > 2000 Hz。三个系数数组都按这个顺序。
- 每个频段的反射能量为 `1 - absorption - transmission`，负值钳到 0；不允许 `absorption[i] + transmission[i] > 1`（校验报错）。
- `transmission` 全 0 为不透声墙；玻璃、窗帘等可给部分透射。直达声穿过多次时逐次相乘。
- `scattering` 只改变反射方向分布，不改变能量守恒。
- `mesh` 使用 `MeshProp` 的三角面；`box` 使用物体局部单位立方体经 `Transform` 缩放后的 6 个面。`auto` 在没有 mesh 时退化为 box。
- 声学属性是**物体级**的，v1 不按 `Mesh` 子网格/材质分别计算；蒙皮网格 v1 用包围盒/代理，避免逐帧重建完整 BVH。
- 每个物体广播一个声学材质；声学追踪用命中物体的 id 查表获取这三个频段的材质参数。

常用预设（仅作为编辑器填充值，仍可编辑）：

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

### 3.4 录音器 `RecorderProp`

录音器是场景的声学接收点，负责接收空间化与声学追踪结果，作为混音与录音的接收端：

- 挂在 3D 相机或任意 3D 物体上；位置/朝向/速度由世界变换得到。
- v1 只有一个有效 `recorder`。多个 `recorder` 时编辑器给警告，运行时取场景遍历中第一个；没有录音器时 3D 声音静音并给出一次警告，2D 声音不受影响。
- 编辑器 Scene 预览可用编辑器相机作为临时录音器；Game 预览和 Start 运行使用工程的 `recorder`。只有当前获得焦点的预览视图驱动声音。

## 4. 音频管线

### 4.1 信号路径

```mermaid
flowchart TB
    subgraph engine["引擎（解码 / 声学 / 调度）"]
        clip3d["Clip（3D emitter）"] --> decode3d["解码 / PCM buffer 队列"]
        clip2d["Clip（2D 声源）"] --> decode2d["解码 / PCM buffer 队列"]
        acoustics["AcousticResponse<br/>直达遮挡/透射、早期反射、尾音"]
    end
    subgraph openal["OpenAL Soft"]
        src3d["3D Source 主源<br/>滤波/增益/空间化/多普勒"]
        taps["早期反射抽头 Source<br/>延时/方向/增益"]
        src2d["2D 相对 Source<br/>音量/音高/声像"]
        efx["EFX 滤波器 / 效果槽 / 辅助发送"]
        mixer["OpenAL 混音器"]
    end
    decode3d --> src3d
    decode3d -.->|"缓冲复制 + 延时"| taps
    acoustics -->|"直接路径滤波/增益"| src3d
    acoustics -->|"每抽头延时/方向/增益"| taps
    acoustics -.->|"尾音发送参数"| efx
    decode2d --> src2d
    src3d --> efx
    taps --> efx
    src2d --> efx
    efx --> mixer
    mixer --> device["音频设备"]
```

2D 声源经过 PCM 解码后写入 OpenAL 相对源，跳过录音器/多普勒/声学路径，经音量/音高/声像和 `bus` 对应的 EFX 滤波/发送进入 OpenAL 混音器。3D emitter 写入 OpenAL 3D 源，空间化、衰减、方向性和多普勒由 OpenAL 处理；声学追踪结果映射为主源的直接滤波/增益、额外的延时反射抽头声源和尾音 EFX 发送参数。两类声源共用同一个 OpenAL 混音器和 EFX 管线，输出到音频设备。

### 4.2 全局管线资产

管线定义放在 `Assets/Audio/pipeline.json`（运行期资产，随包拷贝；路径由项目属性 `data.json.engine.audio.pipeline` 指定，默认 `Audio/pipeline.json`）。引擎把其中可由 OpenAL EFX 表达的总线/效果编译为 source direct filter、aux send 与 EFX effect slots；没有该文件时使用内置默认管线：

- `Master`
- `SFX`、`Music`、`Voice`、`UI` 都直接送 `Master`
- `Master` 是隐式最终输出总线；输出总音量与静音分别由项目属性 `engine.audio.masterVolume` / `muted` 初始化，运行期由 `AudioControl` 修改，不保存在 `pipeline.json`
- 音频质量默认 `medium`，约 64 个活动声部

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

- 逻辑上 bus 仍是命名的混音路由（每个 bus 有唯一 `name`，`Master` 为隐式最终输出总线）；v1 只支持能映射到 OpenAL EFX 的管线，不再承诺任意 DSP 节点图、嵌套效果链或反馈图。
- 编译规则：
  - 滤波器类效果（`lowpass` / `highpass` / `bandpass`）编译为 OpenAL source 的 direct filter 或辅助发送滤波器；
  - 效果类（`reverb`、`echo`、`chorus`、`flanger`、`compressor`、`equalizer` 等 OpenAL Soft 支持的 EFX 效果）各占一个 EFX effect slot；
  - `sends` 编译为 `AL_AUXILIARY_SEND_FILTER`；`gain` 与 `parent` 折入源 `AL_GAIN` 和发送增益。
  - 输出总音量 `engine.audio.masterVolume`（或运行期 `setMasterVolume`）与 `muted` 由引擎折入所有源/发送增益（v1 不实现母带 limiter）。
- OpenAL EFX 资源约束：每个源的辅助发送数受 `AL_MAX_AUXILIARY_SENDS` 限制，效果槽数量由 OpenAL 设备/OpenAL Soft 决定；超限、带环或需要多个串联效果才能表达的总线在编辑器校验时报错或给出降级警告。
- `convolver`（`ir` 目录）、自定义 DSP 链、母带 limiter、`snapshots` 与 OpenAL 混音过程中的动态节点图不在 v1 范围，后续可通过 OpenAL Soft 扩展或引擎后置处理补充。
- 禁止环（包括 parent 和 send 组合形成的环）；编辑器校验阻止 Build，运行期加载失败则回退内置管线。
- 每个 3D emitter / 2D 声源的 `bus` 必须在管线中；未知 bus 在运行期回退 `Master` 并警告。
- bus/效果参数由音频服务线程写入 OpenAL 并在约 10–20 ms 内平滑；静音/切换使用短淡化，避免采样级跳变。
- 不在 OpenAL 混音线程中增删源或效果槽；编辑器修改管线后由音频服务线程在安全点更新 EFX 配置并交叉淡入。

### 4.3 声源声音路径

- **3D emitter**：PCM 写入 OpenAL 3D source，由 OpenAL 完成空间化、距离衰减、方向性、多普勒和 HRTF（可选）。声学直达响应映射为该源的 direct filter 与增益；早期反射抽头映射为额外的延时/方向/增益 OpenAL source；尾音通过 EFX 混响发送。
- **2D 声源**：写入 OpenAL 相对源，跳过录音器、多普勒与声学；经 `AL_GAIN`/`AL_PITCH`/声像和 `bus` 对应的 EFX 滤波/发送进入 OpenAL 混音器，与 3D 声源共享混音输出与声部预算。
- **尾音**：由 OpenAL EFX reverb（参数由射线统计映射，见 §5）实现；声学尾音与总线上作为创意效果的混响分开配置，避免重复叠加。
- **声部限制**：超过 `maxVoices` 时由引擎按有效响度/距离/优先级虚拟化或淡出对应的 OpenAL source；被剔除的声部保留播放位置，回来时淡入，同时受 OpenAL 可用 source/EFX 槽位上限约束。

### 4.4 管线控制 API

脚本通过 `engine().audio()` 访问全局控制（运行时语义，具体签名在实现阶段定稿）：

- `setMasterVolume(v)`、`setMuted(bool)`；
- `setBusGain(name, v)`、`setBusMuted(name, bool)`；
- 调整声学质量/关闭追踪（用于设置菜单或性能降级）。

发射体与 2D 声源的播放/暂停由 prop 自身方法完成；命令经逻辑线程到音频服务线程的队列，由音频服务线程转换为 OpenAL source/buffer/EFX 更新；逻辑线程不直接调用 OpenAL，OpenAL 混音线程也不操作引擎对象。

`setMasterVolume()` / `setMuted()` 的初始值来自项目属性 `data.json.engine.audio`；运行期修改只改变引擎音频部分状态，不回写项目属性。

## 5. 声学射线追踪

### 5.1 几何与 BVH

- 从带 `AcousticProp.enabled` 的物体收集声学几何：`mesh` 使用世界变换后的三角形；`box` 使用单位盒；`auto` 按 §3.3 选择。
- 构造独立的 CPU BVH（三角形 + 物体 id/材质 id）。静态物体的 BVH 只构建一次；物体的世界变换变化时按 dirty 集合更新。
- 声学 BVH 与渲染的光追 Scene 完全独立：渲染的 RT 资源可以关闭、使用软件回退或在 GPU 上，声学系统仍工作。
- 每帧/每控制周期由逻辑线程发布 `AudioSceneSnapshot`（录音器、3D emitter、2D 声源、声学物体的变换/材质/dirty 标记与声源播放状态）；声学 worker 在副本上追踪，不触碰场景对象树。
- 移动的 skinned mesh 在 v1 用包围盒/静态代理参与，避免在声学 worker 中重建完整蒙皮三角形。
- 自遮挡：ray 起点从 emitter/recorder 的世界位置沿法线或任意方向偏移少量 epsilon；emitter 所属物体默认不遮挡自身直达声。

### 5.2 直达声：遮挡与透射

对每个启用 `occlusion` 的 3D emitter：

1. 取 emitter→recorder 线段；沿线处理所有声学命中（可能穿过玻璃/窗帘等透射面），逐次累乘各频段 `transmission`。
2. 若所有频段能量低于阈值或全为 0，直达声被遮挡；否则得到直达声的三频段传输增益。
3. 加上距离衰减、空气吸收、方向性；得到直达路径的方向、延迟（路径长度/声速）和三频段增益。
4. 遮挡状态在约 80–150 ms 内交叉淡化，避免录音器/物体移动在边界抖动时爆音。

OpenAL 映射：直达路径的遮挡/透射结果写入 3D 主源的 direct filter 与增益；v1 用 OpenAL 滤波器（低通为主）加增益近似三频段响应，精确三频段滤波留待后续 DSP/扩展。

### 5.3 早期反射与尾音

采用**录音器发射路径追踪 + 对 emitter 的 next-event estimation（NEE，下一事件估计）**：

1. 每个控制周期，从录音器按低差异序列发射 `N` 条射线，最多 `B` 次反射（v1 建议 1–3 次，按质量档位）。
2. 射线命中声学表面后，按 `absorption`/`transmission`/`scattering` 采样反射（镜面 vs 漫反射）或透射分支，并按频段衰减能量。
3. 在每个命中点，向每个活动 3D emitter 做一次可见性/透射 NEE；若路径成立，按反射率、立体角/距离、方向性累计成一条早期反射声路。该声路的到达方向取录音器→首个反射面方向，延时取总路径长度。
4. 声路数与每帧能量有限预算；每条 emitter 保留固定上限的早期抽头（例如 8–16），按延时/能量聚类，超出部分折入尾音。
5. 剩余能量用射线的统计参数生成**混响尾音**：三频段衰减率/能量由路径命中统计估算，映射到 OpenAL EFX reverb 的参数并通过辅助发送混入；卷积 IR 作为后续增强，不阻塞 v1。
6. 射线命中只使用带 `AcousticProp` 的物体；没有该组件的物体视为空气，不阻断声音。

特性：

- 早期反射和直达声都是同一声源的时间/频率不同抽头；延时、三频段增益、方向共同决定空间感和可懂度。
- 射线使用低差异序列并在多个控制周期内累积，降低随机噪声；移动/遮挡切换时新旧响应交叉淡化。
- 所有追踪在 CPU worker 上执行，结果以双缓冲的 `AcousticResponse` 发布；音频服务线程只读取平滑后的响应并更新 OpenAL。
- 频率上限与射线判定：每个声路只保留三频段增益；三频段滤波由 2 个 crossover + 增益实现，不以完整逐频点卷积做实时早期反射。
- **OpenAL 映射**：直达路径写入 3D 主源的 direct filter/增益；早期反射抽头编译为额外的延时 OpenAL source（共享解码缓冲，带独立延时/方向/增益）；尾音参数写入 EFX reverb 辅助发送。受 EFX 单 direct filter 与有限辅助发送限制，v1 对抽头做滤波/增益近似，逐抽头三频段 DSP 留待后续。
- 不计算衍射；墙角和门缝的绕射留待后续。

### 5.4 更新率、预算与质量档

| 档位 | 直达声 | 早期反射 | 尾音 | 射线/更新约定（默认） |
| --- | --- | --- | --- | --- |
| `off` | 仅距离/方向性，不查询 BVH | 无 | 无 | 无射线 |
| `low` | 每 emitter 一条直达线段 | 无 | 无 | 30–60 Hz |
| `medium` | 直达 + 透射 | 录音器射线 16 条，1 次反射 | EFX reverb（射线统计） | 约 20 Hz |
| `high` | 直达 + 透射 | 录音器射线 64 条，1–2 次反射 | EFX reverb（更细统计，IR 后置） | 约 20–30 Hz |

以上数字是可配置的初始预算，最终以性能测试确定。参数位于 `pipeline.json.acoustics`。

预算保护：

- 按 `maxDistance`、静音、`occlusion/reflections` 标志和活动声部优先级挑选参与追踪的 emitter；
- 反射追踪使用共享的录音器射线，成本不直接乘 emitter 数量；NEE 只对预算内的 emitter 做；
- 声学 worker 来不及时沿用上一批平滑结果并降低下一批射线数，不让 OpenAL 混音或音频服务线程阻塞/欠载；
- 场景规模过大或 CPU 不足时自动降档并在 Console/Profiler 报警。

### 5.5 多普勒与路径延迟的关系

路径长度会给出到达延时（早期反射抽头、可选直达声延时），运动会导致路径长度变化。首版多普勒由 OpenAL 根据源/监听器速度与声速计算（§6）；早期反射抽头的路径延时只用于到达时间，随控制周期更新并平滑，不另叠加第二套多普勒。若未来要精确模拟“传播延迟导致的多普勒”，应关闭 OpenAL 原生多普勒并把路径延时改为逐样本可变延迟线，二者只取其一。

## 6. 多普勒效应

### 6.1 OpenAL 多普勒

- 多普勒由 OpenAL 计算。音频服务线程每个控制周期把 3D emitter 与录音器的世界位置/速度写入 OpenAL source/listener（`AL_POSITION`/`AL_VELOCITY`）；速度由连续快照的世界变换求得并低通平滑，未来接入物理系统后可直接读取刚体线速度。
- 声速与全局开关：`AL_SPEED_OF_SOUND = pipeline.doppler.speedOfSound / metersPerUnit`；`pipeline.doppler.enabled=false` 时关闭 OpenAL 多普勒（`AL_DOPPLER_FACTOR=0`）。
- `AudioEmitterProp.doppler` 作为每源缩放：`0` 关闭该源多普勒；其余值按 `1 + (raw - 1) * doppler` 的语义缩放源速度/音高，并受 `pipeline.doppler.maxShift` 限幅，最后与 `pitch` 相乘；结果在约 20–50 ms 内平滑。
- `RecorderProp` 映射为 OpenAL listener，其速度由变换自动得到；2D 声源使用相对源且速度为零，不参与多普勒。
- OpenAL 使用的物理模型等价于（`d` 为 recorder→emitter 单位向量，`v_s`/`v_l` 为 emitter/recorder 速度）：

```text
raw = (c + dot(v_l, d)) / (c + dot(v_s, d))
```

  引擎不自行重采样多普勒，只负责设置源/监听器速度、声速与缩放参数，并在测试中验证输出音高变化。

### 6.2 首版近似

- 多普勒作用于 emitter 的 OpenAL 主源与反射抽头源的整体输出，使用同一音高系数。
- 早期反射路径已有各自的延时；v1 不按每条反射路径的不同相对速度分别计算多普勒。
- 后续如需逐路径多普勒/传播延迟多普勒，可关闭 OpenAL 原生多普勒并改用可变延时线；会引入更大的延迟线和路径拓扑切换处理。

## 7. 线程、生命周期与 Engine 集成

### 7.1 线程模型

| 线程 | 职责 |
| --- | --- |
| 逻辑线程 | `Engine::update`、物体变换/behavior、audio props 更新、发布场景/录音器/3D emitter/2D 声源快照和命令 |
| 音频服务线程（引擎） | 消费快照/命令；流式解码与 OpenAL buffer 队列；更新 OpenAL source/listener/EFX 状态；读取 `AcousticResponse` 并更新 direct filter、反射抽头 source 与尾音 EFX 发送 |
| 声学 worker | BVH 更新、直达/反射追踪、尾音参数估计；写双缓冲 `AcousticResponse` |
| OpenAL Soft 内部混音线程 | 混合 OpenAL source，执行 3D 空间化、多普勒、EFX 滤波/效果和设备输出；不访问引擎对象 |

实时约束：

- 音频服务线程、声学 worker 和 OpenAL 混音线程不访问 `BasicObject`、不持有 `sceneMutex_`、不等待场景锁；它们只处理值类型快照/命令。
- OpenAL API 调用集中在音频服务线程；逻辑线程和声学 worker 不直接操作 OpenAL source/buffer/EFX 对象。
- 每条 3D emitter / 2D 声源的命令队列是 SPSC/环形缓冲；流式解码的 buffer 队列由音频服务线程提前填充，避免 OpenAL source 欠载。
- 混音、空间化与 EFX 的实时处理由 OpenAL Soft 内部线程完成；引擎不在混音线程中解码、分配内存或等待锁。
- 场景快照按 `Engine::update` 发布；音频服务线程在两次发布之间插值位置/增益/音高并更新 OpenAL。

### 7.2 Engine 生命周期

- `Engine` 由**图像部分**（窗口/Vulkan/渲染）与**音频部分**（`AudioSystem`）组成，构造时持有项目属性的 `EngineProperties`（见[项目属性与引擎组成](project-properties.md)）；音频部分使用其中的 `audio.pipeline`/`audio.masterVolume`/`audio.muted` 作为启动配置。
- 在构造流程中，场景根/录音器准备好后初始化 `AudioSystem` 与 OpenAL 设备/上下文，并应用项目属性的初始音量/静音；析构里早于图像部分和对象树销毁音频服务线程/OpenAL 上下文。
- `Engine::update(dt)` 在行为更新后发布音频快照；`onInit` 中设置的 props 在首个音频周期生效；`onStart` 时创建/恢复 OpenAL source 并开始播放。
- `setPaused(true)` 暂停音频逻辑/输出（保持设备或静音，取决于配置）；`reloadSceneAssets()` 清理并重建音频场景/BVH/资产；`setSceneRoots()` 停止旧场景声音并重建。
- 编辑器内嵌预览使用编辑器自身的预览属性与 Audio Preview 开关；生成的游戏运行时使用工程的 `EngineProperties`，默认使用工程的 `RecorderProp`（映射为 OpenAL listener）。
- 没有音频设备或 OpenAL 初始化失败：优先使用 OpenAL Soft 的 null 输出设备，否则禁用音频服务；引擎/编辑器继续运行并输出一次告警，所有音频 API 成为安全的空操作。

## 8. 资产与项目结构

新增运行期资产根：

```text
Assets/
└─ Audio/
   ├─ pipeline.json              # 全局管线/质量/多普勒/声学设置
   ├─ Clips/                     # 3D 发声体与 2D 声源使用的声音文件
   └─ IR/                        # 可选卷积混响脉冲响应（后置扩展）
```

- 3D emitter 与 2D 声源的 `clip` 都相对 `Assets/Audio/`。
- 支持的音频文件由解码层决定（OpenAL 只接收 PCM）；初始目标是 WAV、FLAC、OGG Vorbis，MP3/Opus 可按需启用。解码失败只影响该源并记录警告。
- 包导出/游戏打包已递归复制 `Assets/**`，因此音频资产自动随包；不需要把 Objects 一并带入运行包。
- pipeline 是运行期资产，不经过代码生成；编辑器读取同一文件做校验、Inspector 提示与管线编辑。

依赖：

- **OpenAL Soft**：OpenAL 1.1 + EFX 后端实现，提供设备/上下文、混音、3D 空间化、距离衰减、方向性、多普勒、EFX 滤波/效果/辅助发送，以及可选的 HRTF（`ALC_SOFT_HRTF`）。需要作为 LibraryLoader 包或随 SDK 分发的动态库引入；Windows 上通常为 `OpenAL32.dll`，编辑器与运行包必须携带同一份运行时。
- `miniaudio`（LibraryLoader 已有包）：只使用解码能力把音频文件解码为 PCM（不创建输出设备、不做混音）；在引擎内一个 `.cpp` 定义 `MINIAUDIO_IMPLEMENTATION`。也可替换为其它解码库，不影响 OpenAL 后端。
- 引擎不再自研设备回调混音器、3D 空间化、多普勒和 EFX 效果；保留声学射线追踪、总线图到 OpenAL EFX 的编译、PCM 流式缓冲与声源调度。
- 不改变渲染光追依赖。

## 9. 代码生成、编辑器与 SDK

### 9.1 数据与代码生成

- `Objects/<id>.json` 支持 `props.audioEmitter`、`props.audioSource2D`、`props.acoustic`、`props.recorder`。
- 生成类按现有方式继承对应的 prop 类型；生成的初始化只写作者字段，不写运行态只读字段（同 `AnimatorProp` 的约定）。
- 生成器从 `data.json.engine.audio` 生成 `Generated/EngineProperties.hpp` 的音频字段；`main.cpp` 通过 `EngineProperties` 把它们传给 `Engine`，音频部分在 `setAssetRoot` 后按 `audio.pipeline` 解析管线。
- `Assets/Audio/pipeline.json` 与音频文件是运行期资产，不生成 C++；引擎在 `setAssetRoot` 后解析。
- 生成器的默认值与 C++ 默认值一致；未知字段校验报错，可选字段缺省使用默认。
- 脚本通过 `dynamic_cast<AudioEmitterProp*>(owner())`、`dynamic_cast<AudioSource2DProp*>(owner())` 等方式访问；全局混音通过 `engine().audio()`。

### 9.2 编辑器

- Inspector 新增四类组件块，字段按 §3 渲染：
  - `AudioEmitter`：文件、播放、体积、音高、空间化、bus、衰减、方向性、Doppler、遮挡/反射开关；
  - `AudioSource2D`：文件、播放、体积、音高、声像、bus（无空间化/衰减/Doppler/声学字段）；
  - `Acoustic`：材质预设、三频段 absorption/transmission、scattering、geometry；
  - `Recorder`：作为 3D 物体的录音器/声学接收点标记。
- 对象右键预设新增 **Audio Emitter** 与 **2D Audio Source**：前者用于 3D 物体（如需遮挡再手动加 `acoustic`）；后者在 2D 根下创建一个带 `audioSource2D` 的 2D 物体（无需渲染属性即可发声，需要可见界面时可再加 `rect`/`canvas`）。
- Files 面板可把音频 clip 拖到 3D emitter 或 2D 声源的 Clip，把管线 JSON 拖到项目字段。
- 新增 **Audio** 面板（或复用可停靠面板）编辑 `pipeline.json` 的 bus/发送/效果链（限制在 OpenAL EFX 可表达的范围内），并显示 bus 电平与活动声部；首版不做任意节点图连线。
- 编辑器 **Audio Preview** 开关：默认静音，开启后输出声音；Scene 预览使用编辑器相机作临时录音器，Game 预览和运行时使用工程的 `recorder`。只有当前获得焦点的预览视图驱动声音，只有一个录音器。
- 2D 声源不依赖 `recorder`，在 Game 预览与 Start 运行中始终按 `bus` 进入混音图并输出；编辑器 Scene 预览中也同样参与混音。
- Scene 的声学调试层（可选开关）：绘制录音器射线、直达路径、反射点、遮挡状态、每 emitter 延时/多普勒；不参与运行时渲染。

### 9.3 校验

Build 前至少校验：

- clip 文件存在、格式可解码；
- `audioEmitter` 只能挂在 3D 物体，`audioSource2D` 只能挂在 2D 物体；世界不匹配报错；
- `audioEmitter` / `audioSource2D` 的 `bus` 在管线中存在；管线 bus 无重名、无环、parent/send 目标存在、效果类型/参数合法，且能编译到 OpenAL EFX（效果/滤波器受 OpenAL Soft 支持，发送数不超过设备的 `AL_MAX_AUXILIARY_SENDS`，效果槽数量不超限）；
- 一个场景最多一个活动录音器（否则警告并给确定性回退）；3D emitter 无录音器给出警告；
- 2D 声源不需要 `recorder`，也不参与 `acoustic`/Doppler/声学 BVH；
- `acoustic` 的数组长度/值域合法，`absorption+transmission ≤ 1`；acoustic geometry 可解析；
- 蒙皮/无几何物体的声学代理降级给警告（如果使用）。

### 9.4 SDK 与运行时

- 新 prop 头文件、`EngineProperties` 与 `AudioControl` 接口进入引擎公共头；仍需按项目结构 §5.1 的 `ENGINEG_API` 导出方案导出对应类和自由函数。
- 生成工程不需要额外链接库（miniaudio 解码已编译进 `engineg.dll`）；**OpenAL Soft 运行时动态库**随 SDK 与运行包分发（编辑器与生成工程共用同一份），按现有 runtime DLL 规则打包；链接导入库或运行时加载由实现阶段确定。
- `Engine` 构造/析构仍由生成 `main.cpp` 驱动；`main.cpp` 传入由 `data.json.engine` 生成的 `EngineProperties`，音频部分据此初始化；无需额外生成参数。

## 10. 性能、质量与测试

### 10.1 质量档与预算

- 质量档与射线预算见 §5.4；`off` 只做非射线声学设置，`low` 保证弱 CPU 可用，`medium` 为默认，`high` 用于展示/高端机器。
- 默认 `maxVoices` 约 64；声道以立体声为主，活动声部超过预算时按有效响度/距离/优先级虚拟化。
- 声学 worker 线程数可由配置决定（v1 1–2 线程）；静态 BVH 复用，动态物体 dirty 更新。
- 性能指标：OpenAL Soft 混音/源开销、流式 buffer 欠载次数、声学追踪每批耗时、活动声部/射线数、EFX 槽位与辅助发送使用量；Editor Profiler/Console 可显示。

### 10.2 测试

- **离线混音测试**（OpenAL Soft loopback/null 输出）：用固定 PCM 注入 3D emitter 与 2D 声源，渲染到内存 PCM，验证空间化、总线增益/发送/EFX 滤波与效果、淡化和 2D/3D 路由；不依赖声卡。
- **2D 声源**：验证 `audioSource2D` 的 `clip` 播放/循环/seek/暂停、OpenAL 相对源的 volume/pitch/pan、bus/EFX 路由、声部上限与命令队列；确认无录音器时仍能输出、不进入声学 BVH/多普勒、不增加声学 worker 负载。
- **多普勒**：给定 3D 源/录音器速度与方向，通过 OpenAL 输出音高变化验证方向、缩放、限幅与平滑；验证停止、关闭多普勒和 2D 声源情况不产生多普勒变化。
- **声学追踪**：用一个盒子/两面墙的已知几何，验证直达遮挡、玻璃透射、延迟与路径长度一致、反射次数；检查遮挡切换不会爆音。
- **声学物性**：校验 absorption/transmission 和反射率计算、三频段滤波输出。
- **线程/生命周期**：`setSceneRoots`、`reloadSceneAssets`、Start/Stop、无音频设备、系统销毁顺序。
- **OpenAL 后端集成**：OpenAL Soft 设备/上下文创建、null 设备回退、EFX 槽位/辅助发送上限、流式 buffer 欠载与恢复、动态库缺失时的安全降级。
- **编辑器**：3D emitter、2D 声源（含 2D Audio Source 预设）、`acoustic`、`recorder` 的 props 序列化/生成/校验往返；`pipeline.json` 编译到 OpenAL EFX 的合法性校验；音频资源路径在工程导出/打包中保留。

### 10.3 验收场景

1. 在房间中放置声源和录音器，打开/关闭一扇玻璃门，直达声与早期反射随门的状态变化。
2. 声源以快速速度经过录音器，音高连续变化，不发生爆音。
3. 在 2D 布局中放置 2D 声源并指定 `UI`/`SFX` bus，调节 bus 效果或 send 后输出随之变化；工程没有 `recorder` 时 2D 声源仍能正常发声。
4. 将 3D emitter 与 2D 声源指定到不同 bus，调节 bus/效果后输出变化；销毁/换根后旧声音停止。
5. 无音频设备/无 GPU 光追时仍能启动；声学追踪可单独关闭。

## 11. 实施阶段

| 阶段 | 内容 | 验收 |
| --- | --- | --- |
| A0 基础 | OpenAL Soft 接入与 null/loopback、PCM 解码层、`pipeline.json` → OpenAL EFX 映射、3D emitter、2D 声源（`audioSource2D`）、录音器、clip 播放、基本 bus/EFX | 无设备也能运行；3D emitter 与 2D 声源都能定位到 bus 并混音输出 |
| A1 声学直达 | `AcousticProp`、CPU BVH、直达遮挡/透射、映射到 OpenAL 3D 源的 direct filter/增益、质量档 | 墙后声音变闷；关/开 door 生效 |
| A2 多普勒与空间化 | 3D 声源/录音器速度、OpenAL 多普勒、可选 HRTF、录音器 UI 参数、编辑器预览录音器 | 运动中音高连续变化；2D 声源不受影响 |
| A3 反射/尾音 | 录音器射线 NEE、早期反射抽头 source、EFX reverb 尾音、交叉淡化、调试显示 | 早期反射延时与路径一致；默认质量档可实时 |
| A4 编辑器/管线 | Audio 面板、Inspector（含 2D Audio Source 预设）、OpenAL EFX 管线校验、SDK 头文件/导出、OpenAL Soft 运行时打包、资源拖放 | 工程从 Objects 到运行包完整可用 |
| A5 扩展 | Opus、卷积 IR、更完整的 HRTF 配置、GPU 声学追踪、OpenAL 之外的自定义 DSP 链 | 按需求另行排期，不阻塞 A0–A4 |

## 12. 风险与未决问题

1. **OpenAL Soft 依赖与分发**：需要新增 OpenAL Soft 包，并把运行时动态库（如 `OpenAL32.dll`）随 SDK 与游戏包分发；需确认版本、许可证说明、跨平台构建/动态加载方式。
2. **EFX 管线映射边界**：OpenAL EFX 的辅助发送槽数量、效果类型和单 direct filter 限制会影响 `pipeline.json` 的能力；v1 是否接受只支持可映射子集，超限/不支持的效果如何降级？
3. **单录音器**：v1 单录音器是否足够？若需要 splitscreen/多相机同时监听，需要每个录音器独立的混音视图。
4. **尾音与混响精度**：v1 用射线统计映射 EFX reverb；是否需要逐声源卷积 IR（以及是否引入卷积混响扩展）？
5. **声学几何质量**：动态蒙皮/可破坏物体 v1 用代理包围盒是否可接受？
6. **空间化与 HRTF**：OpenAL 标准立体声 3D + 可选 HRTF 是否足够，还是需要 Ambisonics/B-format？
7. **预算**：最大活动声部、每批射线数、OpenAL source/EFX 槽位和控制率需要根据目标机器实测后冻结。
