# EngineG 音频系统设计

> 语言：简体中文 · [English (United States)](../../../en-US/design/details/audio.md)
> 状态：已实现（2026-12-26 更新；后端为 OpenAL Soft，2D 音频节点图由引擎侧混音）
> 相关文档：[音视频导出设计](audio-video-export.md) · [项目属性与引擎组成](project-properties.md)

## 概述

音频系统分两条路径：

- **3D 声源**：`audioEmitter` 由 OpenAL Soft 做 3D 空间化、距离衰减、方向性、多普勒和声学处理；不进入音频节点图。
- **2D 声源与节点图**：`audioSource2D`、录音器和处理节点组成项目音频节点图，由引擎侧混音器按连线混音，最终以 32-bit float 立体声 PCM 交给 OpenAL 播放。

场景的 3D 声学还使用 CPU 声学射线追踪计算遮挡、透射、早期反射和混响尾音。Scene 预览和静态 Game 预览不播放音频；只有运行游戏测试时输出声音。

## 1. 目标与边界

目标：

- 3D 物体可通过 `audioEmitter` 发声，具备距离衰减、方向性、遮挡、反射和多普勒。
- 2D 物体可通过 `audioSource2D` 发声，不经过声学、多普勒或 3D 空间化；其声音通过音频节点图路由。
- 录音器（`recorder`）是场景的声学接收点，并在音频节点图中表现为单点录音节点。
- 音频节点图支持显式分支（Copy）、显式混合（Mix）和固定输入（Empty audio），并可在编辑器中编辑、校验和生成代码。
- 没有音频设备或声学追踪不可用时，引擎继续运行并明确降级。

v1 不包含：

- 波动声学、边缘衍射、完整房间模态。
- 多个独立录音器或分屏混音（仅使用一个有效录音器）。
- 带反馈的音频节点图。
- 强制 HRTF 或 Ambisonics；设备支持时可选 HRTF。
- 对动态蒙皮网格逐三角形做精确声学追踪。

## 2. 总体架构

```mermaid
flowchart TB
    logic["逻辑线程：更新、快照、播放控制"]
    acoustic["AcousticWorker<br/>CPU BVH 声学追踪"]
    service["音频服务线程"]
    graph["2D 音频节点图混音器<br/>32-bit float"]
    openal2d["OpenAL 2D 播放声源"]
    openal3d["OpenAL 3D 声源 / 声学效果"]
    device["音频设备"]

    logic -->|"场景快照 + 命令"| service
    logic --> acoustic
    acoustic -->|"AcousticResponse"| service
    service --> graph
    graph -->|"最终立体声 PCM"| openal2d
    service -->|"3D PCM / 空间参数"| openal3d
    openal2d --> device
    openal3d --> device
```

职责划分：

