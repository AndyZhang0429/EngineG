# EngineG Properties and Items

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/properties.md)
> Updated: 2026-12-30
> Related: [Development Plan](../plan.md) · [Project Structure Design](project-structure.md) · [Project Properties and Engine Composition](project-properties.md) · [Code Generation Specification](codegen-spec.md) · [Object, Property, and Script Editing](object-property-script-editing.md) · [Editor Design](editor.md)

## Overview

Properties and items define intrinsic object fields and optional property components (`props`), including field, composition, and serialization rules, and record property and item types planned for later. In addition to collision boxes, SVG, and text, the extended design covers 2D images, Live2D, Spine, video, particles, and world-space text. Project-level engine properties are defined separately in [Project Properties and Engine Composition](project-properties.md).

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
| `hidden` | 3D / 2D | `BasicObject::hidden` / `BasicObject2D::hidden` | Built-in boolean on the object base; ordinary hidden objects and their subtrees skip updates and rendering. A hidden camera is the exception: it still outputs a fully transparent camera image (see [Rendering and Camera Settings](rendering-camera.md)). It is not a removable `props` component. |

- `transform`/`transform2D` are not stored as `props` keys.
- `hidden` is a built-in base-class field stored as a top-level object field, not as a `props` key; it cannot be detached. Ordinary objects skip updates and rendering when hidden; a hidden camera draws no scene, but its camera view is still output as a fully transparent image to the post-processing pipeline.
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

### 4. Extended property design

The following properties extend renderable content to 2D images, Live2D, Spine, video, particles, and world-space text. The `sprite`, `svg`, `video`, 3D/2D particle, and built-in `hidden` items are in the `0.1.0` baseline implementation; plain text and `text3D` are in the current `0.1.1` implementation, collision boxes plus LaTeX and HTML text are planned for `0.1.3`, and Live2D and Spine for `0.1.4`. They keep the rule that objects have no `kind` and capabilities come from the set of `props` keys; persistent fields live in `props`, while runtime state such as playback time and active particle count is not written back to `Objects/`.

| props key | World | C++ property | Purpose |
| --- | --- | --- | --- |
| `sprite` | 2D | `SpriteProp` | 2D image with an optional UV sub-rectangle, tint, and filter mode. |
| `text` | 2D | `TextProp` | Renders UTF-8 text inside the object's 2D rectangle using the shared text layout. |
| `svg` | 2D | `SvgProp` | Rasterized SVG image stretched into the 2D rectangle, with a color tint. |
| `live2d` | 2D | `Live2DProp` | Loads Cubism models and runs motions, expressions, automatic blinking/breathing, and physics. |
| `spine` | 2D | `SpineProp` | Plays Spine skeleton skins, animations, and attachments. |
| `video` | 2D | `VideoProp` | Plays video frames into a 2D rectangle; the audio track is not handled by this property. |
| `particleSystem` | 3D | `ParticleSystemProp` | 3D particle emission and simulation. |
| `particleSystem2D` | 2D | `ParticleSystem2DProp` | Canvas-overlay particle emission and simulation. |
| `text3D` | 3D | `Text3DProp` | Generates world-space text geometry using the shared text-layout capability. |

#### 4.1 Common constraints

- Scope principle: high-level components that behavior scripts and public fields can provide directly are not designed as engine properties. Frame animators, billboards, buttons, inventories, dialogue, and similar features belong in behavior scripts or third-party libraries; this section keeps only capabilities that require new engine resource loading, rendering, decoding, physics/navigation, or external runtime support.
- 2D primary-content exclusivity: `rect`, `svg`, `text`, the planned LaTeX/HTML text items, and this section's `sprite`, `live2d`, `spine`, and `video` are all 2D primary content. A 2D object may have at most one primary-content property. `canvas` does not occupy the primary-content slot. `particleSystem2D` is an additive effect and may combine with primary content or with an object that has none.
- 2D texture path: `sprite`, `video`, `live2d`, `spine`, and `particleSystem2D` all use the new 2D texture/mesh drawing path, supporting source alpha, clipping, and alpha blending, and sorting by `Transform2D.position.z`; textures are no longer simulated through the solid-color `rect` path.
- Text foundation: `text` and `text3D` share font loading, Unicode text layout, missing-glyph fallback, and glyph atlases. Fonts are ordinary assets under `Assets/Fonts/`, referenced by project-relative paths such as `Assets/Fonts/MyFont.ttf`; new projects create that folder by default, and the `font` field also accepts TTF/OTF files dragged from the file browser. Font files are TTF/OTF; an empty `font` uses the same built-in default font.
- Optional runtimes: Live2D and Spine depend on external runtimes and the default build may omit them. Video decoding is provided cross-platform by FFmpeg through the LibraryLoader package. Project data remains readable and writable; when a build lacks the module for a property it contains, validation reports an error and blocks preview/build for that component. It must not degrade to an empty object, a static texture, or a solid rectangle.
- Runtime state and persistence: motion time, current frame, video playback position, and active particle count are not written back to `props`; behavior scripts control them through the methods of each property, while startup playback configuration in the fields only sets the initial state.
- Resource references: images, fonts, and video files use project-relative paths; Live2D/Spine reference the package entry file. `F2` renaming continues to update known references, and deleting a referenced resource makes validation fail.

