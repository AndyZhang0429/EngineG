# 骨骼动画系统设计（引擎侧 v1）

> 状态：设计草案（2026-12-16）。
> 配套：[项目结构](project-structure.md) · [生成代码规范](codegen-spec.md) · [脚本设计](script-design.md) · [编辑器设计](editor-design.md)
> 范围：引擎侧的骨骼、蒙皮、内嵌动画片段与 `AnimatorProp`；光栅化与光线追踪两条渲染路径。
> 结论：v1 做「模型内嵌 clip + 线性混合蒙皮（LBS）」，**不设骨骼数上限，也不截断每顶点影响数**。动画在 CPU 求值得到每个物体的变长蒙皮矩阵表（palette）；光栅化走 GPU 蒙皮（`set=1` 的每物体蒙皮描述符：palette 与顶点影响都是变长存储缓冲），光线追踪复用同一份 palette 在 CPU 端蒙皮。动画由 `Engine::update` 在 behavior 的 `onUpdate` 之后推进，脚本只控制播放，不参与采样和矩阵计算。
> 实现状态（2026-12-16）：Assimp 路径的骨骼/任意数量影响/clip 读取、材质参数读取、`AnimatorProp`/`AnimationRuntime`、光栅化 GPU 蒙皮与 OIT、光线追踪 CPU 蒙皮及默认 shader 变体已落地；`.egm` 骨骼/动画块、编辑器与 SDK 接入尚未实现。

## 1. 目标与边界

### 1.1 v1 范围

- `Mesh` 增加骨骼、逆绑定矩阵、每顶点骨骼索引/权重、内嵌动画片段；
- 一个模型文件一份“骨骼森林”（可含多个骨架/多个根），动画片段覆盖其中任意骨骼；
- 每个顶点保留全部有效骨骼影响，权重在加载时合并同骨骼项并归一化；不截断到固定数量；
- 骨骼数量不设引擎上限，调色板按实际骨骼数分配；
- 动画通道支持平移/旋转/缩放，插值支持 Step 与 Linear（旋转用四元数 slerp）；
- `AnimatorProp`：`clip / speed / loop / autoplay` + 运行态与播放控制方法；
- 默认 shader 提供蒙皮变体；自定义 shader 可通过配置声明蒙皮能力；OIT 透明路径也支持蒙皮；
- 光线追踪路径用 CPU 蒙皮，结果与 GPU 蒙皮使用同一套定义；
- `.egm` 为可选扩展：新增可选骨骼/动画数据块，不强制把其他格式转成 `.egm`。

### 1.2 明确不做

- 动画状态机、混合树、clip 交叉淡化（切换 clip 直接重置时间，不做混合）；
- IK、变形目标（morph）、布料/物理骨骼、重定向、外部动画文件；
- 三次样条切线动画：当前 Assimp 的 `aiNodeAnim` 关键帧不保留切线，v1 不原生支持 CubicSpline；
- 根运动（root motion）提取；根骨骼动画只改变模型空间内的姿态，不驱动物体 `Transform`；
- 非蒙皮节点（例如挂在骨骼下的摄像机、武器网格、纯刚体节点）的动画跟随；
- 2D 骨骼、双四元数蒙皮、GPU 端骨骼求值。

### 1.3 关键决策

| 项目 | 决策 |
| --- | --- |
| 数据来源 | 模型内嵌 clip；clip 名来自模型（加载时去重） |
| 骨骼数量 | 不设固定上限；只受 `uint32_t` 下标、内存和 Vulkan 设备缓冲范围限制 |
| 蒙皮 | 线性混合蒙皮（LBS）；每顶点影响全部保留（同骨骼合并后归一化），不设数量上限 |
| 插值 | Step、Linear；旋转使用最短弧 slerp |
| 动画求值 | CPU；每个 `AnimatorProp` 每逻辑步一次 |
| 光栅化 | GPU 蒙皮；`set=1` 绑定每物体的 palette 与影响 SSBO，顶点 shader 按顶点影响范围循环累加 |
| 光线追踪 | CPU 蒙皮；仍使用现有的每帧 `RtTriangle` 场景重建 |
| shader 能力声明 | shader JSON 增加可选的 `skinVertex`（以及可选的 `skinFragment`） |
| 无 `AnimatorProp` 的带骨骼网格 | 有蒙皮 shader 变体时用“静止姿态 palette”走蒙皮管线；否则按绑定姿态静态绘制 |
| 无蒙皮 shader 的蒙皮网格 | 警告一次；按绑定姿态静态绘制（光栅与光追行为一致）；编辑器校验给警告 |
| `AnimatorProp.clip` | 空字符串表示不播放、显示绑定姿态；不自动挑选第一个 clip |
| `.egm` 骨骼/动画 | v1 后期阶段加入；此前以 Assimp 导入的 glTF/FBX/PMX 等路径为主 |

## 2. 现状与约束

以下事实来自当前引擎实现，是设计必须遵守的边界：

| 现状 | 对设计的影响 |
| --- | --- |
| `ModelLoader.cpp` 的 `appendNode` 把节点世界变换烘焙进顶点并拼成一个 `Mesh`；`EgmModel.cpp` 同样在加载时展平节点层级 | 蒙皮顶点不能被节点变换烘焙；需要单独保留骨骼、逆绑定矩阵和顶点影响，并对蒙皮网格跳过展平。 |
| `Mesh` 是 `MeshProp` 里的值对象，GPU 网格按 `BasicObject*` 懒上传并缓存在 `Engine::Impl::meshes_` | 动画数据直接挂在 `Mesh` 上；每个物体持有独立的 palette 与 GPU palette 槽位。 |
| `updateObjectsRecursive` 依次执行 `object->onUpdate` → 子物体 → `object->onReversedUpdate`；`Engine::update` 持有 `sceneMutex_` | 动画推进放在本物体 `onUpdate` 之后；脚本当帧修改控制字段/调用控制方法可当帧生效。 |
| `Engine::render` 在 `sceneMutex_` 内执行 `onRender`、收集 `RenderItem`、`ensureMesh` 和光线追踪场景构建，随后解锁；写 UBO 在等待当前帧 fence 之后 | palette 快照必须在锁内从 `AnimatorProp` 复制到 `RenderItem`，写每帧 palette 缓冲必须在 fence 之后、锁外进行。 |
| 静态顶点 `Vertex` 为 32 字节；`PushConstants` 恰好 128 字节（已满）；静态管线按 `shaderIndex` 分组 | 蒙皮数据不能塞进 push constant；影响数量不设上限后也不能塞进固定顶点属性，改为每顶点 `uvec2` 范围 + 影响 SSBO + 顶点 shader 循环。 |
| 现有描述符布局 `set=0, binding=0..4`、管线布局和所有绑定点只传入一个动态偏移 | 保持 `set=0` 完全不变；新增 `set=1`（palette、影响表）和蒙皮专用管线布局，静态绘制路径不需要改绑定点。 |
| `ShaderConfig` 解析器只接受字符串键值（`vertex`、`fragment`）；OIT 管线硬编码默认 `mesh.vert.spv` / `mesh_oit.frag.spv` | 用字符串键 `skinVertex` 声明蒙皮能力，无需改 JSON 解析器；OIT 需要额外的默认蒙皮管线变体。 |
| 光线追踪开启时，`buildRayTracingScene` 每帧从 `Mesh` 和 `RenderItem::model` 重建 CPU 三角形缓冲 | 光线追踪蒙皮可直接在该循环里用 palette 做 CPU 蒙皮，`RtTriangle` 和 `rt.comp` 都不用改。 |
| Assimp 的 `aiNodeAnim` 关键帧只有时间和值，没有切线；其 glTF2 导入器读取 `CUBICSPLINE` 时只取每组中间的关键值并丢弃切线 | v1 通过 Assimp 只支持 Step/Linear，不假装保留三次样条；后续需要时直接读取 glTF 采样器（仓库已引入 cgltf）或在导入前预处理。 |
| 文档中的生成类与脚本契约已经包含 `AnimatorProp`（`clip/speed/loop/autoplay`）；`src/editor` 目前为空 | 引擎先实现 `AnimatorProp` 的公共头与运行时语义；编辑器校验、预览和 SDK 打包按同一契约接入。 |

