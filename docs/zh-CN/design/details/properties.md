# EngineG 属性与物品

> 语言：简体中文 · [English (United States)](../../../en-US/design/details/properties.md)
> 更新：2026-12-30
> 相关文档：[开发计划](../plan.md) · [项目结构设计](project-structure.md) · [项目属性与引擎组成](project-properties.md) · [代码生成规范](codegen-spec.md) · [物体、属性与脚本编辑](object-property-script-editing.md) · [编辑器设计](editor.md)

## 概述

属性与物品定义物体的固有字段与可选属性组件（`props`），包括字段、组合与序列化规则，并记录后续计划加入的属性与物品类型。除碰撞箱、SVG 和文字外，扩展设计还包括 2D 图像、Live2D、Spine、视频、粒子和世界空间文字。项目级引擎属性另行定义于[项目属性与引擎组成](project-properties.md)。

## 设计细节

- 物体由固有字段 `transform` / `transform2D`、`behavior` 脚本列表与可选 `props` 属性组件组成。
- 物体没有 `kind`；能力由 `props` 的键集合决定，同一个物体可以拥有多个属性组件。
- `props` 随 `Objects/<id>.json` 保存；3D 与 2D 物体使用各自的属性组件集合。
- 检视器、项目数据校验与代码生成使用同一属性字段模型。

### 1. 固有字段

| 字段 | 世界 | C++ 属性 | 内容 |
| --- | --- | --- | --- |
| `transform` | 3D | `TransformProp` | `translate`、`rotate`（四元数 `[x,y,z,w]`）、`scale` |
| `transform2D` | 2D | `Transform2DProp` | `position`（归一化 `[x,y,z]`，z 为渲染顺序）、`width`、`height`（归一化） |
| `hidden` | 3D / 2D | `BasicObject::hidden` / `BasicObject2D::hidden` | 物体基类上的内置 bool；普通隐藏物体及其子树跳过更新与渲染；隐藏相机是例外，仍输出全透明相机图像（见[渲染与相机设置](rendering-camera.md)）。不是可移除的 `props` 组件。 |

- `transform`/`transform2D` 不作为 `props` 键保存。
- `hidden` 是保存在对象顶层字段中的基类内置字段，不写入 `props`，不可解挂。普通对象隐藏后跳过更新与渲染；相机对象隐藏后不渲染场景，但其相机视图仍以全透明图像输出到后处理管线。
- `behavior` 是脚本路径数组，按顺序调用；规则见[脚本设计](script.md)。

### 2. 可选属性组件

| props 键 | 世界 | C++ 属性 | 字段与要点 |
| --- | --- | --- | --- |
| `mesh` | 3D | `MeshProp` | `source`（相对 `Assets/Models/`）、`color` |
| `shader` | 3D | `ShaderProp` | `config`（相对 `Assets/Shaders/`） |
| `camera` | 3D | `CameraProp` | `fov`、`near`、`far`、`rayTracing`、`rayTracingSupersampling`、`raytracingShader`、`skyboxMode`、`skybox`、`skyboxTime`、`skyboxVariant`、`clearColor` |
| `light` | 3D | `LightProp` | `type`、`color`、`intensity`、`range` |
| `graphicPipeInput` | 3D | `GraphicPipeInputProp` | `pipe`（管线 id） |
| `animator` | 3D | `AnimatorProp` | `clip`、`speed`、`loop`、`autoplay` |
| `rect` | 2D | `Rect2DProp` | `color` |
| `canvas` | 2D | `CanvasProp` | `pipe`（管线 id） |