#### 4.2 `text`

| Field | Type and default | Meaning |
| --- | --- | --- |
| `text` | string, `Text` | UTF-8 text, which may contain newlines. |
| `font` | string, `""` | Project-relative TTF/OTF font path under `Assets/Fonts/`, for example `Assets/Fonts/MyFont.ttf`; empty uses the shared default font. |
| `fontSize` | float, `24.0` | 2D font size in typographic points (1pt = 96/72 logical pixels); it is independent of window, preview, and canvas scaling. |
| `color` | vec4, `[1, 1, 1, 1]` | Text color and opacity. |
| `hAlign` | enum, `left` | Horizontal alignment inside the object's Transform2D rectangle: `left`, `center`, `right`. |
| `vAlign` | enum, `top` | Vertical alignment inside the object's Transform2D rectangle: `top`, `middle`, `bottom`. |
| `lineSpacing` | float, `1.2` | Line-height multiplier. |
| `maxWidth` | float, `0` | Maximum line width in typographic points; text wraps automatically to the `Transform2D` width, and a positive value can narrow the wrap width further without exceeding the rectangle width. |

- Position, target rectangle, and draw order come from `Transform2D`; text is constrained by the rectangle's position and size like other 2D primary content.
- 2D font sizes use fixed point sizes rasterized in logical pixels, and the wrap width is the smaller of the rectangle width and `maxWidth`; explicit newlines always apply.
- `text` is rendered through the shared text layout, produces a rasterized RGBA glyph texture, and rebuilds the texture when text or style fields change.
- The initial version provides no rich text or inline markup; LaTeX/HTML text is planned for `0.1.3`.

#### 4.3 `sprite`

| Field | Type and default | Meaning |
| --- | --- | --- |
| `source` | string, `""` | Image path under `Assets/Images/`; required, using the formats supported by the editor's image import. |
| `color` | vec4, `[1, 1, 1, 1]` | Color multiplied with the image; alpha participates in alpha blending. |
| `uv` | vec4, `[0, 0, 1, 1]` | Normalized source sub-rectangle `[u0, v0, u1, v1]`; requires `u0 < u1` and `v0 < v1`. |
| `filter` | enum, `linear` | `linear` or `nearest`; pixel art uses `nearest`. |
| `flipX` / `flipY` | bool, `false` | Mirror around the target rectangle's center horizontally/vertically without rewriting `uv` data. |

- Size, position, and draw order come from `Transform2D`: `position` locates the object, `width`/`height` define the target rectangle, and `position.z` participates in 2D sorting. Source alpha is preserved, and blending and clipping follow the 2D drawing rules.
- The initial version supports only overall stretching and the `uv` sub-rectangle; nine-slice and tiling need extra layout rules and are designed separately later.
- An empty `source`, missing file, or undecodable image makes validation fail; no placeholder rectangle is generated.

#### 4.4 `live2d`

| Field | Type and default | Meaning |
| --- | --- | --- |
| `source` | string, `""` | Relative path to `.model3.json`, relative to `Assets/Models/`; required. The model package lives under `Assets/Models/Live2D/<name>/`. |
| `motion` | string, `""` | Motion group to play automatically at startup; an empty string stays in the initial pose. |
| `motionIndex` | int, `0` | Motion index within `motion`; ignored when `motion` is empty. |
| `loop` | bool, `true` | Whether the startup motion loops. |
| `speed` | float, `1.0` | Speed multiplier for the startup motion. |
| `expression` | string, `""` | Expression to set at startup; empty means none. |
| `autoBlink` | bool, `true` | Enable automatic blinking at runtime. |
| `autoBreath` | bool, `true` | Enable the automatic breathing parameter at runtime. |
| `physics` | bool, `true` | Enable physics simulation when the model has `physics3.json`. |
| `lookAt` | bool, `false` | Make the model's gaze follow the pointer; preview uses the viewport pointer and the runtime uses the window pointer. |
| `opacity` | float, `1.0` | Overall opacity in `[0, 1]`. |