<<<<<<< HEAD
- **OpenAL Soft**：设备与上下文、最终输出混音、3D 空间化、距离衰减、方向性、多普勒、HRTF（可选）以及 3D/声学路径的滤波与效果。
- **引擎**：解码、音频节点图、2D 声源的逐路径混音、播放控制与命令队列、声学射线追踪、快照与线程边界。
- **解码**：使用 `miniaudio` 把音频文件解码为 48 kHz、双声道、32-bit float PCM。
- **格式**：解码、节点图、OpenAL 输入缓冲区使用 32-bit float；滤波和效果内部使用双精度中间量。OpenAL 负责设备采样率和最终输出格式。
- **2D/3D 隔离**：3D 发声体不进入音频节点图；2D 声源不经过录音器、声学 BVH、多普勒和 3D 空间化。
=======
- **OpenAL 后端**：引入 **OpenAL Soft**（OpenAL 1.1 + EFX）作为统一音频后端，由它负责设备与上下文、声源混音、3D 空间化、距离衰减、方向性、多普勒、HRTF（可选）以及 EFX 滤波、效果和辅助发送；引擎不再自行实现设备回调混音器和 3D 空间化。
- **解码层**：OpenAL 不解码容器格式；引擎侧解码器（可复用 LibraryLoader 中的 `miniaudio`，只用其解码能力，不用其设备与混音功能）把 WAV、FLAC、OGG 等格式解码为 PCM，再写入 OpenAL 缓冲区队列；流式播放通过多个缓冲区排队实现。
- 内部解码统一为 48 kHz 32-bit float PCM；引擎侧节点图混音在 32-bit float PCM 上运行，滤波/效果内部使用双精度中间量，OpenAL 播放 32-bit float 缓冲区；设备采样率、声道布局和输出格式由 OpenAL 负责。
- **引擎职责**：声源与声学语义、PCM 解码和缓冲区队列、逻辑总线图到 OpenAL EFX 的编译、声学射线追踪，以及把射线结果映射到 OpenAL 直接滤波器、辅助声源和 EFX 发送。
- **线程边界**：OpenAL Soft 拥有内部混音线程与设备线程；引擎的音频服务线程负责消费快照和命令、进行流式解码以及更新 OpenAL 状态。逻辑线程和声学工作线程不直接操作 OpenAL 的声源、缓冲区与效果；OpenAL 混音线程不访问场景物体，也不等待 `sceneMutex_`。
- v1 仅使用一个录音器。2D 声源直接进入混音图的总线，不经过录音器、声学和多普勒路径。
>>>>>>> 9449ab5ff60fc86edcd44f1e7d1a5603fcede5f4

## 3. 物体组件与数据模型

音频属性组件与物体能力的组合方式保持一致：

| `props` 键 | C++ 类型 | 3D/2D | 作用 |
| --- | --- | --- | --- |
| `audioEmitter` | `AudioEmitterProp` | 3D | 3D 发声体 |
| `audioSource2D` | `AudioSource2DProp` | 2D | 2D 声源，进入音频节点图 |
| `acoustic` | `AcousticProp` | 3D | 物体声学材质与几何 |
| `recorder` | `RecorderProp` | 3D | 场景声学接收点、单点录音节点 |

组合规则：

- `audioEmitter` 只能挂在 3D 物体上，`audioSource2D` 只能挂在 2D 物体上。
- 一个物体最多有一个 `audioEmitter`、一个 `audioSource2D`、一个 `acoustic` 和一个 `recorder`。
- 只有带 `audioEmitter` 或 `audioSource2D` 的物体才作为声源；`audioSource2D` 不经过 3D 声学路径。
- 带 `recorder` 的物体作为 3D 声学接收点。v1 只有一个有效录音器；没有录音器时 3D 声音静音并给出警告，2D 声音不受影响。
- 旧的 `bus` 字段（若存在于旧工程）会被兼容读取但忽略；当前混音结构完全由 `audioTools` / `audioLinks` 决定。

### 3.1 3D 发声体 `AudioEmitterProp`

| 字段 | 类型 | 默认 | 说明 |
| --- | --- | --- | --- |
| `clip` | string | `""` | 相对 `Assets/Audio/` 的音频片段路径 |
| `autoplay` | bool | `true` | 初始化后自动播放 |
| `loop` | bool | `true` | 循环播放 |
| `volume` | float | `1.0` | 声源增益 |
| `pitch` | float | `1.0` | 基础音高 |
| `attenuationModel` | `"inverse"` / `"linear"` / `"exponential"` | `"inverse"` | 距离衰减模型 |
| `minDistance` | float | `1.0` | 衰减起始距离 |
| `maxDistance` | float | `100.0` | 最大可听距离 |
| `rolloff` | float | `1.0` | 衰减强度 |
| `innerAngle` | float（度） | `360` | 方向性内锥 |
| `outerAngle` | float（度） | `360` | 方向性外锥 |
| `outerGain` | float [0,1] | `1.0` | 外锥增益 |
| `doppler` | float [0,2] | `1.0` | 多普勒缩放 |
| `occlusion` | bool | `true` | 启用直达声遮挡/透射 |
| `reflections` | bool | `true` | 启用早期反射/尾音 |