- `mesh.source` 支持 `.egm` 以及 glTF/GLB、FBX、OBJ、PMX/PMD 等 Assimp 路径格式；骨骼、蒙皮与动画设计见[骨骼动画系统设计](skeletal-animation.md)。
- `animator.clip` 为空表示静止姿态；非空 clip 对应模型内嵌的动画片段；`speed` 为 float（负值倒放，0 不推进），`loop`/`autoplay` 为 bool；默认值为 `""`、`1.0`、`true`、`true`。
- 相机的 `rayTracingSupersampling` 是正整数；`raytracingShader` 为空时使用内置 `rt.comp`，否则指向 `Assets/Shaders/` 下声明 `shader` 计算 SPV 的 JSON。该 shader 使用与 `rt.comp` 相同的描述符集、push constant 和 `resultImage` 输出约定，超采样从 `counts.z` 读取。
- 相机 `skybox` 相对 `Assets/Skyboxes/`；天空盒字段与模式见[天空盒与相机背景设计](skybox.md)。
- 光栅化使用物体的 `shader`；光线追踪使用相机的 `raytracingShader`（为空则使用内置 `rt.comp.spv`）。
- `graphicPipeInput.pipe`（相机）与 `canvas.pipe`（画布）引用 `engine.json.pipes[].id`；每个相机/画布最多一个图像管线，每个图像管线最多被一个相机和一个画布引用。
- 相机与录音器的音视频导出配置集拆分见[音视频导出](audio-video-export.md)；当前相机配置为单套字段。
- 音频属性组件（`audioEmitter`、`audioSource2D`、`recorder`、`acoustic`）的设计见[音频系统](audio.md)。

### 3. 组合与校验

- 3D 与 2D 物体分别使用各自世界的属性键集合；未知键或世界不匹配会被拒绝。
- 属性组件可以组合；`animator` 通常与 `mesh` 一起使用，`mesh` 通常需要 `shader`，`graphicPipeInput` 配合 `camera`；生成器会对无效组合给出警告。
- 具体组合的基类生成顺序与校验规则见[代码生成规范](codegen-spec.md)；属性编辑、预设与检视器见[物体、属性与脚本编辑](object-property-script-editing.md)。

### 4. 扩展属性设计

以下属性把可渲染内容扩展到 2D 图像、Live2D、Spine、视频、粒子和世界空间文字。`sprite`、`svg`、`video`、3D/2D 粒子以及内置 `hidden` 位于 `0.1.0` 基线实现中；普通文字和 `text3D` 位于当前 `0.1.1` 实现中，碰撞箱与 LaTeX/HTML 文字计划在 `0.1.3` 交付，Live2D 和 Spine 计划在 `0.1.4` 交付。它们仍遵守“物体没有 `kind`、能力由 `props` 键集合决定”的规则；持久化字段写入 `props`，播放时间和活动粒子数等运行态不写回 `Objects/`。

| props 键 | 世界 | C++ 属性 | 用途 |
| --- | --- | --- | --- |
| `sprite` | 2D | `SpriteProp` | 带可选 UV 子矩形、染色和过滤模式的 2D 图像。 |
| `text` | 2D | `TextProp` | 使用共享文字排版在物体的 2D 矩形内绘制 UTF-8 文本。 |
| `svg` | 2D | `SvgProp` | 栅格化后拉伸到 2D 矩形并带颜色染色的 SVG 图像。 |
| `live2d` | 2D | `Live2DProp` | Cubism 模型的加载、动作、表情、自动眨眼/呼吸和物理演算。 |
| `spine` | 2D | `SpineProp` | Spine 骨架的皮肤、动画与附件。 |
| `video` | 2D | `VideoProp` | 把视频画面播放到 2D 矩形；音轨不在本属性内处理。 |
| `particleSystem` | 3D | `ParticleSystemProp` | 3D 粒子发射与模拟。 |
| `particleSystem2D` | 2D | `ParticleSystem2DProp` | 画布叠加层粒子发射与模拟。 |
| `text3D` | 3D | `Text3DProp` | 使用共享文字排版能力生成世界空间文字几何。 |

#### 4.1 共同约束