## 3. 总体架构

```mermaid
flowchart TB
    model["模型文件"] -->|"Assimp / EGM"| mesh["Mesh"]
    mesh --> core["vertices / faces / materials / textures（现有）"]
    mesh --> skeleton["skeleton（骨骼数组、逆绑定、restBone）"]
    mesh --> influences["influences（每顶点骨骼索引 + 权重）"]
    mesh --> clips["clips（动画片段）"]

    subgraph logic["逻辑线程：Engine::update(dt)（sceneMutex_ 内）"]
        direction TB
        behavior["behavior.onUpdate(dt)<br/>脚本可改 clip / speed / loop / autoplay，<br/>或调用 play/pause/stop/seek"]
        step["stepAnimator(object, dt)<br/>解析 clip、推进时间、处理循环/播完/播放命令<br/>采样 local TRS → 按拓扑序求 world → palette = world * inverseBind<br/>保存 palette 快照供渲染读取"]
        behavior --> step
    end

    subgraph render["渲染线程：Engine::render()（sceneMutex_ 内收集，锁外上传/提交）"]
        direction TB
        collect["收集 RenderItem<br/>锁内把 palette 快照复制进 RenderItem"]
        raster["光栅化：写每帧 palette SSBO<br/>→ 蒙皮管线/默认 OIT 蒙皮管线"]
        rayTrace["光线追踪：buildRayTracingScene 内<br/>用 palette 做 CPU 蒙皮 → RtTriangle"]
        collect --> raster
        collect --> rayTrace
    end

    step -->|"palette 快照"| collect
```

核心不变量：

- **模型空间统一**：蒙皮顶点、骨骼绑定姿态、逆绑定矩阵都在同一个模型空间；骨骼世界矩阵也在模型空间；最后再乘物体 `Transform`（`RenderItem::model`）。蒙皮结果与物体层级无关。
- **绑定姿态一致**：`inverseBind[i]` 把模型空间的绑定姿态点变到骨骼 i 的局部空间；`palette[i] = world[i] * inverseBind[i]`。使用绑定局部 TRS 求值时得到静止姿态 palette；对一致的资产，它等于单位矩阵，顶点原样输出。引擎不假设它一定是单位矩阵。
- **每步快照**：逻辑线程只写当前动画状态与新的 palette；渲染线程在 `sceneMutex_` 内复制一份，之后不再访问 `AnimatorProp` 或 `Mesh` 的可变部分。

## 4. 数据模型

新类型放在 `src/engine/objects/properties/Skeleton.hpp`（公共头），由 `Mesh.hpp` 引用。沿用现有风格：简单聚合、无命名空间、列主序矩阵。`Transform` 复用 `properties/Transform.hpp` 中的 TRS 类型。

```cpp
struct Bone {
    std::string name;
    // 父骨骼下标；-1 表示根。父下标必须小于自身下标。
    int32_t parent = -1;
    // 绑定姿态下的局部 TRS。
    Transform bindPose;
    // 列主序：模型空间绑定姿态 → 骨骼局部空间。
    std::array<float, 16> inverseBind{};
};

struct VertexInfluence {
    uint32_t bone = 0;
    float weight = 0.0f;
};

enum class AnimationPath : uint8_t {
    Translation,
    Rotation,
    Scale
};

enum class AnimationInterpolation : uint8_t {
    Step,
    Linear
};

struct AnimationChannel {
    uint32_t bone = 0;
    AnimationPath path = AnimationPath::Translation;
    AnimationInterpolation interpolation = AnimationInterpolation::Linear;
    // 秒，严格递增，至少一个关键帧。
    std::vector<float> times;
    // 与 times 等长。
    // 平移/缩放使用 xyz；旋转为四元数 xyzw（存储时归一化）。
    std::vector<Vec4> values;
};

struct AnimationClip {
    std::string name;              // 模型内唯一
    float duration = 0.0f;         // 所有通道最后一帧时间的最大值
    // 每个 (bone, path) 至多一个通道；缺失的 (bone, path) 保留绑定局部 TRS。
    std::vector<AnimationChannel> channels;
};

struct Skeleton {
    // 拓扑序：parent < 自身下标；可有多个根（parent = -1）。
    // 多骨架、多蒙皮合并到这一个数组里。
    std::vector<Bone> bones;
    // 可选的“静止骨骼”下标：根、bindPose/inverseBind 为单位阵、不被任何 clip 驱动。
    // 仅用于没有有效权重的顶点，使其在蒙皮管线下保持模型空间原位。-1 表示没有。
    int32_t restBone = -1;
};
```

`Mesh` 增加：

```cpp
class Mesh {
    public:
        // ... 现有字段 ...

        std::optional<Skeleton> skeleton;
        std::vector<AnimationClip> clips;
        // 顶点影响的 CSR 表示，仅在 skeleton 存在时有效：
        // 顶点 v 的影响为 influences[influenceOffsets[v] .. influenceOffsets[v + 1])。
        // influenceOffsets.size() == vertices.size() + 1。
        std::vector<uint32_t> influenceOffsets;
        std::vector<VertexInfluence> influences;

        // 每次 loadModel/loadObj 替换几何或动画数据后递增。
        uint64_t revision = 0;
};
```

数据不变量（由加载器保证，运行时可断言）：