- 发射轴为物体本地 **-Z**；位置、方向和速度来自物体世界变换。
- 运行态只读：`playing()`、`paused()`、`time()`、`duration()`、`finished()`。
- 控制：`play()`、`pause()`、`stop()`、`seek(seconds)`、`setClip(path)`；命令在下一个音频块生效。

### 3.2 2D 声源 `AudioSource2DProp`

| 字段 | 类型 | 默认 | 说明 |
| --- | --- | --- | --- |
| `clip` | string | `""` | 相对 `Assets/Audio/` 的音频片段路径 |
| `autoplay` | bool | `true` | 初始化后自动播放 |
| `loop` | bool | `true` | 循环播放 |
| `volume` | float | `1.0` | 声源增益 |
| `pitch` | float | `1.0` | 基础音高 |
| `pan` | float [-1,1] | `0.0` | 立体声声像 |

- 播放控制接口与 3D 发声体一致。
- 声源始终解码成双声道 float PCM；节点图提供 `outL`、`outR` 两个单声道输出，单声道片段也会得到两个相同的输出。
- `pan` 在进入节点图之前作用于解码后的左右声道；`volume`、`pitch` 在播放路径上生效。
- 2D 声源不经过录音器、声学 BVH、多普勒或 3D 空间化。

### 3.3 物体声学性质 `AcousticProp`

`AcousticProp` 使物体进入声学 BVH；没有该组件的物体对声音透明。

| 字段 | 类型 | 默认 | 说明 |
| --- | --- | --- | --- |
| `enabled` | bool | `true` | 关闭后不参与追踪 |
| `geometry` | `"auto"` / `"mesh"` / `"box"` | `"auto"` | `auto` 优先网格，无网格则盒体 |
| `absorption` | float[3] [0,1] | `[0.15, 0.15, 0.15]` | 低/中/高频吸收 |
| `transmission` | float[3] [0,1] | `[0.0, 0.0, 0.0]` | 透射保留能量 |
| `scattering` | float [0,1] | `0.2` | 镜面到漫反射的反射比例 |

- 频段：低 < 500 Hz，中 500–2000 Hz，高 > 2000 Hz。
- 每频段反射能量为 `1 - absorption - transmission`；`absorption[i] + transmission[i] > 1` 校验报错。
- `transmission` 全为 0 表示不透声；直达声多次穿过时逐次相乘。
- 声学属性按物体整体计算；v1 不按子网格或材质拆分。蒙皮/动态物体使用包围盒或代理。

### 3.4 录音器 `RecorderProp`

`RecorderProp` 没有作者字段。它在场景中把物体标记为 3D 声学接收点，并在音频节点图中提供一个单点录音节点：

- 位置、朝向和速度来自物体世界变换。
- 节点图中 Recorder 是一个单声道节点：一个输入 `in`、一个输出 `out`，输出为单点录音/监听结果。
- v1 仅使用一个有效录音器；多个录音器时编辑器警告，运行时取遍历到的第一个。
- 没有录音器时 3D 声音静音；2D 声源不受影响。

## 4. 音频节点图

### 4.1 节点与端口

图数据保存在 `Objects/engine.json` 的 `audioTools` 和 `audioLinks`。节点由物体组件和工具列表派生：

| 节点 | 输入端口 | 输出端口 | 说明 |
| --- | --- | --- | --- |
| 2D 声源（`audioSource2D`） | 无 | `outL`、`outR` | 两个单声道输出；单声道片段同样双输出 |
| 录音器（`recorder`） | `in` | `out` | 单点录音/监听节点 |
| Copy | `in` | `out1`、`out2` | 显式分支 |
| Mix | `in1`、`in2` | `out` | 显式汇合 |
| 效果节点 | `in` | `out` | 单声道效果 |
| Empty audio（工具类型 `empty`） | 无 | `out` | 静音源，用于补齐空输入 |
| Left（`-1`）、Right（`-2`） | `in` | 无 | 固定的左右声道输出 |

处理节点（Copy、Mix、效果）都是**单声道端口**。立体声需要两条独立处理链：

```text
Source2D.outL → EQ → Left
Source2D.outR → EQ → Right
```