- 范围原则：能用行为脚本和公开字段直接完成的高层组件不设计成引擎属性。帧动画器、billboard、按钮、背包、对话等由行为脚本或第三方库实现；本节只保留需要引擎新增资源加载、渲染、解码、物理/导航或外部运行时支持的能力。
- 2D 主内容互斥：`rect`、`svg`、`text`、规划中的 LaTeX/HTML 文字，以及本节的 `sprite`、`live2d`、`spine`、`video`，都是 2D 主内容；同一 2D 物体最多拥有一个主内容属性。`canvas` 不占主内容位。`particleSystem2D` 是可叠加特效，可与主内容或无主内容的物体组合。
- 2D 纹理路径：`sprite`、`video`、`live2d`、`spine` 和 `particleSystem2D` 统一使用新的 2D 纹理/网格绘制路径，支持源图 alpha、裁剪和透明混合，并按 `Transform2D.position.z` 参与排序；不再尝试用纯色 `rect` 路径模拟纹理。
- 文字基础：`text` 与 `text3D` 共用字体加载、Unicode 文本布局、缺字回退和字形图集。字体是 `Assets/Fonts/` 下的普通资源，按相对项目根的路径引用（如 `Assets/Fonts/MyFont.ttf`）；默认生成的新项目会包含该目录，`font` 字段也支持从文件浏览器拖入 TTF/OTF 文件；字体文件支持 TTF/OTF，`font` 为空时使用共享的内置默认字体。
- 可选运行时：Live2D 和 Spine 依赖外部运行时，默认构建可以不含这些模块；视频解码通过 LibraryLoader 的 `ffmpeg` 包在 Windows、Linux 和 macOS 上跨平台提供。项目数据始终可以读写；使用相应属性而构建未启用模块时，校验报错并阻止该组件的预览/构建，不得退化成空物体、静态贴图或纯色矩形。
- 运行态与持久化分离：动作时间、当前帧、视频播放位置和活动粒子数等不写回 `props`；行为脚本通过各属性提供的方法控制，字段中的初始播放配置只设置启动状态。
- 资源引用：图像、字体和视频文件使用项目相对路径；Live2D/Spine 以包内入口文件作为引用点。`F2` 重命名继续更新已知引用，删除被引用资源会使校验失败。

#### 4.2 `text`

| 字段 | 类型与默认值 | 含义 |
| --- | --- | --- |
| `text` | string，`Text` | UTF-8 文字，可包含换行。 |
| `font` | string，`""` | 相对项目根、位于 `Assets/Fonts/` 下的 TTF/OTF 字体路径，如 `Assets/Fonts/MyFont.ttf`；空使用共享默认字体。 |
| `fontSize` | float，`24.0` | 2D 字体字号，单位为 pt（1pt = 96/72 逻辑像素）；不随窗口、预览或画布缩放变化。 |
| `color` | vec4，`[1, 1, 1, 1]` | 文字颜色与不透明度。 |
| `hAlign` | enum，`left` | 在物体 Transform2D 矩形内的水平对齐：`left`、`center`、`right`。 |
| `vAlign` | enum，`top` | 在物体 Transform2D 矩形内的垂直对齐：`top`、`middle`、`bottom`。 |
| `lineSpacing` | float，`1.2` | 行高倍率。 |
| `maxWidth` | float，`0` | 最大行宽，单位为 pt；文字默认按 `Transform2D` 宽度自动折行，正值会进一步收窄折行宽度（不超过矩形宽度）。 |

- 位置、目标矩形和绘制顺序来自 `Transform2D`；文字与 2D 主内容一样受该矩形的位置和尺寸约束。
- 2D 字号使用固定 pt 大小并按逻辑像素栅格化，折行宽度取矩形宽度与 `maxWidth` 中较小者；显式换行始终有效。
- `text` 通过共享文字排版生成 RGBA 字形纹理；文字或样式字段变化后重建纹理。
- 首版不提供富文本或内联标记；LaTeX/HTML 文字计划在 `0.1.3` 交付。

#### 4.3 `sprite`

| 字段 | 类型与默认值 | 含义 |
| --- | --- | --- |
| `source` | string，`""` | `Assets/Images/` 下的图像路径；必填，按编辑器图像导入支持的格式读取。 |
| `color` | vec4，`[1, 1, 1, 1]` | 与图像相乘的颜色，alpha 参与透明混合。 |
| `uv` | vec4，`[0, 0, 1, 1]` | 源图的归一化子矩形 `[u0, v0, u1, v1]`；必须满足 `u0 < u1`、`v0 < v1`。 |
| `filter` | enum，`linear` | `linear` 或 `nearest`；像素画使用 `nearest`。 |
| `flipX` / `flipY` | bool，`false` | 以目标矩形中心水平/垂直镜像，不改写 `uv` 数据。 |

- 尺寸、位置和绘制顺序来自 `Transform2D`：`position` 定位，`width`/`height` 定位目标矩形，`position.z` 参与 2D 排序。源图 alpha 保留，混合与裁剪遵循 2D 绘制规则。
- 首版只做整体拉伸和 `uv` 子矩形；九宫格与平铺需要额外布局规则，留待后续单独设计。
- `source` 为空、文件不存在或无法解码时校验报错，不生成占位矩形。

