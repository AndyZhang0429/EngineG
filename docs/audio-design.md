# EngineG 音频系统设计

> 状态：设计草案（2026-12-19）
> 配套：[开发计划](plan.md) · [项目结构](project-structure.md) · [编辑器设计](editor-design.md) · [生成代码规范](codegen-spec.md) · [脚本设计](script-design.md)
> 范围：发声体、收音机、物体声学性质、多普勒效应、音频管线、声学射线追踪。

## 1. 目标与边界

目标：

- 场景中的 3D 物体可以通过 `audioEmitter` 发声；2D 物体也能发非空间化声音；
- 用一个听者（`audioListener`）驱动混音；3D 声音有距离衰减、方向性、遮挡、反射和多普勒；
- 支持物体级声学材质，由**声学射线追踪**计算直达声的透射/遮挡、早期反射和混响尾音；
- 全局**音频管线**（bus、效果链、send、master）可配置；
- **收音机**有电台表、调谐、失谐噪声、信号/干扰和可能的网络流；
- 与现有 `Objects/`、props 组合、代码生成、编辑器、SDK 和打包流程一致；
- 没有音频设备、没有射线追踪或 CPU 较弱时，引擎仍然可用并明确降级。

本设计中的“音频追踪”专指**声学射线追踪**（在场景几何上追踪声路），与渲染光追无关。渲染的 `VK_KHR_ray_query` BLAS/TLAS 只服务画面，音频不读取或依赖它。

首版不做：

- 波动声学、边缘衍射、完整房间模态；
- 多听者/splitscreen 独立混音（v1 单听者）；
- 任意带反馈的 DSP 节点图（v1 用带 send 的总线图）；
- 强制 HRTF/Ambisonics（v1 立体声 pan + ILD/ITD 近似）；
- 对动态蒙皮网格做精确逐三角形声学追踪（先使用代理/包围盒）。

## 2. 总体架构

```text
逻辑线程 Engine::update(dt)
  transform / behaviors / radio transport
        │  发布快照 + 命令队列
        ▼
  AudioSceneSnapshot ──► AcousticWorker（CPU BVH，射线追踪）
        │                        │ 双缓冲 AcousticResponse
        ▼                        ▼
音频线程（设备回调）: 解码 → 收音/调谐/噪声 → 多普勒 → 逐路径延时/三频段滤波/空间化
        → 发声体 bus → bus 图/效果/send → Master → 设备
        ▲
   RadioStreamWorker（解码/网络，可选）
```

实现边界：

- **设备与解码层**：建议使用 LibraryLoader 已有的 `miniaudio` 作为跨平台输出设备和基础解码器；引擎自己实现混音器、总线、效果、空间化和声学追踪。
- 不依赖 OpenAL 的 3D/Doppler/EFX。声学路径和混音必须完全可控，否则会与引擎自己的声学追踪和总线图重复。
- 内部固定使用 48 kHz、32-bit float、立体声工作缓冲区；设备采样率不同则由设备层重采样。
- 音频线程只读快照、做固定预算的实时处理；不做锁、文件 I/O、网络等待或射线追踪。
- 首版一个听者。2D 发声体直接进 bus，不经过听者/声学/多普勒。

## 3. 对象组件与数据模型

沿用现有“物体能力由 props 集合决定”的模型，新增四个 props：

| props 键 | C++ 类型 | 3D/2D | 作用 |
| --- | --- | --- | --- |
| `audioEmitter` | `AudioEmitterProp` | 3D/2D | 发声体：源、播放、空间化、衰减、总线 |
| `radio` | `RadioProp` | 3D/2D | 收音机：电台、调谐、噪声/信号 |
| `acoustic` | `AcousticProp` | 3D | 物体声学性质：吸收、透射、散射 |
| `audioListener` | `AudioListenerProp` | 3D | 听者：位置/朝向/速度 |

组合规则：