### 4.2 连接规则

- 每个输出端口最多连接一条连线；需要分支时必须经过 Copy。
- 每个输入端口最多连接一条连线，**不允许一个输入接多条线**。
- 只要音频图中有内容（声源、录音器、工具或连线），下列输入必须连接：
  - Recorder 的 `in`；
  - Copy、Mix 和效果节点的所有输入端口；
  - Left 和 Right 的 `in`。
- Mix 的两个输入都必须连接；其两个输入端口是显式混合点，不由同一个输入端口接收多条线。
- `Empty audio` 不是固定节点，而是通过右键菜单 **Add Fixed Input → Empty audio** 按需添加到 `audioTools` 的普通工具节点；它可以添加多个、可以删除。代码生成时它成为 `AudioGraphNodeKind::Silence`，没有音频输入。
- Source2D 的两个输出端口都不强制连接；只接一个时另一个声道不出声。
- 旧工程中 Source2D 的 `out` 端口已不存在，必须改接 `outL` / `outR`。编辑器会把端口无效的旧连线显示为红色，允许选中后删除再重连。

### 4.3 路径与混音

- 从 Source2D 的 `outL`、`outR` 分别建立路径，并记录该路径读取的源声道。
- 路径按连线顺序经过 Copy、Mix、效果节点和录音器节点；Copy 复制路径，Mix 是显式汇合点。
- 处理节点按单声道处理；效果链由引擎侧混音器执行，不依赖 OpenAL EFX。
- 最终路径分别汇总到 Left/Right 输出；结果以 32-bit float 立体声 PCM 排队给 OpenAL 播放声源。
- 3D 发声体不在节点图中，其 PCM/空间参数由 OpenAL 3D 路径处理；两条路径在 OpenAL 输出阶段汇合。

### 4.4 处理节点与 EQ 曲线

- 节点类型包括 Copy、Mix、Equalizer、Echo、Reverb、Chorus、Flanger、Compressor、Distortion、Filter（低通/高通/带通）、Ring Modulator、Autowah 等；每种效果的参数由编辑器校验并写入 `audioTools[].params`。
- Equalizer 使用 Audacity 风格曲线编辑器：20 Hz–20 kHz 对数频率轴、±18 dB 纵轴；控制点保存在 `audioTools[].curve`。
- 曲线以 32-bit float 音频路径上的引擎侧滤波器实现；单控制点曲线在代码生成时折叠为整体增益。
- 重置 EQ 会清空控制点并恢复 0 dB；至少两个控制点表示一条曲线。

### 4.5 编辑器中的操作

- **Audio** 面板提供 **Node Graph** 和 **Settings** 两个标签页，以及 **Auto Layout**、**Fit** 按钮。
- 2D 播放器与录音器节点由场景对象自动生成；Left/Right 固定存在。
- 右键空白处：
  - **Add effect**：Copy、Mix 和效果节点；
  - **Add Fixed Input**：Empty audio；
  - 以及自动布局、适应窗口等操作。
- 右键连线可断开；选中节点/连线后可在属性条编辑或删除。
- 节点图改动随项目保存到 `engine.json`，无需单独的加载/保存并应用操作。
- 当前运行的节点图不满足输入连接规则时，校验面板给出明确错误；旧端口连线以红色显示。

## 5. 全局音频设置

全局音频设置与音频节点图一起保存在 `Objects/engine.json` 的 `audioPipeline` 中；不再使用 `Assets/Audio/pipeline.json`。`data.json.engine.audio` 只保留 `masterVolume` 和 `muted`。

```json
"audioPipeline": {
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
  }
}
```

- 生成器输出 `EngineState::audioPipeline()`；生成的 `main.cpp` 与编辑器运行时配置调用 `engine.setAudioPipeline(...)`。
- 渲染/音频设备与 OpenAL 初始化失败时，先尝试 null 输出设备；仍失败则禁用音频并发出警告，不阻止引擎和编辑器运行。
- 运行期控制通过 `engine().audio()`（`AudioControl`）：`available()`、`masterVolume()`、`muted()`、`setMasterVolume(v)`、`setMuted(bool)`、`setAcousticsQuality(name)`。不存在总线增益 API。
- Scene 预览和静态 Game 预览保持静音；Audio 面板会显示当前活跃声部和音频服务状态。