- The package contains `.model3.json`, `.moc3`, textures, motions, expressions, physics, pose, and other files. The importer copies the package while preserving its internal relative paths, and the property references only the `.model3.json` entry. The `.moc3` version must be supported by the active Cubism runtime.
- The target rectangle of `Transform2D` maps the model canvas, `position.z` participates in 2D sorting, and `opacity` is multiplied into all parts. Cubism handles internal draw order, masks, and clipping, then submits through the 2D texture/mesh path.
- Startup order: load the model, apply `expression`, and when `motion` is non-empty play motion `motionIndex` of that group; `autoBlink`, `autoBreath`, `lookAt`, and physics follow their fields. A missing motion group, motion index, or expression makes validation fail; `physics=true` without physics data produces a warning.
- Runtime operations provide `playMotion(group, index, loop)`, `setExpression(name)`, `setParameter(id, value)`, `setPartOpacity(id, value)`, and `setLookAt(x, y)`; these affect only the running instance and do not modify persisted fields.
- Live2D Cubism is a third-party runtime governed by its license terms; the default build does not bundle the Cubism SDK, which users obtain and enable through the distribution's optional-module mechanism. A missing module follows §4.1: report an error and block use rather than degrade the display.
- The initial version does not include model editing, parameter keyframe editing, or new `.moc3` export from Cubism Editor; behavior scripts can control the parameters and parts of a loaded model.

#### 4.5 `spine`

| Field | Type and default | Meaning |
| --- | --- | --- |
| `source` | string, `""` | Skeleton file (`.json` or `.skel`) relative to `Assets/Models/`; the `.atlas` and textures with the same directory/base name are imported with the package. |
| `skin` | string, `default` | Startup skin name. |
| `animation` | string, `""` | Startup animation name; empty stays in the initial pose. |
| `autoplay` | bool, `true` | Play immediately at startup when `animation` is non-empty. |
| `loop` | bool, `true` | Whether the startup animation loops. |
| `speed` | float, `1.0` | Time-scale multiplier. |
| `opacity` | float, `1.0` | Overall opacity in `[0, 1]`. |

- The package consists of a skeleton file, `.atlas`, and page textures under `Assets/Models/Spine/<name>/`. The importer validates the skeleton version, atlas, and textures while preserving meshes, slots, attachments, and skins. The skeleton format version must be supported by the selected Spine runtime.
- The target rectangle of `Transform2D` maps the model, and `position.z` participates in 2D sorting. The Spine runtime evaluates bones, slots, attachments, mesh deformation, clipping, and blend modes, then submits through the 2D texture/mesh path. `opacity` is multiplied into the whole model output.
- Runtime operations provide `play(animation, loop)`, `addTrack(track, animation, loop, delay)`, `setSkin(name)`, and `setAttachment(slot, attachment)`; skeleton event callbacks and animation event queues are deferred and are not stored in fields.
- The Spine runtime is an optional external module governed by its license terms and is not bundled in the default build. A missing module, missing skin/animation, or incompatible version makes validation fail and blocks use.
- The initial version does not include Spine physics-constraint editing, bone-animation authoring, or atlas packing tools.

#### 4.6 `video`

| Field | Type and default | Meaning |
| --- | --- | --- |
| `source` | string, `""` | Video path under `Assets/Videos/`; required. Containers and codecs are determined by the enabled decoder. |
| `loop` | bool, `true` | Start over after reaching the end. |
| `autoplay` | bool, `true` | Start playback automatically. |
| `speed` | float, `1.0` | Playback-speed multiplier; must be greater than 0. |
| `opacity` | float, `1.0` | Frame opacity in `[0, 1]`. |
| `fit` | enum, `contain` | How the image fits the target rectangle: `stretch`, `contain`, or `cover`. |

- The decoder converts video frames into a GPU texture and takes frames according to the video's own clock; the display frame rate is not tied to the logic frame rate. If decoding falls behind, the most recent available frame is shown and an error is reported. `fit` controls letterboxing and cropping, and `Transform2D` supplies the target rectangle and 2D sorting.
- Video decoding uses FFmpeg (`libavformat`, `libavcodec`, `libavutil`, `libswscale`) on Windows, Linux, and macOS through the LibraryLoader `ffmpeg` package. Builds without that package are rejected at configure time.
- This property handles video only. The video file's audio track is not played by `video` and does not create an implicit audio source; when sound is needed, audio properties or a later video-audio node coordinate with the existing strict audio graph. Audio/video synchronization rules are designed separately.
- Runtime operations provide `play()`, `pause()`, `stop()`, `seek(seconds)`, and read-only `playing` and `duration`; the playback position is not written back to `props`.
- Container, encoder, and decoder lists follow the open questions in Audio/Video Export; if the required decoder is not enabled or the file cannot be decoded, validation reports an error and disables the property. A missing `source` reports the same error.