- `audioEmitter.source == "radio"` 时必须与一个 `radio` prop 位于同一物体；`radio` prop 不能独立发声。
- `audioEmitter.source == "clip"` 使用 `audioEmitter.clip`；`radio` 必须为空或不参与播放。
- 一个物体最多一个 `audioEmitter`、一个 `radio`、一个 `acoustic`、一个 `audioListener`。
- `acoustic` 不要求物体有 `audioEmitter`；墙、门、玻璃等静态物体只挂 `acoustic`。
- 只有带 `audioEmitter` 的物体才会作为源进入管线；只有带 `audioListener` 的物体（或编辑器预览听者）才作为听者。

### 3.1 发声体 `AudioEmitterProp`

发声体的字段（均为生成到物体类中的作者字段；运行态字段不写入）：

| 字段 | 类型 | 默认 | 说明 |
| --- | --- | --- | --- |
| `source` | `"clip"` / `"radio"` | `"clip"` | 音源类型 |
| `clip` | string | `""` | 相对 `Assets/Audio/` 的文件路径 |
| `autoplay` | bool | `true` | 构造后自动开始 |
| `loop` | bool | `true` | clip 循环；radio 使用电台表的循环/流语义 |
| `volume` | float | `1.0` | 源增益 |
| `pitch` | float | `1.0` | 基础音高（再乘多普勒系数） |
| `spatial` | bool | `true`（3D） | 2D 物体强制非空间化 |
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
- 2D 发声体：`spatial=false`、无听者、无多普勒、无声学追踪；音量/音高仍由管线处理。
- 运行态只读：`playing()`、`paused()`、`time()`、`duration()`、`finished()`。
- 传输控制：`play()`、`pause()`、`stop()`、`seek(seconds)`、`setClip(path)`、`setRadio(bool)`；修改由下一音频块消费。多普勒和空间化在引擎内部，不要求脚本采样。

示例（普通 clip 发声体）：

```json
"props": {
  "mesh": { "source": "...", "color": [1.0, 1.0, 1.0] },
  "shader": { "config": "mesh.json" },
  "audioEmitter": {
    "source": "clip",
    "clip": "Clips/engine_loop.ogg",
    "autoplay": true,
    "loop": true,
    "volume": 0.9,
    "spatial": true,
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

### 3.2 收音机 `RadioProp`

无线电接收与调谐是独立于扬声器空间化的另一层：

```text
RadioBank + tuner（frequency/quality/static）
  → AudioEmitter（source=radio）→ 3D 声学/多普勒 → bus
```

| 字段 | 类型 | 默认 | 说明 |
| --- | --- | --- | --- |
| `bank` | string | `"Radio/stations.json"` | 相对 `Assets/Audio/` 的电台表 |
| `band` | string | `"FM"` | 电台表中的频段名 |
| `frequency` | float | `98.3` | 当前调谐值，频段单位由 bank 定义 |
| `staticGain` | float [0,1] | `0.4` | 失谐/无台时的程序噪声增益 |
| `signal` | float [0,1] | `1.0` | 接收信号强度；脚本/后续信号源可写 |
| `interference` | float [0,1] | `0.0` | 干扰强度；脚本/后续信号源可写 |

- 作者字段与 clip/emitter 一样进入 `Objects/<id>.json`；运行态不写回。
- 必须与 `AudioEmitterProp` 同物体，且该 emitter 的 `source` 为 `"radio"`；否则编辑器校验报错。
- 电台由 frequency + band 查到；频段容差由电台表的 band 定义（`tolerance`）。命中时进入 `locked`，否则进入 `static`。
- clip/stream 的播放/暂停由发射体传输控制；radio 只需调谐/选台。流程：

```text
idle → acquiring（打开/缓冲 station）→ locked（电台音 + 少量噪声）
  └────────── 失谐/无台/缓冲不足 ─────────► static（仅噪声）