1. `skeleton` 存在时，`influenceOffsets.size() == vertices.size() + 1`、`influences` 非空且偏移单调、最后一项等于 `influences.size()`；每个顶点的权重非负、归一化为 1，骨骼下标在 `bones` 范围内。**每顶点影响数不设上限，也不截断。**没有有效权重的顶点绑定到 `restBone`（权重 1）；需要时加载器追加一根静止骨骼。
2. `bones` 按父先于子排列；多根之间无顺序依赖。循环依赖的输入加载失败。骨骼数量不设引擎上限，只受 `uint32_t` 下标与内存/设备缓冲范围约束。
3. 动画通道只能引用真实骨骼，不能引用 `restBone`；每个 `(bone, path)` 至多一个通道，通道内 `times` 严格递增且非负。
4. `clips` 的名称互不相同；空通道（没有可用关键帧）的片段在加载时丢弃。重复的源名称按出现顺序追加 `#2`、`#3`… 并告警。
5. `loadModel` / `loadObj` 整体替换 `vertices/faces/...` 以及 `skeleton/clips/influenceOffsets/influences`，并递增 `revision`。直接手改公开容器不触发 revision 变化，运行时动画绑定只对加载器管理的替换负责。
6. 带 `skeleton` 的 `Mesh` 仍可以有完全无蒙皮的几何（这时全部顶点走 `restBone` 或整体都是 `restBone`）；没有骨骼的模型不产生 `skeleton`，走原有静态路径。

坐标空间约定（导入时最关键的一点）：

- **蒙皮顶点不做节点变换烘焙**。它们保持绑定姿态，并与骨骼、逆绑定矩阵处在同一个模型空间。非蒙皮网格仍按现在的 `appendNode` 展平。
- 如果某个源格式的蒙皮顶点在另一个空间，需要在加载时把顶点、骨骼和逆绑定矩阵一起归一化到模型空间，不能只改其中一方。
- 绑定姿态的骨骼世界矩阵可以由 `bindPose` 局部 TRS 自根向下求出；对每个关节骨骼，优先使用源文件提供的逆绑定矩阵（Assimp 的 `aiBone::mOffsetMatrix`）。若发现“绑定世界矩阵 × 逆绑定矩阵”明显偏离单位阵，只告警，不静默改写数据（部分资产的首帧姿态与绑定姿态本就不同）。
- 根运动不提取：根骨骼的动画直接作用于模型空间；物体的 `Transform` 不受影响。

## 5. AnimatorProp 与播放语义

### 5.1 公共接口

新头文件 `src/engine/objects/properties/AnimatorProp.hpp`，生成类按现有生成规范 `registerProperty(AnimatorProp)`。控制字段保持文档已约定的名称：

```cpp
class AnimatorProp {
    public:
        // 脚本/生成代码可写。
        std::string clip;          // 空 = 无 clip，显示绑定姿态
        float speed = 1.0f;        // 1 = 原速；0 = 暂停推进；负值倒放
        bool loop = true;
        bool autoplay = true;      // 首次绑定或切换 clip 时是否自动开始播放

        // 运行态，只读。
        double time() const;       // 当前片段内时间（秒）
        double duration() const;   // 当前 clip 时长；无 clip 时为 0
        bool playing() const;
        bool finished() const;     // 仅非循环播放到端点后为 true

        // 播放控制：只登记待处理命令，由下一个动画步执行。
        void play(const std::string& clipName = std::string());
        void pause();
        void stop();
        void seek(double seconds);

    private:
        friend class AnimationRuntime; // 引擎内部推进
        enum class Command : uint8_t { None, Play, Pause, Stop };
        Command command_ = Command::None;
        bool seekPending_ = false;
        double seekTime_ = 0.0;
        double time_ = 0.0;
        double duration_ = 0.0;
        bool playing_ = false;
        bool finished_ = false;
        bool stopped_ = true; // “未开始/已停止”，下次 play 按方向重新起播
};
```

设计取舍：`playing/time/...` 不做成可写公共字段，避免“脚本写一半、引擎写一半”造成无法区分意图；需要暂停、停止、定位时调用方法。`clip/speed/loop/autoplay` 仍是字段，兼容文档中的生成代码与脚本写法。

### 5.2 语义

| 情况 | 行为 |
| --- | --- |
| 首次绑定（Mesh 首次可用或换型号） | 按名称解析 `clip`。成功则 `duration = clip.duration`、`time = 0`、`finished = false`；`playing = autoplay`。`autoplay` 为 true 且需要从“起点”起播时，若 `speed < 0 && !loop`，起点取 `duration`，否则取 0。 |
| `clip` 字段被改成新名称 | 视为切换片段：重置 `time`、`finished`，按新 clip 的时长更新 `duration`，`playing = autoplay`；切换不做混合。 |
| `clip` 为空 | 静止姿态（rest palette），`playing = false`、`finished = false`、`duration = 0`、`time = 0`。不自动选第一个 clip。 |
| `clip` 非空但在模型中不存在 | 警告一次，按无 clip 静止处理；之后 clip 改到存在的名字则恢复。 |
| 只改 `autoplay` | 不改变当前播放状态；它只在下一次“首次绑定/切换 clip”时生效。 |
| 只改 `speed` / `loop` | 不重置 `time`。`loop` 改为 true 时清除 `finished`，但不会自动恢复播放。 |
| `play(name)` | 若 `name` 非空则令 `clip = name`（可能触发切换）。若片段已停止、已播完或刚切换，按方向起点重新起播；若只是暂停在片段中间则从当前 `time` 继续。无有效 clip 时只警告不改状态。 |
| `pause()` | `playing = false`，保留 `time`；之后 `play()` 从当前时间继续。 |
| `stop()` | `playing = false`、`time = 0`、`finished = false`、`stopped_ = true`；下次 `play()` 按方向起点重新起播。 |
| `seek(t)` | 把 `time` 夹到 `[0, duration]`，清除 `finished`，`stopped_ = false`，不改变 `playing`。 |
| 同一帧调用多个控制方法 | `play`/`pause`/`stop` 中后一次覆盖前一次；`seek` 是独立命令，在播放控制之后应用，因此 `seek` 与 `play` 可在同一帧组合。 |
| 前进（`loop = true`） | `time += dt * speed`；对 `duration` 取模并归一化到 `[0, duration)`；`finished` 恒为 false。 |
| 前进（`loop = false`） | 夹在 `[0, duration]`；`speed > 0` 到达 `duration`、或 `speed < 0` 到达 0 时停止，`finished = true`，`playing = false`。 |
| `speed == 0` | 不推进时间；`playing` 保持 true（若本来在播放）。 |
| `duration == 0` | 不推进；`loop = false` 时视为已播完（`playing = false`、`finished = true`）。 |

补充：

- 每个动画步的处理顺序：解析/切换 clip → 执行播放控制命令（play/pause/stop）→ 应用 `seek` → 推进时间。`seek` 不改变 `playing`，所以 `play()` + `seek(t)` 可在同一帧定位到 `t` 并保持播放状态。
- 循环取模使用 `fmod`，负速度得到的负时间再加一个 `duration`，保证 `speed` 为负时也正确回绕。
- 对于 `loop = false` 且 `speed < 0` 的片段，“起点”是 `duration`、“终点”是 0；一旦播完，`play()` 会从 `duration` 重新倒放。
- 无 clip 或绑定失败时，动画器依然保留运行态；渲染使用静止姿态 palette。
- 警告需节流（每个物体/失败 clip 名一次），避免每帧刷 stderr。

### 5.3 推进时机与绑定

`Engine::Impl` 在遍历 3D 物体时，对每个物体在它自己的 `onUpdate` 之后、子物体之前推进动画：

