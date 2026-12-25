# EngineG Properties and Items

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/properties.md)
> Updated: 2026-12-25
> Related: [Development Plan](../plan.md) · [Project Structure Design](project-structure.md) · [Project Properties and Engine Composition](project-properties.md) · [Code Generation Specification](codegen-spec.md) · [Object, Property, and Script Editing](object-property-script-editing.md) · [Editor Design](editor.md)

## Overview

Properties and items define intrinsic object fields and optional property components (`props`), including field, composition, and serialization rules, and record property and item types planned for later. Project-level engine properties are defined separately in [Project Properties and Engine Composition](project-properties.md).

## Design Details

- An object consists of the intrinsic fields `transform` / `transform2D`, the `behavior` script list, and optional `props` property components.
- Objects have no `kind`; capabilities are determined by the set of `props` keys, and one object may have several property components.
- `props` is stored in `Objects/<id>.json`; 3D and 2D objects use their respective property-component sets.
- The Inspector, project-data validation, and code generation share the same property field model.

### 1. Intrinsic fields

| Field | World | C++ property | Content |
| --- | --- | --- | --- |
| `transform` | 3D | `TransformProp` | `translate`, `rotate` (quaternion `[x,y,z,w]`), `scale` |
| `transform2D` | 2D | `Transform2DProp` | `position` (normalized `[x,y,z]`, where z is render order), `width`, `height` (normalized) |

- `transform`/`transform2D` are not stored as `props` keys.
- `behavior` is an ordered script-path array; see [Script Design](script.md) for the rules.

### 2. Optional property components

| props key | World | C++ property | Fields and notes |
| --- | --- | --- | --- |
| `mesh` | 3D | `MeshProp` | `source` (relative to `Assets/Models/`), `color` |
| `shader` | 3D | `ShaderProp` | `config` (relative to `Assets/Shaders/`) |
| `camera` | 3D | `CameraProp` | `fov`, `near`, `far`, `rayTracing`, `rayTracingSupersampling`, `raytracingShader`, `skyboxMode`, `skybox`, `skyboxTime`, `skyboxVariant`, `clearColor` |
| `light` | 3D | `LightProp` | `type`, `color`, `intensity`, `range` |
| `graphicPipeInput` | 3D | `GraphicPipeInputProp` | `pipe` (pipe id) |
| `animator` | 3D | `AnimatorProp` | `clip`, `speed`, `loop`, `autoplay` |
| `rect` | 2D | `Rect2DProp` | `color` |
| `canvas` | 2D | `CanvasProp` | `pipe` (pipe id) |

- `mesh.source` supports `.egm` and non-`.egm` formats loaded through Assimp, including glTF/GLB, FBX, OBJ, and PMX/PMD; see [Skeletal Animation System Design (Engine Side)](skeletal-animation.md) for skeleton, skinning, and animation.
- `animator.clip` may be empty for the rest pose; a non-empty clip refers to an animation clip embedded in the model. `speed` is a float (negative values play backward, 0 does not advance), and `loop`/`autoplay` are bools; their defaults are `""`, `1.0`, `true`, and `true`.
- A camera's `rayTracingSupersampling` is a positive integer. An empty `raytracingShader` selects the built-in `rt.comp`; otherwise it points to a JSON under `Assets/Shaders/` that declares a compute SPV via `shader`. That shader uses the same descriptor sets, push constants, and `resultImage` output convention as `rt.comp`, and supersampling is read from `counts.z`.
- A camera's `skybox` is relative to `Assets/Skyboxes/`; see [Skybox and Camera Background Design](skybox.md) for the skybox fields and modes.
- Rasterization uses the object's `shader`; ray tracing uses the camera's `raytracingShader` (the built-in `rt.comp.spv` when empty).
- `graphicPipeInput.pipe` (camera) and `canvas.pipe` (canvas) reference `engine.json.pipes[].id`; each camera/canvas has at most one image pipe, and each image pipe is referenced by at most one camera and one canvas.
- Splitting camera and recorder configurations into preview/export sets is described in [Audio/Video Export](audio-video-export.md); the current camera configuration is a single set.
- The audio property components (`audioEmitter`, `audioSource2D`, `recorder`, and `acoustic`) are designed in [Audio System](audio.md).

### 3. Composition and validation

- 3D and 2D objects use their respective world's prop-key sets; unknown keys and world mismatches are rejected.
- Property components may be combined; `animator` normally pairs with `mesh`, `mesh` normally needs `shader`, and `graphicPipeInput` works with `camera`. The generator warns about invalid combinations.
- See [Code Generation Specification](codegen-spec.md) for the fixed base-class composition order and validation rules, and [Object, Property, and Script Editing](object-property-script-editing.md) for property editing, presets, and the Inspector.

## Features

- [3D transform (TransformProp)](../../help/develop/src/engine/objects/properties/TransformProp.md)
- [2D transform (Transform2DProp)](../../help/develop/src/engine/objects/properties/Transform2DProp.md)
- [Mesh (MeshProp)](../../help/develop/src/engine/objects/properties/MeshProp.md)
- [Shader (ShaderProp)](../../help/develop/src/engine/objects/properties/ShaderProp.md)
- [Camera (CameraProp)](../../help/develop/src/engine/objects/properties/CameraProp.md)
- [Light (LightProp)](../../help/develop/src/engine/objects/properties/LightProp.md)
- [Graphic-pipe input (GraphicPipeInputProp)](../../help/develop/src/engine/objects/properties/GraphicPipeInputProp.md)
- [Animator (AnimatorProp)](../../help/develop/src/engine/objects/properties/AnimatorProp.md)
- [2D rectangle (Rect2DProp)](../../help/develop/src/engine/objects/properties/Rect2DProp.md)
- [2D canvas (CanvasProp)](../../help/develop/src/engine/objects/CanvasProp.md)

## Items

- [x] Built-in 3D field `transform`.
- [x] Built-in 2D field `transform2D`.
- [x] Mesh property `mesh`.
- [x] Shader property `shader`.
- [x] Camera property `camera`.
- [x] Light property `light`.
- [x] Graphic-pipe input property `graphicPipeInput`.
- [x] Animator property `animator`.
- [x] 2D rectangle property `rect`.
- [x] 2D canvas property `canvas`.

The following items are planned for `0.4.0`.

- [ ] Implement collision box properties.
- [ ] Support SVG items.
- [ ] Implement plain text properties.
- [ ] Implement LaTeX text properties.
- [ ] Implement HTML text properties.