```

- 调谐切换（`tune` / `tuneStation` / `seek`）使用约 80–150 ms 交叉淡化，避免咔嗒声；电台音频缓冲不足时保持 `static`，不阻塞音频线程。
- 运行态只读：`currentStation()`、`stationName()`、`locked()`、`buffering()`、`signalStrength()`、`tuningFrequency()`。
- 控制：`tune(frequency)`、`tuneStation(id)`、`seek(direction)`。
- `RadioProp` 只负责接收/调谐；**电台信号本身不做声学射线追踪**。声学追踪处理的是收音机扬声器到听者的声路，例如收音机被墙挡住时的衰减/低通/透射。

电台表示例（`Assets/Audio/Radio/stations.json`）：

```json
{
  "format": "engineg.radiobank",
  "version": 1,
  "bands": {
    "FM": { "unit": "MHz", "min": 87.5, "max": 108.0, "step": 0.1, "tolerance": 0.15 },
    "AM": { "unit": "kHz", "min": 530, "max": 1700, "step": 10, "tolerance": 15.0 }
  },
  "stations": [
    {
      "id": "city_jazz",
      "name": "City Jazz",
      "band": "FM",
      "frequency": 98.3,
      "stream": "Radio/city_jazz.ogg",
      "gain": 0.9,
      "loop": true
    },
    {
      "id": "harbor_news",
      "name": "Harbor News",
      "band": "AM",
      "frequency": 900,
      "stream": "Radio/harbor_news.ogg",
      "gain": 1.0,
      "loop": true
    }
  ]
}
```

- `stream` 可以是相对 `Assets/Audio/` 的本地文件，也可以是 `http(s)://` URL；URL 是网络流后端（后述阶段）的输入。
- 同一 band 内重复的 frequency 由校验报错；同一 bank 的 station id 必须唯一。
- `signal` 和 `interference` 先由作者/脚本驱动；未来可增加 `RadioTower`/信号源 prop 自动计算，届时仍与声学追踪分开。
- v1 先实现本地电台/本地循环流；网络 HTTP(S) 流作为可选后端，在解码/网络线程中缓冲后交给收音机源，音频回调永不等待网络。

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

### 3.4 听者 `AudioListenerProp`

- 挂在 3D 相机或任意 3D 物体上；位置/朝向/速度由世界变换得到。
- v1 只有一个有效听者。多个 `audioListener` 时编辑器给警告，运行时取场景遍历中第一个；没有听者时 3D 声音静音并给出一次警告，2D 声音不受影响。
- 编辑器 Scene 预览可用编辑器相机作为临时听者；Game 预览和 Start 运行使用工程的 `audioListener`。只有当前获得焦点的预览视图驱动声音。

## 4. 音频管线

### 4.1 信号路径

```text
Clip 或 RadioStream
  → transport/loop/seek
  → 多普勒重采样（仅 3D emitter）
  → 声学响应路径：直达 + 早期反射抽头（每路径延时、三频段增益、方向）
  → 逐路径延时/三频段滤波/空间化 + 尾音（FDN/噪声）
  → emitter bus
  → bus 效果链 → 增益 → send/parent
  → Master → 限制器 → 音频设备
```

2D、未开启声学或没有听者的源使用同样管线，但跳过听者/多普勒/声学路径，直接以立体声声像进 bus。

### 4.2 全局管线资产

管线定义放在 `Assets/Audio/pipeline.json`（运行期资产，随包拷贝）。没有该文件时引擎使用内置默认管线：