```text
updateObjectsRecursive(object, dt):
    object->onUpdate(dt)
    stepAnimator(object, dt)        // 新增
    for child in const_children / dynamic_children: updateObjectsRecursive(child, dt)
    object->onReversedUpdate(dt)
```

- 脚本的 `onUpdate` 里改 `clip`、调用 `pause()` 等，在同一个逻辑步内生效；`onInit`/`onStart`/构造函数里的改动在首次 `stepAnimator` 生效。
- `onReversedUpdate`、`onRender` 里的改动从下一个逻辑步开始生效。
- 只有带 `AnimatorProp` 的 3D 物体参与；2D 不处理。物体没有 `MeshProp` 时只警告一次并跳过。
- 绑定是懒执行的：`AnimationRuntime` 为每个 `AnimatorProp` 维护引擎侧状态，记录绑定的 `Mesh*` 与其 `revision`。首次执行或 revision 变化时重新解析 `clip` 并分配姿态缓冲。这也覆盖“behavior 在 `onInit` 里才 `mesh.loadModel(...)`”的现有用法，无需 `AnimatorProp` 主动绑定。
- 渲染可能早于第一个 `stepAnimator`（生成工程的渲染线程先启动）。此时渲染器无法取得有效的动画 palette，使用由 `Mesh` 直接算出的静止姿态 palette，结果等价于动画时间 0，不崩溃、不读到半成品。

### 5.4 与 `sceneMutex_` 的关系

- 逻辑线程在 `Engine::update` 持锁期间读写 `AnimatorProp` 与引擎侧动画状态；脚本对动画字段的修改也在该锁内。
- 渲染线程在 `render()` 持锁阶段把所有需要的 palette 复制成 `RenderItem` 自己的快照，释放锁后只使用快照与 `GpuMesh` 中不变的 palette 数据。
- 每帧 palette 缓冲在等待当前槽位 fence 之后写入，因此不会覆盖仍在 GPU 上使用的上一帧数据（双缓冲与现有相机/光照 UBO 相同）。

## 6. 姿态求值

每个逻辑步对每个动画器执行一次（暂停也求值，保证渲染总有最新姿态）：

```text
1. 解析/切换 clip，执行待处理命令，推进时间、处理循环或播完（见 §5）。
2. 初始化局部姿态：
     localT[i] = bones[i].bindPose.translate
     localR[i] = bones[i].bindPose.rotate
     localS[i] = bones[i].bindPose.scale
3. 对当前 clip 的每个通道，按 time 采样并覆盖对应骨骼的对应分量。
   没有通道的 (bone, path) 保留绑定局部值。
4. 按骨骼顺序（父先于子）计算世界矩阵：
     world[i] = (parent >= 0 ? world[parent] : I) * composeTRS(localT, localR, localS)
5. 蒙皮矩阵表：
     palette[i] = world[i] * mat4(bones[i].inverseBind)
     若 restBone >= 0：palette[restBone] = I（不被 clip 覆盖，也不参与上述世界链）
6. 保存为新的 palette 快照（float 矩阵，列主序）。
```

采样规则（`t` 夹在首尾关键帧之间；在范围之外取首/尾关键帧的值）：

- **Step**：取区间起点关键帧的值；
- **Linear**：平移/缩放逐分量线性插值；旋转用四元数最短弧 `slerp`（点积为负时先翻转第二个四元数），结果归一化；
- 关键帧查找用二分（`upper_bound(times, t) - 1`）；同一 clip 的通道数量通常为骨骼数 × 1~3，逐通道查找足够。
- 当前时间用 `double` 夹在首尾关键帧时间之间，二分查找也必须以 `double` 与关键帧的 `float` 时间比较（自定义比较器），不能先把时间窄化成 `float` 再查：时间略小于结尾但舍入到结尾 float 时，查找会落到 `end()` 并把后继索引推到关键帧数组之外。查找结果仍落在首/尾之外时退回最近关键帧。
- 合成顺序固定为 `T * R * S`；四元数先归一化，避免导入数据中的数值漂移。
- 整个求值只依赖 `Skeleton`、`AnimationClip` 和运行态，不访问渲染器；可以放进独立内部模块 `src/engine/animation/AnimationRuntime.*` 并做无窗口单测。
- 复杂度：每个动画器每步 `O(骨骼数 + 通道数 · log 关键帧数)`；光栅化的逐顶点蒙皮在 GPU 上完成，光线追踪的逐顶点蒙皮只在光追模式下发生。

## 7. 导入与数据加载

### 7.1 Assimp 路径（glTF/GLB、FBX、PMX/PMD 等）

`Mesh::loadModel` 对非 `.egm` 文件继续走 Assimp，但在拼装 `Mesh` 时增加骨骼分支：

1. **识别蒙皮**：`aiMesh::mNumBones > 0` 的网格为蒙皮网格，其余仍按现有方式处理。
2. **建立骨骼森林**：
   - 收集所有蒙皮网格引用的 `aiBone` 名称对应的节点；把这些节点及其到场景根的祖先节点纳入骨骼集合（祖先节点可能只是 Armature/Root，也算骨骼，可被动画驱动）。按 DFS 先父后子排序，得到 `parent < 自身下标` 的数组。
   - 非关节的祖先节点也需要有逆绑定矩阵（供 palette 完整；它们一般没有权重引用）：取绑定世界矩阵的逆。对真正被权重引用的关节骨骼，优先取 `aiBone::mOffsetMatrix`。
   - 多套骨架、多个蒙皮网格合并进同一个 `Skeleton`；不假设只有一根根骨骼。
3. **蒙皮顶点不烘焙节点变换**：按 §4 的坐标约定把顶点/骨骼/逆绑定归一化到模型空间。非蒙皮网格继续使用现有 `appendNode` 的展平逻辑。追加顶点时记录顶点起点，供权重下标重映射。
4. **权重**：对每个蒙皮网格的每个局部顶点收集所有 `aiBone` 贡献（`mWeights` 的 `mVertexId`/`mWeight`）；丢弃非正或非有限权重，同一骨骼的重复贡献先合并，**保留全部剩余影响，不截断**；按权重降序、骨骼下标升序整理后重新归一化；权重和为 0 的顶点标记为无有效权重。最终写成与全局顶点对齐的 CSR：`influenceOffsets` + `influences`。
5. **静止骨骼**：如果同一 `Mesh` 中存在无有效权重的顶点（包括同文件里追加的非蒙皮网格顶点），追加一根 `restBone`：根、`bindPose` 与 `inverseBind` 为单位阵，并把无权重顶点指向它、权重设为 1。骨骼数量不设引擎上限，不为任何阈值截断或拒绝。没有被任何权重使用且没有 clip 驱动的孤立部分不自动做刚体跟随（超出 v1 范围）。
6. **动画片段**：
   - 遍历 `scene->mAnimations`；名称取 `aiAnimation::mName`，为空时命名为 `Clip<index>`；加载完成后按 §4 去重。
   - 只处理目标节点在骨骼集合内的平移/旋转/缩放通道；目标不在集合内的节点动画（包括非蒙皮网格、灯光、摄像机等）忽略，并按模型汇总告警一次。
   - 时间换算为秒：`t = keyTime / ticksPerSecond`（`ticksPerSecond <= 0` 时按 1 处理）；排序、丢弃负时间、合并重复时间（保留后出现的值）。
   - 旋转关键帧归一化；插值按通道统一存为 Step 或 Linear（`aiAnimInterpolation_Step` → Step，其余 → Linear）。同一通道出现混合插值标记时降为 Linear 并告警一次；三次样条的切线已被 Assimp 丢弃，同样按 Linear 并告警一次，不声称还原源曲线。
   - `duration` 取所有通道最后一个关键帧时间的最大值；没有可用通道的片段丢弃。