## 6. 3D 发声、录音器与声学

- **3D 路径**：`audioEmitter` 的 PCM 进入 OpenAL 3D 声源；空间化、衰减、方向性和多普勒由 OpenAL 完成。
- **声学直达**：引擎用 CPU BVH 对 3D 声源到录音器的路径做遮挡/透射采样，结果驱动 3D 声源的滤波与增益。
- **早期反射与尾音**：从录音器发射声线并用 NEE 估算反射路径；早期反射生成延时抽头声源，剩余能量形成混响尾音。
- **录音器**：`RecorderProp` 是场景的声学监听点；节点图中的 Recorder 节点是单点录音节点。
- **没有录音器**：3D 声音静音并警告；2D 节点图仍可正常输出。

声学详细参数位于 `audioPipeline.acoustics`；质量档包括 `off`、`low`、`medium`、`high`。v1 只有单录音器。

## 7. 线程、生命周期与预览

- 逻辑线程更新场景、组件和播放请求，发布快照与命令。
- 音频服务线程消费快照/命令、解码、执行 2D 节点图混音、维护 OpenAL 队列，并在需要时更新 3D/声学状态。
- 声学工作线程在独立线程上基于快照做射线追踪，结果通过双缓冲传给音频服务线程。
- 逻辑线程不直接调用 OpenAL；音频线程不访问场景物体树。
- 音频设备关闭时所有音频 API 安全降级。
- Scene 预览和静态 Game 预览不播放音频；运行游戏测试时才启动/取消静音的音频输出。
- 修改 Audio 面板中的图或设置后，下一次运行游戏测试或重新生成代码时生效；项目保存时写入 `engine.json`。

## 8. 资产与项目结构

```text
Assets/
└─ Audio/
   ├─ Clips/    # 音频片段
   └─ IR/       # 预留的脉冲响应
```

- `clip` 相对于 `Assets/Audio/` 解析；兼容旧工程时也接受相对 `Assets/` 的音频路径。
- 支持格式由 miniaudio 解码能力决定；常见目标为 WAV、FLAC、OGG，其它格式可按需启用。
- 音频文件是运行期资产，不生成 C++；`Assets/**` 随项目打包递归复制。
- `pipeline.json` 不再是项目资产；全局设置在 `engine.json` 的 `audioPipeline` 中。
- 早期反射抽头使用已解码 PCM 创建 OpenAL 静态缓冲区；超长片段只参与尾音统计，不创建抽头。

## 9. 代码生成、校验与测试

代码生成：

- `Objects/<id>.json` 支持 `audioEmitter`、`audioSource2D`、`acoustic`、`recorder`。
- `engine.json` 的 `audioTools` / `audioLinks` 生成 `AudioGraph audioGraph()`；`audioPipeline` 生成 `AudioPipeline audioPipeline()`。
- 生成的 `main.cpp` 调用 `engine.setAudioGraph(state.audioGraph())` 和 `engine.setAudioPipeline(state.audioPipeline())`。
- Empty audio 工具生成 `AudioGraphNodeKind::Silence`；单点 Equalizer 曲线生成 `gain` 效果节点。
- 2D Source2D 的图连接使用 `outL` / `outR`；处理节点使用 `in` / `out`，Copy 使用 `out1` / `out2`，Mix 使用 `in1` / `in2`。

校验：

- 音频片段存在且可解码。
- 2D/3D 组件与物体世界的匹配；录音器数量与 3D 静音警告。
- 音频图节点 ID、端口名、类型与参数合法；每个输入/输出端口最多一条连线；图中有内容时必需输入必须连接；Mix 两个输入必须连接。
- 编辑器校验结果会显示在面板的 Validation 区域；旧 Source2D `out` 连线会提示端口不存在。

测试与构建：

