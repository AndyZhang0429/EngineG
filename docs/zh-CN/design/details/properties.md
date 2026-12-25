# EngineG 属性与物品

> 语言：简体中文 · [English (United States)](../../../en-US/design/details/properties.md)
> 更新：2026-12-25
> 相关文档：[开发计划](../plan.md) · [项目结构设计](project-structure.md) · [项目属性与引擎组成](project-properties.md) · [代码生成规范](codegen-spec.md) · [物体、属性与脚本编辑](object-property-script-editing.md) · [编辑器设计](editor.md)

## 概述

属性与物品定义物体的固有字段与可选属性组件（`props`），包括字段、组合与序列化规则，并记录后续计划加入的属性与物品类型。项目级引擎属性另行定义于[项目属性与引擎组成](project-properties.md)。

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

- `transform`/`transform2D` 不作为 `props` 键保存。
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
- [x] 网格属性 `mesh`。
- [x] 着色器属性 `shader`。
- [x] 相机属性 `camera`。
- [x] 光源属性 `light`。
- [x] 图形管线输入属性 `graphicPipeInput`。
- [x] 动画器属性 `animator`。
- [x] 2D 矩形属性 `rect`。
- [x] 2D 画布属性 `canvas`。

后续事项计划在 `0.4.0` 交付。

- [ ] 实现碰撞箱属性。
- [ ] 支持 SVG 物品。
- [ ] 实现普通文字属性。
- [ ] 实现 LaTeX 文字属性。
- [ ] 实现 HTML 文字属性。