7. **收尾**：`revision++`；没有骨骼与动画的模型保持与当前完全相同的静态数据布局。

已知限制（会写入告警）：

- 纯刚体节点动画（没有蒙皮权重、只靠节点变换驱动的网格）不播放；
- morph/权重动画通道忽略；
- 带剪切或不可分解矩阵的节点变换按 TRS 近似（v1 的局部姿态只存 TRS）。
- Assimp 5.4.3 的 glTF2 导入器在生成关键帧时不保留 sampler 的 `STEP` 标记，且丢弃 `CUBICSPLINE` 切线；经 Assimp 路径的 glTF 动画按 Linear 处理。要保真需后续用 cgltf 直接读取动画采样器。

### 7.2 `.egm` 路径

`.egm` 当前只存几何、材质、纹理和节点层级，加载时把节点层级展平。骨骼/动画作为**可选扩展**加入，原则是旧文件行为完全不变，新文件在同一容器中扩展：

- 容器头 minor version 从 0 升到 1（旧加载器只看 major，能解析几何并忽略未知块；旧加载器不会播放动画，也不保证蒙皮节点的姿态正确）；
- 新的可选数据块 `SKEL`（骨骼、父下标、绑定 TRS、逆绑定矩阵、名称表）与 `ANIM`（片段、通道、关键帧时间/值）；
- `GEOM` 增加可选属性语义 `JOINTS_0` / `WEIGHTS_0`，`META` 的网格布局用可选字段指明蒙皮与逆绑定来源；
- 带蒙皮的节点实例不再烘焙节点变换；无扩展块时路径与当前完全一致；
- `tools/egm_pack.py` 增加写入支持与 `--info` 的骨骼/动画摘要；不要求把 glTF/FBX 强制转成 `.egm`。

`.egm` 的骨骼化排在里程碑后段；在此之前，动画模型通过 Assimp 路径加载已经足够支撑引擎、编辑器预览和生成工程。

### 7.3 材质参数读取（Assimp 路径）

模型读取器按以下优先级填充 `MeshMaterial`，避免把 PBR/MMD 材质全部落到默认粗糙度 0.5：

- **基础色与不透明度**：优先 `AI_MATKEY_BASE_COLOR`（RGBA，带 alpha）；否则读 `COLOR_DIFFUSE`。只有漫反射属性不含 alpha（例如 MMD 的 `aiColor3D`）时才乘 `AI_MATKEY_OPACITY`，避免 glTF 的 `baseColorFactor.a` 被平方。
- **alpha 模式**：有 glTF 的 `alphaMode` 时，`BLEND` → `Blend`，`MASK` → `Opaque` + `alphaCutoff`，`OPAQUE` → `Opaque`、alpha 置 1、cutoff 置 0。非 glTF 在 opacity < 1 时使用 `Blend`，否则 `Opaque`（保留默认 0.5 cutoff 供贴图 alpha 裁切）。
- **metallic**：读取 `AI_MATKEY_METALLIC_FACTOR`，缺省 0。
- **roughness**：依次使用 `AI_MATKEY_ROUGHNESS_FACTOR` → `1 - AI_MATKEY_GLOSSINESS_FACTOR` → 由 `AI_MATKEY_SHININESS` 指数换算：`roughness = (2 / (n + 2))^(1/4)`（引擎 shader 会把 roughness 平方成 GGX alpha）。MMD/PMX 没有粗糙度或指数，只有 `AI_MATKEY_SHININESS_STRENGTH`（PMX 的 specularity）：specular 颜色为黑时视为无高光、roughness = 1；否则用同一公式按强度换算。所有格式都没有参数时才回落到 0.5。
- **reflectionColor**：有 `AI_MATKEY_COLOR_SPECULAR` 时使用它；否则按金属工作流取 `mix(0.04, baseColor, metallic)` 作为 F0。
- **法线强度 / IOR**：读取 glTF 法线贴图的 `$tex.scale` 与 `AI_MATKEY_REFRACTI`。
- **ORM 贴图**：优先取 `aiTextureType_DIFFUSE_ROUGHNESS` / `METALNESS`（glTF 的 metallicRoughness 图，G=roughness、B=metallic）；没有时退回 `aiTextureType_LIGHTMAP`。若 glTF 的 occlusion 与 metallicRoughness 是两张不同贴图，v1 只使用 metallicRoughness，暂不合并 R 通道。
- `.pbr` sidecar 在以上读取之后覆盖同名材质，行为不变。

## 8. 渲染

### 8.1 共享的蒙皮定义

- palette 中每项为 `mat4`（64 字节，列主序），下标与 `Skeleton::bones` 一致；`restBone` 项恒为单位阵。
- 顶点 `v` 的混合矩阵：`M_v = Σ_j w_j · palette[bone_j]`。
- 位置：`p' = M_v · vec4(p, 1)`；法线：`n' = normalize(mat3(M_v) · n)`，之后再乘物体 `model` 的法线矩阵。GPU 与 CPU 使用完全相同的公式。
- 法线使用混合矩阵的左上 3×3 而非逆 transpose。对刚体变换和等比缩放是精确的，对非均匀骨骼缩放是近似；v1 接受，后续可在 palette 旁增加法线矩阵或改用双四元数。
- 顶点权重已在加载时归一化，shader 不再归一化权重；`restBone` 对应合法的单位矩阵项。
- palette 项数等于骨骼数（含 `restBone`），不设固定上限；每个蒙皮物体在每帧 palette 缓冲中的大小按实际骨骼数计算（`骨骼数 * 64` 字节）。只受 Vulkan 设备的 `maxStorageBufferRange` 与可用显存限制，超出时给出明确错误而不是截断。

### 8.2 光栅化路径

**几何与 GPU 缓冲**

- `GpuMesh` 保留原有 `Vertex` 缓冲（位置/法线/UV，32 字节）。带骨骼的网格额外创建两个缓冲：

  | 顶点输入绑定 | 内容 | 步长 | 属性 location |
  | --- | --- | --- | --- |
  | binding 0 | `Vertex`：position / normal / uv | 32 | 0、1、2（现有） |
  | binding 1 | 每顶点影响范围 `uvec2(first, count)` | 8 | 3（`R32G32_UINT`） |

  - 范围缓冲由 `Mesh::influenceOffsets` 转换而来（`first = offset[v]`、`count = offset[v+1] - offset[v]`）。
  - 全部影响项上传为独立 SSBO：`GpuInfluence { uint32_t bone; float weight; }`（8 字节），由 `Mesh::influences` 直接构造；绑在 `set=1, binding=1`。
  - 绑定 1 和影响 SSBO 只在蒙皮管线中使用，静态管线和静态顶点布局不变。影响数量不在顶点属性里表达，因此没有 4 个之类的截断。