#### 4.4 `live2d`

| 字段 | 类型与默认值 | 含义 |
| --- | --- | --- |
| `source` | string，`""` | `.model3.json` 的相对路径，相对 `Assets/Models/`；必填。模型包位于 `Assets/Models/Live2D/<名称>/`。 |
| `motion` | string，`""` | 启动时自动播放的动作组名；空字符串表示停在初始姿态。 |
| `motionIndex` | int，`0` | `motion` 组内的动作下标；`motion` 为空时忽略。 |
| `loop` | bool，`true` | 启动动作是否循环。 |
| `speed` | float，`1.0` | 启动动作的播放速度倍率。 |
| `expression` | string，`""` | 启动时设置的表情名；空字符串表示不设置。 |
| `autoBlink` | bool，`true` | 启用运行时自动眨眼。 |
| `autoBreath` | bool，`true` | 启用运行时自动呼吸参数。 |
| `physics` | bool，`true` | 模型带 `physics3.json` 时启动物理演算。 |
| `lookAt` | bool，`false` | 让模型视线跟随指针；预览使用视口指针，运行时使用窗口指针。 |
| `opacity` | float，`1.0` | 整体不透明度，范围 `[0, 1]`。 |

- 模型包包含 `.model3.json`、`.moc3`、贴图、动作、表情、物理、姿态等文件；导入器按包复制并保持内部相对路径，属性只引用入口 `.model3.json`。`.moc3` 版本必须被当前 Cubism 运行时支持。
- `Transform2D` 的目标矩形映射模型画布，`position.z` 参与 2D 排序，`opacity` 乘到所有部件上。模型内部的绘制顺序、遮罩与裁剪由 Cubism 运行时负责，再通过 2D 纹理/网格路径提交。
- 启动流程：加载模型 → 应用 `expression` → 在 `motion` 非空时播放该组第 `motionIndex` 个动作；`autoBlink`、`autoBreath`、`lookAt` 和物理演算按字段启用。动作组、动作下标或表情不存在时校验报错；模型没有物理文件而 `physics=true` 时给出警告。
- 运行态提供 `playMotion(group, index, loop)`、`setExpression(name)`、`setParameter(id, value)`、`setPartOpacity(id, value)` 和 `setLookAt(x, y)`；这些调用只影响运行中的实例，不修改持久化字段。
- Live2D Cubism 是第三方运行时，受其许可条款约束；默认构建不捆绑 Cubism SDK，需由用户取得并按发行版的可选模块机制启用。模块缺失时按 §4.1 报错并阻止使用，不进行降级显示。
- 首版不包含 Cubism Editor 的模型编辑、参数关键帧编辑或新的 `.moc3` 导出；行为脚本可以控制已加载模型的参数和部件。

#### 4.5 `spine`

| 字段 | 类型与默认值 | 含义 |
| --- | --- | --- |
| `source` | string，`""` | 骨架文件（`.json` 或 `.skel`）相对 `Assets/Models/` 的路径；同目录同名的 `.atlas` 和贴图随包导入。 |
| `skin` | string，`default` | 启动皮肤名。 |
| `animation` | string，`""` | 启动动画名；空字符串表示停在初始姿态。 |
| `autoplay` | bool，`true` | `animation` 非空时启动即播放。 |
| `loop` | bool，`true` | 启动动画是否循环。 |
| `speed` | float，`1.0` | 时间倍率。 |
| `opacity` | float，`1.0` | 整体不透明度，范围 `[0, 1]`。 |

- 模型包由骨架文件、`.atlas` 和页面贴图组成，放在 `Assets/Models/Spine/<名称>/`；导入器校验骨架版本、图集和贴图，保持网格、插槽、附件与皮肤数据。骨架格式版本必须被所选 Spine 运行时支持。
- `Transform2D` 的目标矩形映射模型，`position.z` 参与 2D 排序；骨架、插槽、附件、网格变形、裁剪和混合模式由 Spine 运行时求值，再通过 2D 纹理/网格路径提交。`opacity` 乘到整个模型的输出上。
- 运行态提供 `play(animation, loop)`、`addTrack(track, animation, loop, delay)`、`setSkin(name)` 和 `setAttachment(slot, attachment)`；骨架事件回调与动画事件队列留待后续设计，不写入字段。
- Spine 运行时是可选外部模块，受其许可条款约束，默认构建不捆绑；缺少模块、缺少皮肤/动画或版本不兼容时校验报错并阻止使用。
- 首版不包含 Spine 物理约束编辑、骨骼动画制作或图集打包工具。