- `Master`
- `SFX`、`Music`、`Voice`、`UI` 都直接送 `Master`
- Master 带一个软限制器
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
  "master": {
    "gain": 0.85,
    "effects": [
      { "type": "limiter", "threshold": 0.95, "release": 0.10 }
    ]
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

管线语义（v1）：

- **总线是有向无环图**，不是任意 DSP 节点图。每个 bus 有唯一 `name`；`Master` 由 `master` 对象定义。
- 信号在 bus 内的顺序：先叠加子 bus/发送/发声体输入，再跑 `effects` 链，再乘 `gain`，最后按 `sends` 以 post-fader 方式发送并送 `parent`。
- `sends` 是并行湿声路径；`Hall` 自身也有 parent `Master` 时会与干声并行，这符合常见混音结构。
- 禁止环（包括 parent 和 send 组合形成的环）；编辑器校验阻止 Build，运行期加载失败则回退内置管线。
- 每个 emitter 的 `bus` 必须在管线中；未知 bus 在运行期回退 `Master` 并警告。
- `effects` 是有序链。v1 计划支持：
  - `lowpass` / `highpass` / `peaking` / `lowshelf` / `highshelf`（biquad）；
  - `gain`；
  - `compressor`、`limiter`；
  - `delay`；
  - `reverb`（算法混响/FDN）；
  - `convolver`（`ir` 相对 `Assets/Audio/IR/`，后置阶段）。
- 参数在大约 10–20 ms 内平滑；静音/切换使用短淡化。`gain`/bus 渐变不做采样级跳变。
- 可选的 `snapshots`（v1 可作为后续扩展）命名一组 bus/效果参数覆盖，运行时切换用淡入淡出。
- 不允许在音频回调中增删节点、重建图或加载文件；编辑器修改管线后需重建混音图并交叉淡入。

### 4.3 发声体声音路径

- **普通 3D emitter**：每个声学抽头（直达、早期反射）分别根据到达方向做 pan/ITD 和距离/材料滤波，再相加；这样反射声来自正确方向。
- **2D emitter**：跳过 3D 路径，直接经 volume/pitch 与声像进 bus。
- **收音机**：radio 解码/调谐后的单声道/立体声流先经过调谐噪声混合，再进入与普通 emitter 相同的空间化/声学路径。
- **尾音**：由射线统计生成（见 §5）；声学尾音与总线上的创意混响是两层，避免重复叠加时提供开关/混合参数。
- **声部限制**：超过 `maxVoices` 时按有效响度/距离/优先级虚拟化或淡出；被剔除的声部保留播放位置，回来时淡入。

### 4.4 管线控制 API

脚本通过 `engine().audio()` 访问全局控制（运行时语义，具体签名在实现阶段定稿）：

- `setMasterVolume(v)`、`setMuted(bool)`；
- `setBusGain(name, v)`、`setBusMuted(name, bool)`；
- `setSnapshot(name)`（若启用）；
- 调整声学质量/关闭追踪（用于设置菜单或性能降级）。

发射体的播放/暂停/调谐由 prop 自身方法完成；所有命令进入逻辑线程到音频线程的命令队列，不直接在音频回调中操作对象。

## 5. 声学射线追踪

### 5.1 几何与 BVH

- 从带 `AcousticProp.enabled` 的物体收集声学几何：`mesh` 使用世界变换后的三角形；`box` 使用单位盒；`auto` 按 §3.3 选择。
- 构造独立的 CPU BVH（三角形 + 物体 id/材质 id）。静态物体的 BVH 只构建一次；物体的世界变换变化时按 dirty 集合更新。
- 声学 BVH 与渲染的光追 Scene 完全独立：渲染的 RT 资源可以关闭、使用软件回退或在 GPU 上，声学系统仍工作。
- 每帧/每控制周期由逻辑线程发布 `AudioSceneSnapshot`（听者、emitter、声学物体的变换/材质/dirty 标记）；声学 worker 在副本上追踪，不触碰场景对象树。
- 移动的 skinned mesh 在 v1 用包围盒/静态代理参与，避免在音频线程重建完整蒙皮三角形。
- 自遮挡：ray 起点从 emitter/listener 的世界位置沿法线或任意方向偏移少量 epsilon；emitter 所属物体默认不遮挡自身直达声。

### 5.2 直达声：遮挡与透射

对每个启用 `occlusion` 的 3D emitter：

1. 取 emitter→listener 线段；沿线处理所有声学命中（可能穿过玻璃/窗帘等透射面），逐次累乘各频段 `transmission`。
2. 若所有频段能量低于阈值或全为 0，直达声被遮挡；否则得到直达声的三频段传输增益。
3. 加上距离衰减、空气吸收、方向性；得到直达路径的方向、延迟（路径长度/声速）和三频段增益。
4. 遮挡状态在约 80–150 ms 内交叉淡化，避免听者/物体移动在边界抖动时爆音。

### 5.3 早期反射与尾音

采用**听者发射路径追踪 + 对 emitter 的 next-event estimation（NEE，下一事件估计）**：

1. 每个控制周期，从听者按低差异序列发射 `N` 条射线，最多 `B` 次反射（v1 建议 1–3 次，按质量档位）。
2. 射线命中声学表面后，按 `absorption`/`transmission`/`scattering` 采样反射（镜面 vs 漫反射）或透射分支，并按频段衰减能量。
3. 在每个命中点，向每个活动 3D emitter 做一次可见性/透射 NEE；若路径成立，按反射率、立体角/距离、方向性累计成一条早期反射声路。该声路的到达方向取听者→首个反射面方向，延时取总路径长度。
4. 声路数与每帧能量有限预算；每条 emitter 保留固定上限的早期抽头（例如 8–16），按延时/能量聚类，超出部分折入尾音。
5. 剩余能量用射线的统计参数生成**混响尾音**：三频段衰减率/能量由路径命中统计估算，音频线程用 FDN 或带滤波的噪声尾音实现。卷积 IR 作为后续增强，不阻塞 v1。
6. 射线命中只使用带 `AcousticProp` 的物体；没有该组件的物体视为空气，不阻断声音。

特性：

- 早期反射和直达声都是同一声源的时间/频率不同抽头；延时、三频段增益、方向共同决定空间感和可懂度。
- 射线使用低差异序列并在多个控制周期内累积，降低随机噪声；移动/遮挡切换时新旧响应交叉淡化。
- 所有追踪在 CPU worker 上执行，结果以双缓冲的 `AcousticResponse` 发布；音频线程只读取平滑后的响应。
- 频率上限与射线判定：每个声路只保留三频段增益；三频段滤波由 2 个 crossover + 增益实现，不以完整逐频点卷积做实时早期反射。
- 不计算衍射；墙角和门缝的绕射留待后续。

### 5.4 更新率、预算与质量档

| 档位 | 直达声 | 早期反射 | 尾音 | 射线/更新约定（默认） |
| --- | --- | --- | --- | --- |
| `off` | 仅距离/方向性，不查询 BVH | 无 | 无 | 无射线 |
| `low` | 每 emitter 一条直达线段 | 无 | 无 | 30–60 Hz |
| `medium` | 直达 + 透射 | 听者射线 16 条，1 次反射 | 简化 FDN / 射线统计 | 约 20 Hz |
| `high` | 直达 + 透射 | 听者射线 64 条，1–2 次反射 | FDN / 统计 IR | 约 20–30 Hz |

以上数字是可配置的初始预算，最终以性能测试确定。参数位于 `pipeline.json.acoustics`。

预算保护：

- 按 `maxDistance`、静音、`occlusion/reflections` 标志和活动声部优先级挑选参与追踪的 emitter；
- 反射追踪使用共享的听者射线，成本不直接乘 emitter 数量；NEE 只对预算内的 emitter 做；
- 声学 worker 来不及时沿用上一批平滑结果并降低下一批射线数，不让音频线程阻塞或欠载；
- 场景规模过大或 CPU 不足时自动降档并在 Console/Profiler 报警。

### 5.5 多普勒与路径延迟的关系

路径长度会给出到达延时（早期反射抽头、可选直达声延时），运动会导致路径长度变化。本设计首版采用**解析多普勒**（§6）并把它施加在 emitter 的源音高上；早期反射抽头的路径延时用于到达时间，随控制周期更新并平滑，不另作为第二套多普勒来源。若未来要精确模拟“传播延迟导致的多普勒”，应把路径延时改为逐样本可变延迟线并关闭解析音高，二者只取其一。

## 6. 多普勒效应

### 6.1 计算

- 每个 3D emitter 和听者从连续控制周期的世界位置求速度（世界单位/秒），并低通平滑；未来接入物理系统后可直接读取刚体线速度。
- 设 `d` 为从**听者指向 emitter**的单位向量，`v_s`/`v_l` 为 emitter/听者速度（世界单位/秒）。`metersPerUnit` 表示 1 个世界单位有多少米，因此声速换算为世界单位是 `c = speedOfSound / metersPerUnit`：

```text
raw = (c + dot(v_l, d)) / (c + dot(v_s, d))
```

  当声源朝听者运动时 `dot(v_s,d)` 为负、分母变小，音高升高；听者朝声源运动时分子变大，音高升高。

- 施加 emitter 的 `doppler` 缩放：`factor = 1 + (raw - 1) * doppler`，再 clamp 到 `1 ± maxShift`（默认约 ±50%），最后与 `pitch` 相乘；结果在约 20–50 ms 内平滑。
- `AudioListenerProp` 的速度由变换自动得到；2D emitter 和多普勒关闭时不应用。
- 收音机：声源是收音机的扬声器；广播信号接收本身不做多普勒，按普通 emitter 的 `doppler` 控制。

### 6.2 首版近似

- 多普勒因子作用于该 emitter 的整个输出（直达与早期反射抽头都使用同一音高系数）。
- 早期反射路径已有各自的延时；v1 不按每条反射路径的不同相对速度分别计算多普勒。
- 后续可升级为逐路径多普勒/可变延时；物理正确性提高，但会引入更大的延迟线和路径拓扑切换处理。

## 7. 线程、生命周期与 Engine 集成

### 7.1 线程模型

| 线程 | 职责 |
| --- | --- |
| 逻辑线程 | `Engine::update`、物体变换/behavior、audio props 更新、发布场景/听者/emitter 快照和命令 |
| 音频设备线程 | 设备回调驱动的固定块混音；读取快照，解码器输出，radio 调谐/噪声，多普勒，声学响应合成，bus/master 处理 |
| 声学 worker | BVH 更新、直达/反射追踪、尾音参数估计；写双缓冲 `AcousticResponse` |
| 流 worker（可选） | radio 网络下载、解码、环形缓冲；不阻塞音频线程 |

实时约束：

- 音频回调和声学 worker 不访问 `BasicObject`、不持有 `sceneMutex_`、不等待场景锁；只处理值类型快照/命令。
- 每条 emitter/radio 的命令队列是 SPSC/环形缓冲；音频块边界消费。
- 混音缓冲区、声音对象和效果器预分配；回调路径不做常规堆分配。
- 场景快照按 `Engine::update` 发布；音频块在两次发布间插值位置/增益/音高。

### 7.2 Engine 生命周期

- `Engine` 持有 `AudioSystem`（Engine::Impl 内部，不公开内部对象）；在构造末尾、场景根/听者准备好后初始化，在析构里早于对象树销毁音频线程/worker。
- `Engine::update(dt)` 在行为更新后发布音频快照；`onInit` 中设置的 props 在首个音频周期生效；`onStart` 时开始播放/打开设备。
- `setPaused(true)` 暂停音频逻辑/输出（保持设备或静音，取决于配置）；`reloadSceneAssets()` 清理并重建音频场景/BVH/资产；`setSceneRoots()` 停止旧场景声音并重建。
- 编辑器/Game 预览在运行模块加载/卸载时切换 AudioSystem 的场景与听者；游戏运行时默认使用工程的 `AudioListenerProp`。
- 没有音频设备或初始化失败：使用 null backend，引擎/编辑器继续运行并输出一次告警；所有音频 API 成为安全的空操作。

## 8. 资产与项目结构

新增运行期资产根：

```text
Assets/
└─ Audio/
   ├─ pipeline.json              # 全局管线/质量/多普勒/声学设置
   ├─ Clips/                     # 发声体使用的声音文件
   ├─ Radio/
   │  ├─ stations.json           # 电台表（可多个 bank）
   │  └─ ...                     # 本地电台音频
   └─ IR/                        # 可选卷积混响脉冲响应
```

- emitter 的 `clip`、radio 的 `bank`、station 的 `stream` 都相对 `Assets/Audio/`；URL 以 `http(s)://` 开头（网络流阶段）。
- 支持的音频文件由后端解码器决定；初始目标是 WAV、FLAC、OGG Vorbis，MP3/Opus 可按需启用。解码失败只影响该源并记录警告。
- 包导出/游戏打包已递归复制 `Assets/**`，因此音频资产自动随包；不需要把 Objects 一并带入运行包。
- pipeline/radio bank 是运行期资产，不经过代码生成；编辑器读取同一文件做校验、Inspector 提示与管线编辑。

依赖：

- `miniaudio`（LibraryLoader 已有包）：输出设备、采样率转换、基础解码；在引擎内一个 `.cpp` 定义 `MINIAUDIO_IMPLEMENTATION`。
- 可选的网络电台：后续阶段接入 HTTP(S) 下载与 Opus/Vorbis/FLAC 解码（LibraryLoader 已有相关包）；v1 本地文件优先。
- 不需要 OpenAL；不改变渲染光追依赖。

## 9. 代码生成、编辑器与 SDK

### 9.1 数据与代码生成

- `Objects/<id>.json` 支持 `props.audioEmitter`、`props.radio`、`props.acoustic`、`props.audioListener`。
- 生成类按现有方式继承对应的 prop 类型；生成的初始化只写作者字段，不写运行态只读字段（同 `AnimatorProp` 的约定）。
- `Assets/Audio/pipeline.json`、电台表、音频文件是运行期资产，不生成 C++；引擎在 `setAssetRoot` 后解析。
- 生成器的默认值与 C++ 默认值一致；未知字段校验报错，可选字段缺省使用默认。
- 脚本通过 `dynamic_cast<AudioEmitterProp*>(owner())` 等方式访问；全局混音通过 `engine().audio()`。

### 9.2 编辑器

- Inspector 新增四类组件块，字段按 §3 渲染：
  - `AudioEmitter`：源类型/文件、播放、体积、音高、空间化、bus、衰减、方向性、Doppler、遮挡/反射开关；
  - `Radio`：电台表、频段、频率（可提供电台下拉，写入 frequency）、signal/interference/staticGain；
  - `Acoustic`：材质预设、三频段 absorption/transmission、scattering、geometry；
  - `AudioListener`：作为 3D 物体的听者标记。
- 对象右键预设新增 **Audio Emitter** 和 **Radio**；Radio 预设自动加 `audioEmitter(source=radio)` + `radio`，如需遮挡再手动加 `acoustic`。
- Files 面板可把音频 clip 拖到 emitter 的 Clip、把电台表/管线 JSON 拖到 Radio/项目字段。
- 新增 **Audio** 面板（或复用可停靠面板）编辑 `pipeline.json` 的 bus/发送/效果链，并显示 bus 电平与活动声部；首版不做任意节点图连线。
- 编辑器 **Audio Preview** 开关：默认静音，开启后输出声音；Scene 预览使用编辑器相机作临时听者，Game 预览使用工程听者，运行时使用工程听者。只有当前获得焦点的预览视图驱动声音，只有一个听者。
- Scene 的声学调试层（可选开关）：绘制听者射线、直达路径、反射点、遮挡状态、每 emitter 延时/多普勒；不参与运行时渲染。

### 9.3 校验

Build 前至少校验：

- `audioEmitter.source="radio"` 时同物体存在 `radio`；`radio` 存在时同物体存在 emitter 且源为 radio；
- clip 文件存在、格式可解码；radio bank/band/station/frequency 合法；frequency 在 band 范围内且不重复；
- emitter `bus` 在管线中存在；管线 bus 无重名、无环、parent/send 目标存在、效果类型/参数合法；
- 一个场景最多一个活动听者（否则警告并给确定性回退）；3D emitter 无听者给出警告；
- `acoustic` 的数组长度/值域合法，`absorption+transmission ≤ 1`；acoustic geometry 可解析；
- 蒙皮/无几何物体的声学代理降级给警告（如果使用）。

### 9.4 SDK 与运行时

- 新 prop 头文件与 `AudioControl` 接口进入引擎公共头；仍需按项目结构 §5.1 的 `ENGINEG_API` 导出方案导出对应类和自由函数。
- 生成工程不需要额外链接库（miniaudio 已编译进 `engineg.dll`）；网络/解码的可选依赖如使用动态库，按现有 runtime DLL 规则随包。
- `Engine` 构造/析构仍由生成 `main.cpp` 驱动，不需要新增生成参数；音频通过资产根自动初始化。

## 10. 性能、质量与测试

### 10.1 质量档与预算

- 质量档与射线预算见 §5.4；`off` 只做非射线声学设置，`low` 保证弱 CPU 可用，`medium` 为默认，`high` 用于展示/高端机器。
- 默认 `maxVoices` 约 64；声道以立体声为主，活动声部超过预算时按有效响度/距离/优先级虚拟化。
- 声学 worker 线程数可由配置决定（v1 1–2 线程）；静态 BVH 复用，动态物体 dirty 更新。
- 性能指标：混音回调时间、声学追踪每批耗时、欠载次数、活动声部/射线数；Editor Profiler/Console 可显示。

### 10.2 测试

- **离线混音测试**（null backend）：用固定 PCM 注入总线图，验证增益、send、滤波、限制器、淡化和图路由；不依赖声卡。
- **多普勒**：给定源/听者速度和方向，验证公式、方向符号、缩放、clamp 与平滑；验证停止/2D 情况为 1。
- **收音机**：用小型 fake bank 验证 tuning/tolerance、锁定/失谐/缓冲/切台状态机、seek 循环和交叉淡化。
- **声学追踪**：用一个盒子/两面墙的已知几何，验证直达遮挡、玻璃透射、延迟与路径长度一致、反射次数；检查遮挡切换不会爆音。
- **声学物性**：校验 absorption/transmission 和反射率计算、三频段滤波输出。
- **线程/生命周期**：`setSceneRoots`、`reloadSceneAssets`、Start/Stop、无音频设备、系统销毁顺序。
- **编辑器**：props 序列化/生成/校验往返；管线和电台表非法数据阻止 Build；音频资源路径在工程导出/打包中保留。

### 10.3 验收场景

1. 收音机放在桌上，调到某电台后出现广播音；离开频率后变成噪声；把收音机移入隔音盒后声音明显变闷。
2. 在房间中放置声源和听者，打开/关闭一扇玻璃门，直达声与早期反射随门的状态变化。
3. 声源以快速速度经过听者，音高连续变化，不发生爆音。
4. 将 emitter 指定到不同 bus，调节 bus/效果后输出变化；销毁/换根后旧声音停止。
5. 无音频设备/无 GPU 光追时仍能启动；声学追踪可单独关闭。

## 11. 实施阶段

| 阶段 | 内容 | 验收 |
| --- | --- | --- |
| A0 基础 | miniaudio 后端/null backend、内部混音器、`pipeline.json` 加载、2D/3D emitter、听者、clip 播放、基本 bus/效果 | 无设备也能运行；能播放一个定位到 bus 的 emitter |
| A1 声学直达 | `AcousticProp`、CPU BVH、直达遮挡/透射、三频段滤波、质量档 | 墙后声音变闷；关/开 door 生效 |
| A2 多普勒与空间化 | 听者/声源速度、多普勒、听者 UI 参数、编辑器预览听者 | 运动中音高连续变化；2D 不受影响 |
| A3 反射/尾音 | 听者射线 NEE、早期反射抽头、FDN/统计尾音、交叉淡化、调试显示 | 早期反射延时与路径一致；默认质量档可实时 |
| A4 收音机 | 电台表、tuning/static/seek、emitter source=radio、本地流、Inspector 预设 | 收音机调谐与噪声状态可用 |
| A5 编辑器/管线 | Audio 面板、Inspector、校验、SDK 头文件/导出、资源拖放 | 工程从 Objects 到运行包完整可用 |
| A6 扩展 | 网络 HTTP(S) 电台、Opus、卷积 IR、HRTF、GPU 声学追踪 | 按需求另行排期，不阻塞 A0–A5 |

## 12. 风险与未决问题

1. **后端确认**：本设计建议 miniaudio 只做设备/解码，混音和声学由引擎实现；是否接受，或希望用 OpenAL 的 HRTF/EFX 做部分后端？
2. **网络电台范围**：v1 是否必须支持 HTTP(S) 实时流，还是先支持本地电台循环文件、网络流后置？（当前按后置设计。）
3. **单听者**：v1 单听者是否足够？若需要 splitscreen/多相机同时监听，需要每个听者独立的混音视图。
4. **晚混响精度**：v1 用射线统计 + FDN/噪声尾音，还是必须做逐声源 IR 卷积？
5. **声学几何质量**：动态蒙皮/可破坏物体 v1 用代理包围盒是否可接受？
6. **空间化**：v1 立体声 pan/ITD 是否足够，还是首版就要求 HRTF/Ambisonics？
7. **预算**：最大活动声部、每批射线数、控制率需要根据目标机器实测后冻结。