- `GpuMesh` 同时缓存 `restPalette`（由绑定局部 TRS 按 §6 求得）以及上述两个缓冲句柄；`ensureMesh` 懒创建。

**管线变体**

- 每个支持蒙皮的 shader 额外创建 3 个光栅管线：不透明、透明背面、透明正面（与现有 3 个变体对应）。它们使用同一套 push constant 和渲染通道，但使用蒙皮管线布局（`set=0` 原布局 + `set=1` 蒙皮布局）与蒙皮顶点输入（binding 0 + binding 1，属性 0..3）。
- 没有蒙皮能力的 shader 仍只有原来的 3 个静态管线。
- OIT 路径目前固定使用默认 shader（`mesh.vert.spv` + `mesh_oit.frag.spv`）。增加默认的蒙皮 OIT 管线（`mesh_skin.vert.spv` + `mesh_oit.frag.spv`）；透明子网格根据 `RenderItem::skinned` 选择静态或蒙皮 OIT 管线。
- 绘制分组从 `shaderIndex` 扩展为 `(shaderIndex, skinned)`；切换时绑定对应管线。每个蒙皮物体还需要在 `set=1` 绑定自己的蒙皮描述符集（见下）。

**描述符布局（新增 set 1）**

现有 `set = 0` 完全不动（相机动态 UBO、光照、纹理）。新增只给蒙皮管线使用的 `set = 1`：

| binding | 类型 | 阶段 | 内容 |
| --- | --- | --- | --- |
| 0（新） | `STORAGE_BUFFER` | 顶点 | 当前物体的 palette，`mat4 boneMatrices[]`，大小随骨骼数变化 |
| 1（新） | `STORAGE_BUFFER` | 顶点 | 当前物体的全部顶点影响，`GpuInfluence influences[]` |

- `set=1` 不使用动态偏移：每个蒙皮物体每帧分配一个描述符集，`binding 0` 的 `VkDescriptorBufferInfo.offset` 指向该物体在当前帧 palette 缓冲中的区域、`range = boneCount * 64`，`binding 1` 绑定该物体的影响 SSBO（`range = influenceCount * 8`）。因此不存在固定 palette 区间，也不需要占位槽。
- 当前帧的每个 `RenderItem::skinned == true` 物体分配一个 palette 区域，按 `minStorageBufferOffsetAlignment` 向上对齐后顺序紧凑排列；帧缓冲按需增长（`vkDeviceWaitIdle` 后重建该帧缓冲），不设固定槽数。
- 蒙皮描述符集来自每帧槽自己的描述符池：等待当前槽位 fence 后重置该池，按当前蒙皮物体数量分配并写入描述符，录制命令时使用；下一帧覆盖前不会再有命令引用这些集合。池容量不足时按需扩容（重建池）。
- 描述符范围只受 Vulkan `maxStorageBufferRange` 限制；如果某个骨骼数组的 palette 字节数超过设备上限，报明确的渲染错误，不截断骨骼或权重。

**shader 配置与默认 shader**

- `ShaderConfig` 增加可选的 `skinVertex` 与 `skinFragment`：

  ```json
  {
      "vertex": "mesh.vert.spv",
      "fragment": "mesh.frag.spv",
      "skinVertex": "mesh_skin.vert.spv"
  }
  ```

  `skinFragment` 省略时沿用 `fragment`；`skinVertex` 非空即表示支持蒙皮。现有字符串键值解析器可以原样解析。配置了 `skinVertex` 但文件缺失时告警并禁用该 shader 的蒙皮能力；`save/toJson` 要往返保留这些字段。
- 自定义蒙皮 shader 契约：顶点输入在 location 3（`uvec2 inInfluenceRange`，来自 binding 1）；`set=1, binding=0` 是 palette SSBO，`set=1, binding=1` 是影响 SSBO；push constant 语义不变；`skinFragment` 的输出接口与静态片元一致。编辑器校验对“蒙皮网格 + 无 `skinVertex` 的 shader”给警告。
- 默认 `assets/shaders/src/mesh.vert` 增加 `SKINNING` 条件编译；默认 `assets/shaders/mesh.json` 增加 `"skinVertex": "mesh_skin.vert.spv"`。CMake 增加用 `-DSKINNING=1` 从同一 `mesh.vert` 编译 `mesh_skin.vert.spv` 的输出；SDK 默认资产模板同步带上。片元 shader 不用改（它只消费 `fragNormal/fragWorldPosition/fragTexCoord`）。

  顶点 shader 的关键部分：

  ```glsl
  #ifdef SKINNING
  layout(location = 3) in uvec2 inInfluenceRange;

  layout(std430, set = 1, binding = 0) readonly buffer SkinPalette {
      mat4 boneMatrices[];
  } skinPalette;

  struct GpuInfluence {
      uint bone;
      float weight;
  };

  layout(std430, set = 1, binding = 1) readonly buffer SkinInfluences {
      GpuInfluence influences[];
  } skinInfluences;
  #endif

  // main 内：
  vec4 modelPosition = vec4(inPosition, 1.0);
  vec3 modelNormal = inNormal;
  #ifdef SKINNING
  mat4 skinMatrix = mat4(0.0);
  uint first = inInfluenceRange.x;
  uint count = inInfluenceRange.y;
  for(uint index = 0; index < count; ++index){
      GpuInfluence influence = skinInfluences.influences[first + index];
      skinMatrix += influence.weight * skinPalette.boneMatrices[influence.bone];
  }
  modelPosition = skinMatrix * modelPosition;
  modelNormal = mat3(skinMatrix) * modelNormal;
  #endif

  vec4 worldPosition = object.model * modelPosition;
  gl_Position = camera.viewProjection * worldPosition;
  fragWorldPosition = worldPosition.xyz;
  fragNormal = mat3(transpose(inverse(object.model))) * modelNormal;
  fragTexCoord = inTexCoord;
  ```

**RenderItem 与选路**

```cpp
struct RenderItem {
    // ... 现有字段 ...
    bool skinned = false;                 // 实际是否走蒙皮
    std::vector<glm::mat4> skinPalette;   // 锁内复制的快照；未蒙皮时为空
};
```

- `skinned = gpuMesh 有骨骼/影响数据 && 该 shader 有蒙皮能力`；
- palette 来源优先级：当前 `Mesh::revision` 对应的动画器 palette（若已求值）→ 否则 `GpuMesh::restPalette`（无 `AnimatorProp`、尚未执行首个逻辑步、clip 为空或缺失时）；
- 对没有蒙皮能力但网格带骨骼的情况：警告一次，按原来的静态管线与绑定姿态顶点绘制，`skinned = false`；光线追踪分支也按该标记使用静止姿态，保持两条路径一致。动画器仍在后台推进，`AnimatorProp` 的状态查询不受影响；
- 带骨骼但 shader 支持蒙皮时，即使没有 `AnimatorProp` 也走蒙皮管线（palette 为静止姿态），保证“静止姿态并非单位矩阵”的资产也显示正确。