#### 4.6 `video`

| 字段 | 类型与默认值 | 含义 |
| --- | --- | --- |
| `source` | string，`""` | `Assets/Videos/` 下的视频路径；必填，容器与编码格式由启用解码器决定。 |
| `loop` | bool，`true` | 播放到结尾后从头开始。 |
| `autoplay` | bool，`true` | 启动时自动播放。 |
| `speed` | float，`1.0` | 播放速度倍率，必须大于 0。 |
| `opacity` | float，`1.0` | 画面不透明度，范围 `[0, 1]`。 |
| `fit` | enum，`contain` | 画面适应目标矩形的方式：`stretch`、`contain` 或 `cover`。 |

- 解码器把视频帧转换为 GPU 纹理，按视频自身时钟取帧；显示帧率不绑定逻辑帧率，解码慢时显示最近可用帧并报告错误。`fit` 控制留黑边和裁切，`Transform2D` 提供目标矩形和 2D 排序。
- 视频解码在 Windows、Linux 和 macOS 上统一使用 FFmpeg（`libavformat`、`libavcodec`、`libavutil`、`libswscale`），由 LibraryLoader 的 `ffmpeg` 包提供；缺少该包的构建会在配置阶段失败。
- 本属性只处理画面。视频文件的音轨不在 `video` 中播放，也不创建隐式声源；需要声音时由音频属性或后续视频音频节点与现有严格音频图配合，音画同步规则另行设计。
- 运行态提供 `play()`、`pause()`、`stop()`、`seek(seconds)` 和只读的 `playing`、`duration`；播放位置不写回 `props`。
- 容器、编码器与解码器清单沿用音视频导出的待确认项；未启用所需解码器或文件无法解码时校验报错并禁用该属性。`source` 缺失时同样报错。

#### 4.7 `particleSystem` 与 `particleSystem2D`

3D 与 2D 粒子共用同一组字段语义，属性键分别为 `particleSystem` 和 `particleSystem2D`；速度、尺寸、重力和形状尺寸使用各自世界的单位。3D 使用世界单位，2D 使用画布归一化单位，均按秒和秒的平方计。

| 字段 | 类型与默认值 | 含义 |
| --- | --- | --- |
| `texture` | string，`""` | `Assets/Images/` 下的粒子贴图；空表示白色方形粒子。 |
| `maxParticles` | int，`256` | 同时存活粒子的上限，范围 `[1, 16384]`。 |
| `duration` | float，`1.0` | 一个发射周期的时长，必须大于 0。 |
| `loop` | bool，`true` | 周期结束后是否重新开始发射；不会截断已存活粒子。 |
| `autoplay` | bool，`true` | 启动时自动开始发射。 |
| `emissionRate` | float，`20` | 持续发射速率（个/秒），不小于 0。 |
| `burstCount` | int，`0` | 每个发射周期开始时一次性发射的数量，不小于 0。 |
| `lifetime` | vec2，`[0.5, 1.0]` | 粒子寿命的最小/最大值（秒），两者均大于 0。 |
| `startSpeed` | vec2，3D `[0.5, 1.5]` / 2D `[0.05, 0.15]` | 初始速度的最小/最大值。 |
| `startSize` | vec2，3D `[0.05, 0.1]` / 2D `[0.01, 0.02]` | 粒子四边形初始边长的最小/最大值，两者均大于 0。 |
| `startColor` / `endColor` | vec4，`[1, 1, 1, 1]` / `[1, 1, 1, 0]` | 生命周期起点/终点的颜色，alpha 参与插值。 |
| `gravity` | vec3（3D）或 vec2（2D），全 0 | 恒定加速度。 |
| `shape` | enum，`point` | 发射形状：3D 为 `point`、`sphere`、`box`；2D 为 `point`、`circle`、`rect`。 |
| `shapeSize` | vec3（3D）或 vec2（2D），全 0 | 形状尺寸；`sphere`/`circle` 使用 x 作为半径，`box`/`rect` 使用完整边长。`point` 时忽略。 |
| `simulateInWorldSpace` | bool，`true` | true 时粒子在发射后留在世界/画布空间；false 时跟随所属物体的变换（3D 的 `Transform`、2D 的 `Transform2D`）变化。 |
| `blendMode` | enum，`alpha` | `alpha` 或 `additive`。 |
| `seed` | int，`0` | 随机种子；相同种子、初始字段和固定更新序列产生相同结果。 |