<<<<<<< HEAD
- 自动化：`animation_tests`、`audio_tests`、`editor_data_tests`。
- 构建命令示例：`cmake --build build --target engineg engineg_editor audio_tests editor_data_tests -j 8`，然后 `ctest --test-dir build --output-on-failure`。
- 音频图相关测试覆盖路径编译、Source2D 双输出、Copy/Mix/Empty 节点、输入/输出端口校验与代码生成。
=======
- 检视器新增四类组件块，字段按 §3 渲染：
  - `AudioEmitter`：文件、播放、音量、音高、空间化、衰减、方向性、多普勒、遮挡/反射开关；
  - `AudioSource2D`：文件、播放、音量、音高、声像（无空间化、衰减、多普勒或声学字段）；
  - `Acoustic`：材质预设、三频段 `absorption`/`transmission`、`scattering` 与 `geometry`；
  - `Recorder`：将 3D 物体标记为录音器或声学接收点。
- 对象面板的右键菜单新增 **Audio Emitter** 与 **2D Audio Source** 预设：前者用于 3D 物体（需要遮挡时再手动添加 `acoustic`）；后者在 2D 根下创建带 `audioSource2D` 的 2D 物体（无需渲染属性即可发声，需要可见元素时可再添加 `rect` 或 `canvas`）。
- 文件面板支持把音频片段拖到 3D 发声体或 2D 声源的 Clip 字段；`Assets/Audio/` 下按相对路径保存，其他 `Assets/` 下的音频文件按相对 `Assets/` 的路径兼容保存。
- 新增 **Audio** 面板，提供与视频管线一致的节点图编辑流程：每个 2D 音频播放器对应一个节点，固定提供 `outL`、`outR` 两个单声道输出（单声道片段也同样双输出）；录音机为单点录音、保持单输出；另有音频处理节点（滤波/EFX 效果、Copy 复制节点与 Mix 混合节点）和固定的左、右声道输出节点。处理节点均为单声道端口，立体声需要两条独立处理链。每个输出端口最多连接一条连线；对已连接的输出重新连线会替换旧连线，需要同时分支时必须使用 Copy 节点（1 个输入、2 个输出）。处理节点与连线保存在 `engine.json` 的 `audioTools` / `audioLinks` 中，生成器输出 `EngineState::audioGraph()`，运行期和编辑器预览通过 `Engine::setAudioGraph()` 应用。3D 发声体不进入该图，继续使用现有的 OpenAL 3D 空间化路径。全局音频设置（采样率、声部上限、声学与多普勒）保存在 `engine.json` 的 `audioPipeline` 中。
- 场景预览与静态游戏预览不播放音频；只有运行游戏测试（“开始”）时才输出声音，并使用项目的 `recorder`；只有一个录音器。
- 游戏测试的音频由生成代码配置的节点图与全局设置驱动；音频服务运行在独立线程，与逻辑和视频解耦。
- 2D 声源不依赖 `recorder`，在由“开始”启动的运行中按音频节点图的路由输出；未连接到声道的 2D 声源静音。Scene 预览和静态 Game 预览不播放音频，只有运行游戏测试时输出声音。
- 场景的声学调试层（可选开关）绘制录音器射线、直达路径、反射点、遮挡状态以及每个发声体的延时与多普勒；不参与运行时渲染。
>>>>>>> 9449ab5ff60fc86edcd44f1e7d1a5603fcede5f4

## 10. 后续规划：AudioManager 写入队列

以下接口尚未实现，仅作为后续统一音频写入调度的规划：

- `AudioManager` 维护一个固定总长、可随机访问的 32-bit float 音频点队列。
- 各模块通过 `queryWrite(AudioHook*)` 请求写入内容。
- 每次音频更新从队首取出若干点送入混音链，并推进写入列表。
- `AudioHook` 提供 `updateWrite(std::size_t current_pos, Queue::iterator current_write_head)`，返回写入点数；返回 0 表示本次写入完成。
- `AudioManager` 维护正在进行写入的 Hook 列表及当前写入位置。