**绘制流程**

- 相机切换时用现有 `pipelineLayout_` 以单一动态偏移绑定 `set=0` 描述符集一次，静态绘制完全沿用现状；
- 蒙皮绘制前：切换到蒙皮管线（若 `(shaderIndex, skinned)` 变化），以 `skinnedPipelineLayout_` 在 `set=1` 绑定该物体的蒙皮描述符集（`set=0` 沿用相机的绑定，其布局相同即可兼容），绑定范围缓冲到 binding 1，按 push constant 和索引绘制该物体的所有子网格；管线布局的切换不影响已经绑定的 `set=0`；
- OIT 透明阶段同理：每个透明物体按 `skinned` 选择默认 OIT 静态/蒙皮管线；蒙皮时在 `set=1` 绑定自己的蒙皮描述符集并绑定范围缓冲；
- 颜色/透明/材质等其余绘制逻辑不变。

### 8.3 光线追踪路径

- 每帧 `buildRayTracingScene(items)` 仍在 `sceneMutex_` 内执行；光线追踪使用 CPU 蒙皮，不需要 `rt.comp` 或 `RtTriangle`/`RtMaterial` 布局变化。
- 对 `item.skinned == true` 的三角形角点，用 `item.skinPalette` 按 §8.1 的公式先得到模型空间位置/法线，再乘 `item.model` 及物体法线矩阵；未蒙皮物体走现有逻辑。
- 材质参数与贴图索引不变；CPU 蒙皮后的法线与 GPU 顶点 shader 采用同一个 `mat3(M_v) * n` 约定并归一化。
- 没有顶点法线的蒙皮网格，在计算完蒙皮后的位置后照旧用面法线补齐。
- 多相机/Canvas 共享同一份 `items` 与 palette 快照，CPU 蒙皮每个物体每帧只做一次。
- `item.skinned` 为 false 时（例如自定义 shader 缺 `skinVertex`），光线追踪同样使用绑定姿态，和光栅化回退一致。

### 8.4 帧生命周期与线程时序

1. `Engine::update(dt)`（逻辑线程，持 `sceneMutex_`）：脚本更新 → `stepAnimator` 更新运行态和 palette 快照。
2. `Engine::render()`（渲染线程）：持锁执行 `onRender`、收集 3D `RenderItem`（复制 palette 快照、判定 `skinned`）、`ensureMesh`；若开启光线追踪则重建 CPU 场景；释放锁。
3. 确保相机 UBO 容量（现有逻辑）；必要时 `vkDeviceWaitIdle` 并重建帧缓冲/描述符池/描述符集。蒙皮 palette 缓冲与每帧蒙皮描述符池各自按需扩容，不改变 `set=0` 资源。
4. 等待当前帧槽 fence、获取 swapchain 图像；写入当前帧相机/光照 UBO。
5. 对当前帧的蒙皮物体按顺序计算 palette 区域偏移并写入 palette 缓冲；重置当前帧的蒙皮描述符池，分配并写入每个物体的 `set=1` 描述符集（palette 区域 + 影响 SSBO）。没有蒙皮物体时跳过这一步。
6. 录制并提交命令缓冲（光栅化或光线追踪）。

每帧槽位的 palette 缓冲和蒙皮描述符集都在对应 fence 之前不会被复用；逻辑线程与渲染线程不共享可变的 `AnimatorProp`/palette 内存。静态场景不分配 palette 区域，也不使用 `set=1`，现有静态绘制路径零改动。

## 9. 代码落点

| 文件 | 改动 |
| --- | --- |
| `src/engine/objects/properties/Skeleton.hpp`（新） | `Bone / VertexInfluence / AnimationPath / AnimationInterpolation / AnimationChannel / AnimationClip / Skeleton` |
| `src/engine/objects/properties/AnimatorProp.hpp`（新，可能配 `.cpp`） | §5.1 的公共接口、控制方法、运行态只读访问 |
| `src/engine/animation/AnimationRuntime.hpp/.cpp`（新，内部） | 采样（Step/Linear）、clip 查找、运行态推进、姿态求值、绑定世界矩阵与 `restPalette`、`blendSkinMatrix` 等 CPU 共享函数 |
| `src/engine/objects/properties/Mesh.hpp` | `skeleton / clips / influenceOffsets / influences / revision` |
| `src/engine/objects/properties/Mesh.cpp` | `loadObj` 清空动画数据并递增 revision；任何几何替换保持不变量 |
| `src/engine/objects/ModelLoader.cpp` | Assimp 骨骼森林、权重/影响、clip 提取；蒙皮网格跳过节点展平；`restBone`；revision |
| `src/engine/objects/EgmModel.cpp` | 可选的 `SKEL`/`ANIM` 块、`JOINTS_0`/`WEIGHTS_0` 属性、蒙皮节点不展平 |
| `src/engine/Engine.cpp` | `updateObjectsRecursive` 中的 `stepAnimator`；shader JSON 的 `skinVertex/skinFragment`；蒙皮管线布局（`set=0` + `set=1`）与 OIT 蒙皮管线；`set=1` 布局/每帧描述符池/描述符写入；每帧 palette 缓冲与容量增长；`ensureMesh` 的范围缓冲、影响 SSBO 与 `restPalette`；`collectRenderItems` 快照与选路；`recordCommandBuffer` / `recordOitPass` 的蒙皮描述符与 binding 1 绑定；`buildRayTracingScene` 的 CPU 蒙皮；清理路径 |
| `src/engine/Engine.hpp` | 不需要改公共签名（新增头由生成类直接包含） |
| `assets/shaders/src/mesh.vert`、`assets/shaders/mesh.json`、`CMakeLists.txt` | `SKINNING` 顶点变体、默认配置增加 `skinVertex`、`mesh_skin.vert.spv` 构建规则与资产 |
| `tools/egm_pack.py` | `SKEL`/`ANIM` 写入与信息输出（后段） |
| SDK/编辑器（后续） | SDK 头文件打包 `Skeleton.hpp`/`AnimatorProp.hpp`；预览对象带 `AnimatorProp`；Inspector 读取 `Mesh::skeleton` 与 `clips`；导入校验警告；默认 shader 模板带蒙皮变体 |

新增公共类型需要按 SDK 共享库计划导出（`ENGINEG_API` 等工作在 SDK 落地时一并处理）。

## 10. 校验、错误与限制