#### 4.7 `particleSystem` and `particleSystem2D`

3D and 2D particles share the same field semantics, with property keys `particleSystem` and `particleSystem2D`; speed, size, gravity, and shape size use their world's units. 3D uses world units, 2D uses normalized canvas units, and both use seconds and seconds squared.

| Field | Type and default | Meaning |
| --- | --- | --- |
| `texture` | string, `""` | Particle texture under `Assets/Images/`; empty means a white square particle. |
| `maxParticles` | int, `256` | Maximum number of live particles, in `[1, 16384]`. |
| `duration` | float, `1.0` | Length of one emission cycle; must be greater than 0. |
| `loop` | bool, `true` | Whether emission restarts after a cycle ends; live particles are never cut short. |
| `autoplay` | bool, `true` | Start emitting automatically. |
| `emissionRate` | float, `20` | Continuous emission rate (particles/second), at least 0. |
| `burstCount` | int, `0` | One-time emission at the start of each cycle, at least 0. |
| `lifetime` | vec2, `[0.5, 1.0]` | Minimum/maximum particle lifetime in seconds; both greater than 0. |
| `startSpeed` | vec2, 3D `[0.5, 1.5]` / 2D `[0.05, 0.15]` | Minimum/maximum initial speed. |
| `startSize` | vec2, 3D `[0.05, 0.1]` / 2D `[0.01, 0.02]` | Minimum/maximum initial particle-quad edge length; both greater than 0. |
| `startColor` / `endColor` | vec4, `[1, 1, 1, 1]` / `[1, 1, 1, 0]` | Color at the start/end of the lifetime; alpha participates in interpolation. |
| `gravity` | vec3 (3D) or vec2 (2D), all 0 | Constant acceleration. |
| `shape` | enum, `point` | Emission shape: 3D uses `point`, `sphere`, `box`; 2D uses `point`, `circle`, `rect`. |
| `shapeSize` | vec3 (3D) or vec2 (2D), all 0 | Shape size; `sphere`/`circle` use x as the radius, and `box`/`rect` use full side lengths. Ignored for `point`. |
| `simulateInWorldSpace` | bool, `true` | When true, particles remain in world/canvas space after emission; when false, they follow changes to the owning object's transform (`Transform` in 3D, `Transform2D` in 2D). |
| `blendMode` | enum, `alpha` | `alpha` or `additive`. |
| `seed` | int, `0` | Random seed; the same seed, initial fields, and fixed update sequence produce the same result. |

- The initial version uses CPU simulation with a fixed `1/60`-second internal step. 3D particles face the camera in each view; 2D particles overlay the canvas in the owning object's z order. Once `maxParticles` is reached, no new particles are emitted, while live particles continue to fade.
- With `autoplay=false`, no particles are emitted. When an emission cycle ends, emission stops and live particles continue until their lifetime expires; only `loop=true` starts the next cycle. Runtime operations provide `play()`, `stop()`, `restart()`, `emit(count)`, and read-only `activeCount`.
- The engine draws each 3D particle as a camera-facing textured quad after opaque geometry in the forward render pass. The depth buffer therefore occludes particles behind opaque scene geometry; particles do not write depth. Ray-traced and image-graph outputs have no shared depth buffer and keep the projected overlay path. 2D particles are overlays and may combine with 2D primary content or an empty object. Particles do not collide or spawn particle sub-emitters; curve editors and GPU simulation are deferred.

#### 4.8 `text3D`

| Field | Type and default | Meaning |
| --- | --- | --- |
| `text` | string, `Text` | UTF-8 text, which may contain newlines. |
| `font` | string, `""` | Project-relative TTF/OTF font path under `Assets/Fonts/`, for example `Assets/Fonts/MyFont.ttf`; empty uses the shared default font. |
| `fontSize` | float, `24.0` | Fixed layout font size in typographic points (pt) used to render and wrap the text; Transform scaling determines the displayed size. |
| `color` | vec4, `[1, 1, 1, 1]` | Text color and opacity. |
| `hAlign` | enum, `left` | Horizontal anchor of the text block relative to the object origin: `left`, `center`, `right`. |
| `vAlign` | enum, `top` | Vertical anchor of the text block relative to the object origin: `top`, `middle`, `bottom`. |
| `lineSpacing` | float, `1.2` | Line-height multiplier. |
| `maxWidth` | float, `0` | Maximum line width in points (pt); 0 breaks lines only at explicit newlines, and a positive value wraps automatically. |
| `billboard` | bool, `false` | Make the text face each active camera. |