- 首版采用 CPU 模拟和固定 `1/60` 秒内部步长；3D 粒子在每个相机视图中都面向该相机，2D 粒子按所属物体的 z 顺序叠加在画布上。`maxParticles` 达到上限时不再发射新粒子，已存活粒子仍继续衰减。
- `autoplay=false` 时不发射；发射周期结束时停止发射，剩余粒子继续存活到寿命结束，只有 `loop=true` 才开启下一周期。运行态提供 `play()`、`stop()`、`restart()`、`emit(count)` 和只读的 `activeCount`。
- 引擎在前向着色阶段的不透明几何之后，把每个 3D 粒子绘制为面向相机的带纹理四边形，因此不透明场景几何会通过深度缓冲遮挡粒子；粒子本身不写深度。光线追踪和图像图输出没有共享深度缓冲，仍使用投影叠加路径。2D 粒子是叠加层，可与 2D 主内容或空物体组合。粒子不参与碰撞，也不生成粒子子发射器；曲线编辑器和 GPU 模拟留待后续。

#### 4.8 `text3D`

| 字段 | 类型与默认值 | 含义 |
| --- | --- | --- |
| `text` | string，`Text` | UTF-8 文字，可包含换行。 |
| `font` | string，`""` | 相对项目根、位于 `Assets/Fonts/` 下的 TTF/OTF 字体路径，如 `Assets/Fonts/MyFont.ttf`；空使用共享的默认字体。 |
| `fontSize` | float，`24.0` | 固定排版字号，按磅（pt）计，用于渲染和折行；Transform 的缩放决定最终显示大小。 |
| `color` | vec4，`[1, 1, 1, 1]` | 文字颜色与不透明度。 |
| `hAlign` | enum，`left` | 文本块相对物体原点的水平锚点：`left`、`center`、`right`。 |
| `vAlign` | enum，`top` | 文本块相对物体原点的垂直锚点：`top`、`middle`、`bottom`。 |
| `lineSpacing` | float，`1.2` | 行高倍率。 |
| `maxWidth` | float，`0` | 最大行宽（磅，pt）；0 表示只在显式换行处断行，正数时自动换行。 |
| `billboard` | bool，`false` | 让文字面向每个活动相机。 |

- 文字布局、字体加载、缺字回退和字形图集与 2D `text` 共用；`text3D` 只负责把排版结果生成三维网格。文本先按固定的磅值 `fontSize` 排版并栅格化，换行和自动换行按磅值 `maxWidth` 计算；随后由 `Transform` 提供显示大小：物体缩放为 1 时，1 个世界单位对应 96 磅，因此缩放 `Transform` 会改变最终显示磅值，而不会重新折行。`hAlign`/`vAlign` 把文本块对应边界或中心对齐到物体原点。
- 网格由字形图集生成，使用内置的无光照透明文字着色器；物体的 `shader` 只作用于 `mesh`，不替换文字着色器。修改文字、字体、字号、对齐、行距、最大宽度或内容换行后，在下一次更新时重建网格。
- 可与 `mesh` 共存：网格先绘制，文字随后作为透明几何绘制，两者共享深度测试和场景相机。`billboard=true` 时按每个相机视图单独转向，不修改物体旋转；缩放和位置仍由物体 Transform 提供。
- 首版不提供挤出、倒角、描边、阴影和富文本；这些需要独立的网格与材质规则。

#### 4.9 `svg`

| 字段 | 类型与默认值 | 含义 |
| --- | --- | --- |
| `source` | string，`""` | 相对 `Assets/Images/` 的 `.svg` 文件；必填。 |
| `color` | vec4，`[1, 1, 1, 1]` | 与渲染结果相乘的颜色；alpha 参与混合。 |