具体写入窗口、多 Hook 顺序、线程同步和 Hook 生命周期在实现该模块时再定稿。

## 11. 已知限制

<<<<<<< HEAD
- 节点图只能无环；需要反馈的 DSP 需要后续扩展。
- 3D 声学与 2D 节点图使用两条独立路径，2D 图不参与声学追踪。
- 2D 图的所有处理节点为单声道；立体声处理需要两条处理链。
- 旧工程的 Source2D `out` 连线需要手动迁移到 `outL` / `outR`；旧 `bus` 字段被忽略。
=======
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
- **编辑器**：3D 发声体、2D 声源（含 2D Audio Source 预设）、`acoustic`、`recorder` 的属性组件序列化/生成/校验往返；`engine.json` 中 `audioPipeline` 与音频节点图的合法性校验；音频资源路径在项目导出/打包中保留。

#### 10.3 验收场景

1. 在房间中放置声源和录音器，打开或关闭一扇玻璃门，直达声与早期反射随门的状态变化。
2. 声源高速掠过录音器，音高连续变化，不产生爆音。
3. 在 2D 布局中放置 2D 声源并指定 `UI`/`SFX` 总线，调节总线效果或发送后，输出随之变化；项目没有 `recorder` 时，2D 声源仍能正常发声。
4. 将 3D 发声体与 2D 声源指定到不同总线，调节总线与效果后输出变化；销毁或更换根后旧声音停止。
5. 没有音频设备或 GPU 光追时仍能启动；声学追踪可单独关闭。

### 11. 实施阶段

| 阶段 | 内容 | 验收 |
| --- | --- | --- |
| A0 基础 | OpenAL Soft 接入与 null/loopback、PCM 解码层、音频管线设置与效果映射、3D 发声体、2D 声源（`audioSource2D`）、录音器、音频片段播放、基本总线/EFX | 无设备也能运行；3D 发声体与 2D 声源都能定位到总线并混音输出 |
| A1 声学直达 | `AcousticProp`、CPU BVH、直达声遮挡/透射、映射到 OpenAL 3D 声源的直接滤波器与增益、质量档 | 墙后声音变闷；关闭或打开门后效果生效 |
| A2 多普勒与空间化 | 3D 发声体与录音器速度、OpenAL 多普勒、可选 HRTF、录音器 UI 参数、编辑器预览录音器 | 运动中音高连续变化；2D 声源不受影响 |
| A3 反射/尾音 | 录音器射线 NEE、早期反射抽头声源、EFX reverb 尾音、交叉淡化、调试显示 | 早期反射延时与路径一致；默认质量档可实时运行 |
| A4 编辑器/管线 | Audio 面板、检视器（含 2D Audio Source 预设）、OpenAL EFX 管线校验、SDK 头文件与导出、OpenAL Soft 运行时打包、资源拖放 | 项目从 Objects 到运行包全程可用 |
| A5 扩展 | Opus、卷积 IR、更完整的 HRTF 配置、GPU 声学追踪、OpenAL 之外的自定义 DSP 链 | 按需求另行排期，不阻塞 A0–A4 |

### 12. 风险与待确认问题

1. **OpenAL Soft 依赖与分发**：需要新增 OpenAL Soft 包，并把运行时动态库（如 `OpenAL32.dll`）随 SDK 与游戏包分发；需确认版本、许可证说明以及跨平台构建与动态加载方式。
2. **EFX 管线映射边界**：OpenAL EFX 的辅助发送槽数量、效果类型和单个直接滤波器限制会影响音频管线的表达能力；v1 是否接受只支持可映射子集？超限或不支持的效果如何降级？
3. **单录音器**：v1 的单录音器是否足够？若需要分屏或多相机同时监听，则需要每个录音器独立的混音视图。
4. **尾音与混响精度**：v1 用射线统计映射 EFX reverb；是否需要逐声源卷积 IR（以及是否引入卷积混响扩展）？
5. **声学几何质量**：动态蒙皮物体或可破坏物体在 v1 使用代理包围盒是否可接受？
6. **空间化与 HRTF**：OpenAL 标准立体声 3D 加可选 HRTF 是否足够，还是需要 Ambisonics/B-format？
7. **预算**：最大活动声部、每批射线数、OpenAL 声源与 EFX 槽位以及控制率，需要根据目标机器实测后冻结。