- Text layout, font loading, missing-glyph fallback, and the glyph atlas are shared with 2D `text`; `text3D` only generates 3D geometry from the layout result. The text is laid out and rasterized once at the fixed `fontSize` in points, with line breaks and automatic wrapping using `maxWidth` in points. `Transform` then supplies the displayed size: one world unit corresponds to 96 points at object scale 1, so scaling `Transform` changes the displayed point size without re-flowing the text. `hAlign`/`vAlign` align the matching edge or center of the block to the object origin.
- The mesh is generated from the glyph atlas and drawn with a built-in unlit transparent text shader. An object's `shader` applies only to `mesh` and does not replace the text shader. Changes to text, font, size, alignment, line spacing, maximum width, or line breaks rebuild the mesh on the next update.
- It may coexist with `mesh`: the mesh is drawn first and text follows as transparent geometry, sharing depth testing and scene cameras. When `billboard=true`, each camera view computes its own orientation without changing object rotation; scale and position still come from the object's Transform.
- The initial version does not provide extrusion, bevels, outlines, shadows, or rich text; those need separate mesh and material rules.

#### 4.9 `svg`

| Field | Type and default | Meaning |
| --- | --- | --- |
| `source` | string, `""` | `.svg` file relative to `Assets/Images/`; required. |
| `color` | vec4, `[1, 1, 1, 1]` | Color multiplied with the rendered SVG; alpha participates in blending. |

- The SVG is parsed and rasterized to straight-alpha RGBA pixels by librsvg and Cairo; the longer raster side is capped at 1024 pixels, then stretched to the `Transform2D` rectangle and sorted by `position.z` with the other 2D primary content.
- Static SVG text and filters are rendered by librsvg. Text uses Pango/fontconfig fonts, and filters such as blur, color matrix, and compositing follow librsvg's SVG filter support. SVG animation (SMIL or CSS), interactivity, external images, and script execution are not played; an animated SVG is rendered in its initial state.
- An empty, non-relative, non-`.svg`, or missing source reports a validation error. A file that librsvg cannot parse or render is rejected at rasterization time and draws no placeholder.

### 5. Shared runtime foundation for extended properties

The properties above require the following shared capabilities. They do not belong to one property, so they are recorded here:

| Capability | Properties served | Requirements |
| --- | --- | --- |
| 2D texture/mesh drawing | `sprite`, `svg`, `live2d`, `spine`, `video`, `particleSystem2D` | Supports RGBA textures, `linear`/`nearest` filtering, alpha blending, clipping, and z sorting consistent with the existing `rect` 2D order. |
| Text layout and font resources | `text`, `text3D`, planned HTML/LaTeX text | Shared UTF-8 layout, font loading and fallback, glyph atlas, and missing-glyph diagnostics; fonts live under `Assets/Fonts/`. |
| Particle simulation | `particleSystem`, `particleSystem2D` | Fixed-step, seedable CPU simulation with camera-facing 3D quads and overlay 2D quads. |
| Optional external runtimes | `live2d`, `spine`, `video` | Cubism SDK, Spine runtime, and video decoder are enabled separately; load failures, version mismatches, and insufficient decoding capabilities are reported as validation errors. |

These capabilities add runtime and rendering-pipeline requirements only; they add no new object `kind` and do not change the project's source-of-truth directories. Authoring and preview still use the same fields through the editor, behavior scripts, and generated code.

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
- [x] Built-in `hidden` field on the 3D and 2D object bases.
- [x] Mesh property `mesh`.
- [x] Shader property `shader`.
- [x] Camera property `camera`.
- [x] Light property `light`.
- [x] Graphic-pipe input property `graphicPipeInput`.
- [x] Animator property `animator`.
- [x] 2D rectangle property `rect`.
- [x] 2D canvas property `canvas`.

The remaining following items are planned across `0.1.1` and `0.1.3`–`0.1.4`.

- [ ] Implement collision box properties.
- [x] Support SVG items.
- [x] Implement plain text properties.
- [ ] Implement LaTeX text properties.
- [ ] Implement HTML text properties.
- [x] Implement the 2D image property `sprite`.
- [ ] Integrate a Cubism-based Live2D property and its optional adapter.
- [ ] Integrate a Spine-runtime-based Spine property and its optional adapter.
- [x] Implement 2D video playback as a property (video only).
- [x] Implement 3D and 2D particle-system properties.
- [x] Implement the 3D text property `text3D` on the shared font and text-layout foundation.