- librsvg 与 Cairo 把 SVG 解析并栅格化为直通 alpha 的 RGBA 像素，较长边限制在 1024 像素以内，然后拉伸到 `Transform2D` 矩形，并按 `position.z` 与其他 2D 主内容排序。
- 静态 SVG 文字和滤镜由 librsvg 渲染。文字使用 Pango/fontconfig 字体；模糊、颜色矩阵、合成等滤镜遵循 librsvg 的 SVG 滤镜支持范围。SVG 动画（SMIL 或 CSS）、交互、外部图片和脚本执行不会播放；带动画的 SVG 只渲染其初始状态。
- `source` 为空、不是相对路径、不是 `.svg` 或文件缺失时，校验报错。librsvg 无法解析或渲染的文件会在栅格化阶段被拒绝，不绘制占位内容。

### 5. 扩展属性的运行时基础

上述属性需要以下共享能力；它们不属于单个属性，放入本节集中记录：

| 能力 | 服务的属性 | 要求 |
| --- | --- | --- |
| 2D 纹理/网格绘制 | `sprite`、`svg`、`live2d`、`spine`、`video`、`particleSystem2D` | 支持 RGBA 纹理、`linear`/`nearest` 过滤、alpha 混合、裁剪和按 z 排序；与现有 `rect` 的 2D 顺序一致。 |
| 文字排版与字体资源 | `text`、`text3D` 及计划中的 HTML/LaTeX 文字 | 统一的 UTF-8 布局、字体加载与回退、字形图集和缺字诊断；字体位于 `Assets/Fonts/`。 |
| 粒子模拟 | `particleSystem`、`particleSystem2D` | 固定步长、可设置种子的 CPU 模拟，3D 面向相机四边形和 2D 叠加四边形两条绘制路径。 |
| 可选外部运行时 | `live2d`、`spine`、`video` | Cubism SDK、Spine 运行时和视频解码器分别启用；加载失败、版本不兼容或解码能力不足均以校验错误呈现。 |

这些能力只增加运行时和渲染管线要求，不引入新的物体 `kind`，也不改变项目真源目录；操作和预览仍由编辑器、行为脚本与生成代码使用同一套字段。

## 功能

- [3D 变换（TransformProp）](../../help/develop/src/engine/objects/properties/TransformProp.md)
- [2D 变换（Transform2DProp）](../../help/develop/src/engine/objects/properties/Transform2DProp.md)
- [网格（MeshProp）](../../help/develop/src/engine/objects/properties/MeshProp.md)
- [着色器（ShaderProp）](../../help/develop/src/engine/objects/properties/ShaderProp.md)
- [相机（CameraProp）](../../help/develop/src/engine/objects/properties/CameraProp.md)
- [光源（LightProp）](../../help/develop/src/engine/objects/properties/LightProp.md)
- [图形管线输入（GraphicPipeInputProp）](../../help/develop/src/engine/objects/properties/GraphicPipeInputProp.md)
- [动画器（AnimatorProp）](../../help/develop/src/engine/objects/properties/AnimatorProp.md)
- [2D 矩形（Rect2DProp）](../../help/develop/src/engine/objects/properties/Rect2DProp.md)
- [2D 画布（CanvasProp）](../../help/develop/src/engine/objects/CanvasProp.md)

## 事项

- [x] 3D 固有字段 `transform`。
- [x] 2D 固有字段 `transform2D`。
- [x] 3D 与 2D 物体基类上的内置 `hidden` 字段。
- [x] 网格属性 `mesh`。
- [x] 着色器属性 `shader`。
- [x] 相机属性 `camera`。
- [x] 光源属性 `light`。
- [x] 图形管线输入属性 `graphicPipeInput`。
- [x] 动画器属性 `animator`。
- [x] 2D 矩形属性 `rect`。
- [x] 2D 画布属性 `canvas`。

后续剩余事项计划在 `0.1.1` 以及 `0.1.3`–`0.1.4` 交付。

- [ ] 实现碰撞箱属性。
- [x] 支持 SVG 物品。
- [x] 实现普通文字属性。
- [ ] 实现 LaTeX 文字属性。
- [ ] 实现 HTML 文字属性。
- [x] 实现 2D 图像属性 `sprite`。
- [ ] 接入基于 Cubism 的 Live2D 属性与可选适配层。
- [ ] 接入基于 Spine 运行时的 Spine 属性与可选适配层。
- [x] 实现 2D 视频播放属性（画面部分）。
- [x] 实现 3D/2D 粒子系统属性。
- [x] 实现共享字体与文字布局下的 3D 文字属性 `text3D`。