## 实现说明

- 运行时代码位于 `src/engine/audio/`（`AudioPipeline`、`AudioSystem`、`AudioAcoustics`），属性组件位于 `src/engine/objects/properties/`。
- 经典 OpenAL EFX 滤波器没有截止频率参数；音频管线中滤波器的 `frequency` 会保留并通过校验警告提示，实际映射使用增益参数。
- 早期反射抽头最多渲染 8 个，每个抽头使用整段解码 PCM 作为静态 OpenAL 缓冲区；超过 15 秒的片段只参与混响尾音统计，不创建抽头声源。
- 可选 HRTF 由 `acoustics.hrtf` 配置，通过 `ALC_SOFT_HRTF` 请求；设备不支持时回退到标准立体声空间化。
- 多普勒通过 OpenAL Soft 的每声源 `AL_DOPPLER_FACTOR` 实现；`doppler.maxShift` 由音频服务按预计频移截断。
- `equalizer` 处理节点在节点图中显示实时 EQ 曲线；选中后可通过“编辑 EQ 曲线...”打开 Audacity 风格的曲线编辑器：20 Hz–20 kHz 对数频率轴、±18 dB 纵轴，首次打开不预置控制点，点击曲线才创建控制点；可拖动控制点、右键或 Delete 删除控制点，并提供自由绘制模式。控制点曲线保存在 `audioTools[].curve`，由引擎侧混音器按曲线（FIR）直接处理；单控制点曲线作为整体增益；重置会清空控制点并恢复 0 dB。
- 编辑器提供 Audio 面板、音频属性检视器/预设、资源拖放和管线校验；Scene 预览不播放音频，音频只在运行游戏测试时输出。Audio 面板以节点图编辑：2D 音频播放器与录音机由场景对象自动生成，2D 播放器固定提供 `outL`/`outR` 双输出，录音机为单点录音单输出；处理节点（含 Copy、Mix）为单声道端口，可右键添加，固定的 Empty audio 输入和左/右声道输出节点始终存在。只要音频图中有内容，所有输入端口（包括 Recorder 和 Left/Right 输出）都必须有且只有一条连接；Copy 只负责分支（1 入 2 出），需要合并多路信号时必须插入 Mix 节点（2 入 1 出），空输入连接固定的 Empty audio 源。每个输出端口只能连接一次；支持平移/缩放、自动布局、右键断线与选中节点/连线的属性编辑。面板顶部与视频管线一致，提供“自动布局”“适应窗口”按钮；节点图与全局音频设置都随项目保存到 `engine.json` 并在修改后自动应用，不再提供独立的重新加载或保存并应用按钮。3D 发声体不出现在图中。运行期 2D 节点图由引擎侧混音器处理，OpenAL 只负责播放最终 PCM。预览/导出分套配置属于音视频导出设计。

## 事项

- [x] 实现 3D 发声体（`audioEmitter`）：空间化播放、距离衰减、方向性。
- [x] 实现 2D 声源（`audioSource2D`）：非空间化混音，不经过录音器、多普勒与声学路径。
- [x] 实现录音器（`recorder`）：作为场景的声学接收点与混音监听端。
- [x] 实现物体声学性质（`acoustic`）：吸收、透射与散射材质。
- [x] 实现音频管线：项目音频节点图（源节点、处理/Copy/Mix 节点、固定 Empty audio 源、左/右声道输出）与单输入/单输出端口连接规则。
- [x] 实现声学射线追踪：直达声遮挡与透射、早期反射与混响尾音。
- [x] 实现多普勒效应与 OpenAL 3D 空间化。
- [x] 实现编辑器、代码生成与 SDK 集成：属性编辑、校验、资源与运行期接入。
>>>>>>> 9449ab5ff60fc86edcd44f1e7d1a5603fcede5f4