| 情况 | 处理 |
| --- | --- |
| 骨骼父下标越界/成环、父下标不小于自身下标 | 加载失败（`std::runtime_error`） |
| 骨骼数/影响数很大 | 不设引擎上限、不截断；若超过 Vulkan 设备的描述符范围或显存能力，加载与渲染给出明确错误 |
| 通道骨骼下标越界（文件数据） | `.egm` 视为文件错误；导入器产生的数据在加载阶段过滤/告警 |
| 通道 `times` 为空、非递增或含负值 | 导入时排序/丢弃/合并并告警；`.egm` 校验失败 |
| 权重非有限、负值或全为 0 | 过滤非法权重；没有有效权重的顶点绑定 `restBone`；权重重新归一化 |
| 每顶点影响数量任意 | 同骨骼贡献合并后全部保留并归一化，不告警截断 |
| 重复 clip 名 | 追加 `#2`、`#3`…，告警 |
| 没有可用通道的 clip | 丢弃，告警 |
| `AnimatorProp` 没有 `MeshProp` | 运行时告警一次，跳过 |
| 网格没有骨骼/动画但物体有 `AnimatorProp` | 动画器告警一次并按静止处理；不影响静态绘制 |
| `clip` 不存在 | 警告一次，显示静止姿态；改到有效名称后恢复 |
| 蒙皮网格使用不含 `skinVertex` 的 shader | 警告一次；静态绑定姿态回退；编辑器校验警告 |
| 绑定世界矩阵 × 逆绑定与单位阵偏差大 | 诊断告警；不修改数据，继续使用给定矩阵 |
| 逻辑线程尚未推进时先渲染 | 使用静止姿态 palette；不读未完成数据 |
| 模型无骨骼/动画 | 不创建 `skeleton/influences/clips`，静态路径与当前行为一致 |

性能边界：palette 与影响表按实际数据量线性占用 GPU 缓冲；每顶点的影响循环次数等于该顶点的实际影响数，CPU 求值只与骨骼数和通道数有关。影响特别多或骨骼特别多时会自然变慢，但不会丢失权重或被拒绝。

## 11. 测试与验收

### 11.1 无窗口数学/状态测试

可建立不创建窗口的 `animation_tests` 目标（链接 `engineg` 与 glm，不启动 Vulkan）：

- 绑定姿态：一致的资产下 `restPalette` 为单位阵；有偏差的资产按公式输出一致结果；
- 两层骨骼链旋转已知角度，验证世界矩阵、palette 与加权后的顶点位置/法线；
- 采样：Step、Linear、四元数 slerp 的最短弧与关键帧端点夹取；缺通道时保留绑定局部值；
- 播放：循环正/循环负时间、非循环正向播完、非循环反向播放、`speed = 0`、`duration = 0`；
- 控制：`autoplay`、`clip` 直接改名字、`play(name)`、`pause`、`stop`、`seek`，以及同一帧多条命令的覆盖顺序；
- 数据：任意数量权重合并与归一化（含 8 个以上影响不被截断）、大量骨骼（含 1024 根以上）的 CSR 与 palette、无权重顶点落到 `restBone`、`revision` 变化导致重新绑定；
- 加载器：带 2 根骨骼与 clip 的小型 glTF/GLB、无权重网格混合、多骨架、缺 shader 能力等场景。

### 11.2 渲染与集成验收

- 默认 shader 下 glTF 角色：静止姿态、自动播放、循环、变速、暂停、倒放、`seek` 均正确；
- 在 `onUpdate` 中切换 clip，当帧生效；在 `onReversedUpdate` 中切换，下一帧生效；
- 透明蒙皮网格经 OIT 路径仍受 palette 驱动；
- 同一场景开启/关闭相机 `rayTracing`：光栅化与光线追踪的蒙皮轮廓、姿态一致；
- 多个相机/Canvas 绑定同一角色：只求值一次、各视角一致；
- 自定义 shader：含 `skinVertex` 时动画正常；不含时静态绑定姿态回退且只有一次警告；
- 编辑器预览（后续）：场景预览使用 SDK 默认蒙皮 shader，Inspector 能列出模型 clip 并即时预览选择；
- 并发：逻辑线程持续 `update`、渲染线程持续 `render`，无数据竞争与验证层错误。

验收标准：带骨骼动画的模型可直接导入、生成、编译并运行；无需脚本参与动画求值；脚本只靠 `AnimatorProp` 的字段和方法控制播放；`src/test` 样例与现有静态模型行为不回归。

## 12. 实施里程碑、风险与待确认

### 12.1 里程碑

1. **M1 数据与 CPU 求值**：`Skeleton.hpp`、`AnimatorProp`、`AnimationRuntime`、`Mesh` 扩展、Assimp 加载（骨骼/权重/clip）、`Engine::update` 推进与无窗口测试。此阶段可只验证 palette 数值，不改渲染。
2. **M2 光栅化蒙皮**：范围缓冲、影响 SSBO、`set=1` 蒙皮描述符、每帧 palette 缓冲、默认 `mesh.vert` 蒙皮变体与 OIT 蒙皮；完成带蒙皮模型的可见播放与回退告警。
3. **M3 光线追踪与稳定性**：`buildRayTracingScene` 的 CPU 蒙皮、光栅/光追一致性验证、容量增长、清理路径；接入默认资产与样例。
4. **M4 生态接入**：`.egm` 的 `SKEL/ANIM` 与 `egm_pack.py`、SDK 头文件与编辑器预览/校验（依赖编辑器本身的实现进度）。

### 12.2 风险与缓解

- **不同导出器的绑定空间差异**：glTF/FBX/PMX 对蒙皮顶点、骨骼和逆绑定的空间约定不完全相同。缓解：加载时明确归一化到模型空间；加入绑定一致性诊断和至少两种格式的样例测试。
- **蒙皮管线与描述符布局的验证层错误**：`set=0` 不变，新增 `set=1` 与第二个管线布局；每个蒙皮物体的描述符范围/偏移、每帧描述符池重置和 palette 缓冲双缓冲都必须正确。缓解：实现时保持静态路径零改动，用带 validation layer 的光栅/OIT/光追场景覆盖。
- **CPU/GPU 结果偏差**：法线约定、矩阵列主序、权重归一化、世界矩阵顺序都可能导致两条路径不一致。缓解：共用一套测试骨架与数值，在无窗口测试里固定公式，并用光追对照截图/数值检查。
- **自定义 shader 兼容性**：现有工程的 shader 没有蒙皮能力时只能静态回退。缓解：编辑器生成/校验提示，文档明确 `skinVertex` 契约与输入布局。
- **性能**：光追路径逐帧 CPU 蒙皮成本与面数线性增长；逻辑线程每帧重新采样。v1 接受，必要时后续缓存静止/暂停时的采样结果，或将 palette 求值移到专用线程（不改数据契约）。

### 12.3 待确认

1. 后续是否值得直接用 cgltf 读取 glTF 的 CUBICSPLINE 采样器以保留切线；v1 通过 Assimp 只支持 Step/Linear。
2. 自定义 shader 的能力声明是否接受 `skinVertex`/`skinFragment` 这两个字符串键；还是希望改为嵌套对象并扩展 JSON 解析器。
3. `.egm` 骨骼化的时间点（M4）是否与编辑器导入流程一致；v1 是否只需保证 Assimp 路径可用。
4. “非蒙皮刚体节点跟随骨骼”与根运动提取是否列入下一版（当前明确不做）。
