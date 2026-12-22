# EngineG Skeletal Animation System Design (Engine Side)

> Language: English (United States) · [简体中文](../../zh-CN/design/skeletal-animation-design.md)
> Status: Design draft (v1; updated 2026-12-22)
> Related: [Project Structure Design](project-structure.md) · [Code Generation Specification](codegen-spec.md) · [Script Design](script-design.md) · [Editor Design](editor-design.md)
> Scope: Engine-side skeletons, skinning, embedded animation clips, and `AnimatorProp`; both the rasterization and ray tracing render paths.
> Decision: v1 uses "clips embedded in the model + linear blend skinning
> (LBS)" and imposes **no limit on bone count and no truncation of
> per-vertex influences**. Animation is evaluated on the CPU to produce a
> variable-length skinning matrix table (palette) for each object;
> rasterization uses GPU skinning (`set=1` per-object skinning descriptors:
> palette and vertex influences both live in variable-length storage
> buffers), and ray tracing reuses the same palette to skin on the CPU.
> Animation is advanced by `Engine::update` after a behavior script's
> `onUpdate`; scripts only control playback and do not participate in
> sampling or matrix computation.
> Implementation status (2026-12-16): The Assimp path's skeleton,
> arbitrary-influence-count, and clip loading, material parameter loading,
> `AnimatorProp`/`AnimationRuntime`, rasterization GPU skinning with OIT,
> and ray tracing CPU skinning with the default shader variant are
> implemented. The `.egm` skeleton/animation chunks, editor, and SDK
> integration are not yet implemented.

## 1. Goals and boundaries

### 1.1 v1 scope

- `Mesh` gains a skeleton, inverse bind matrices, per-vertex bone indices and
  weights, and embedded animation clips;
- one model file contains one "skeleton forest" (which may include multiple
  skeletons and roots), and clips may cover any bone in it;
- every vertex retains all valid bone influences; at load time, entries for the
  same bone are merged and weights normalized, with no truncation to a fixed
  count;
- no engine cap on bone count; the palette is allocated from the actual bone
  count;
- animation channels support translation, rotation, and scale; interpolation
  supports Step and Linear (rotations use quaternion slerp);
- `AnimatorProp`: `clip / speed / loop / autoplay` fields, plus runtime
  accessors and playback control methods;
- the default shader provides a skinning variant; custom shaders can declare
  skinning capability through configuration; the OIT transparent path also
  supports skinning;
- the ray tracing path skins on the CPU and follows the same definitions as GPU
  skinning;
- `.egm` is an optional extension: it adds optional skeleton/animation chunks
  and does not force other formats to be converted to `.egm`.

### 1.2 Explicit non-goals

- animation state machines, blend trees, and clip cross-fades (switching clips
  resets time directly, with no blending);
- IK, morph targets, cloth/physics bones, retargeting, and external animation
  files;
- cubic spline tangents: current Assimp `aiNodeAnim` keyframes do not retain
  tangents, so v1 does not natively support CubicSpline;
- root motion extraction; root bone animation changes only the pose in model
  space and does not drive the object's `Transform`;
- animation of non-skinned nodes (for example, cameras, weapon meshes, or pure
  rigid nodes parented to bones);
- 2D skeletons, dual-quaternion skinning, and GPU-side bone evaluation.

### 1.3 Key decisions

| Item | Decision |
| --- | --- |
| Data source | Clips embedded in the model; names come from the model (deduplicated on load) |
| Bone count | No fixed cap; limited only by `uint32_t` indices, memory, and the Vulkan device buffer range |
| Skinning | Linear blend skinning (LBS); all per-vertex influences are retained (merged per bone and renormalized), with no count cap |
| Interpolation | Step, Linear; rotations use shortest-arc slerp |
| Animation evaluation | CPU; once per logical step for each `AnimatorProp` |
| Rasterization | GPU skinning; `set=1` binds per-object palette and influence SSBOs, and the vertex shader loops over each vertex's influence range |
| Ray tracing | CPU skinning; still uses the existing per-frame `RtTriangle` scene rebuild |
| Shader capability declaration | Add optional `skinVertex` (and optional `skinFragment`) to shader JSON |
| Mesh with bones but no `AnimatorProp` | Use the "rest-pose palette" skinning pipeline when a skinning shader variant exists; otherwise draw statically in the bind pose |
| Skinned mesh using a shader without skinning capability | Warn once; draw statically in the bind pose (same behavior in rasterization and ray tracing); editor validation warns |
| `AnimatorProp.clip` | An empty string means no playback and shows the bind pose; does not auto-select the first clip |
| `.egm` skeleton/animation | Added late in v1; until then, the Assimp-imported glTF/FBX/PMX paths are primary |

## 2. Current state and constraints

The following facts come from the current engine implementation and are
boundaries the design must respect:

| Current state | Impact on the design |
| --- | --- |
| `ModelLoader.cpp`'s `appendNode` bakes node world transforms into vertices and merges them into a single `Mesh`; `EgmModel.cpp` likewise flattens the node hierarchy at load time | Skinned vertices must not have node transforms baked in; bones, inverse bind matrices, and vertex influences must be retained separately, and flattening skipped for skinned meshes. |
| `Mesh` is a value object in `MeshProp`; GPU meshes are lazily uploaded per `BasicObject*` and cached in `Engine::Impl::meshes_` | Animation data lives directly on `Mesh`; each object holds its own palette and GPU palette slot. |
| `updateObjectsRecursive` runs `object->onUpdate` → children → `object->onReversedUpdate`; `Engine::update` holds `sceneMutex_` | Advance animation after the object's own `onUpdate`; a script that changes control fields or calls control methods in the current frame takes effect in that same frame. |
| `Engine::render` runs `onRender`, collects `RenderItem`s, calls `ensureMesh`, and builds the ray tracing scene inside `sceneMutex_`, then unlocks; UBO writes happen after waiting for the current frame fence | The palette snapshot must be copied from `AnimatorProp` to `RenderItem` under the lock; writing the per-frame palette buffer must happen after the fence and outside the lock. |
| Static `Vertex` is 32 bytes; `PushConstants` is exactly 128 bytes (full); static pipelines are grouped by `shaderIndex` | Skinning data cannot fit in push constants; with no influence-count cap it cannot fit in fixed vertex attributes either, so use a per-vertex `uvec2` range, an influence SSBO, and a vertex shader loop. |
| The existing descriptor layout is `set=0, binding=0..4`; the pipeline layout and all bind points use a single dynamic offset | Keep `set=0` completely unchanged; add `set=1` (palette, influence table) and a skinning-specific pipeline layout; the static drawing path needs no binding changes. |
| The `ShaderConfig` parser accepts only string key/value pairs (`vertex`, `fragment`); OIT pipelines hard-code the default `mesh.vert.spv` / `mesh_oit.frag.spv` | Use the string key `skinVertex` to declare skinning capability without changing the JSON parser; OIT needs an additional default skinning pipeline variant. |
| When ray tracing is enabled, `buildRayTracingScene` rebuilds the CPU triangle buffer from `Mesh` and `RenderItem::model` every frame | Ray tracing skinning can run on the CPU in that same loop using the palette; neither `RtTriangle` nor `rt.comp` needs to change. |
| Assimp's `aiNodeAnim` keyframes contain only time and value, with no tangents; its glTF2 importer reads `CUBICSPLINE` by taking only the middle key value of each group and discarding tangents | v1 supports only Step/Linear through Assimp and does not pretend to preserve cubic splines; later, read glTF samplers directly (the repository already includes cgltf) or preprocess before import. |
| Generated classes and script contracts in the documentation already include `AnimatorProp` (`clip/speed/loop/autoplay`); `src/editor` is currently empty | The engine implements the `AnimatorProp` public header and runtime semantics first; editor validation, preview, and SDK packaging integrate through the same contract. |

## 3. Overall architecture

```mermaid
flowchart TB
    model["Model file"] -->|"Assimp / EGM"| mesh["Mesh"]
    mesh --> core["vertices / faces / materials / textures (existing)"]
    mesh --> skeleton["skeleton (bone array, inverse binds, restBone)"]
    mesh --> influences["influences (per-vertex bone indices + weights)"]
    mesh --> clips["clips (animation clips)"]

    subgraph logic["Logic thread: Engine::update(dt) (inside sceneMutex_)"]
        direction TB
        behavior["behavior.onUpdate(dt)<br/>scripts can change clip / speed / loop / autoplay,<br/>or call play/pause/stop/seek"]
        step["stepAnimator(object, dt)<br/>resolve clip, advance time, handle looping/finish/play commands<br/>sample local TRS → compute world in topological order → palette = world * inverseBind<br/>save palette snapshot for rendering"]
        behavior --> step
    end

    subgraph render["Render thread: Engine::render() (collect inside sceneMutex_, upload/submit outside the lock)"]
        direction TB
        collect["collect RenderItems<br/>copy the palette snapshot into RenderItem inside the lock"]
        raster["Rasterization: write per-frame palette SSBO<br/>→ skinning pipeline / default OIT skinning pipeline"]
        rayTrace["Ray tracing: inside buildRayTracingScene<br/>CPU skinning with the palette → RtTriangle"]
        collect --> raster
        collect --> rayTrace
    end

    step -->|"palette snapshot"| collect
```

Core invariants:

- **Unified model space**: Skinned vertices, bones in bind pose, and inverse bind
  matrices all share one model space; bone world matrices are also in model
  space. The object's `Transform` (`RenderItem::model`) is applied last.
  Skinning is independent of the object hierarchy.
- **Consistent bind pose**: `inverseBind[i]` transforms a bind-pose point from
  model space into bone i's local space. The skinning matrix is
  `palette[i] = world[i] * inverseBind[i]`. Evaluating with the bind local TRS
  yields the rest-pose palette; for consistent assets it is the identity matrix
  and vertices pass through unchanged. The engine does not assume it must be the
  identity.
- **Per-step snapshot**: The logic thread writes only the current animation
  state and the new palette; the render thread copies it under `sceneMutex_`
  and never touches mutable parts of `AnimatorProp` or `Mesh` afterward.

## 4. Data model

The new types live in `src/engine/objects/properties/Skeleton.hpp` (public
header), included by `Mesh.hpp`. Follow the existing style: plain aggregates, no
namespace, column-major matrices. `Transform` reuses the TRS type from
`properties/Transform.hpp`.

```cpp
struct Bone {
    std::string name;
    // Parent bone index; -1 means root. The parent index must be less than this index.
    int32_t parent = -1;
    // Local TRS in the bind pose.
    Transform bindPose;
    // Column-major: model-space bind pose -> bone local space.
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
    // Seconds; strictly increasing; at least one keyframe.
    std::vector<float> times;
    // Same length as times.
    // Translation/scale use xyz; rotation is a quaternion in xyzw order (normalized on store).
    std::vector<Vec4> values;
};

struct AnimationClip {
    std::string name;              // Unique within the model
    float duration = 0.0f;         // Maximum last-keyframe time across all channels
    // At most one channel per (bone, path); missing (bone, path) pairs keep the bind local TRS.
    std::vector<AnimationChannel> channels;
};

struct Skeleton {
    // Topological order: parent < own index; multiple roots are allowed (parent = -1).
    // Multiple skeletons and multiple skinned meshes are merged into this one array.
    std::vector<Bone> bones;
    // Optional "rest bone" index: a root whose bindPose/inverseBind are identity and that no clip drives.
    // Used only for vertices with no valid weights so they stay in place in model space under the skinning pipeline. -1 means none.
    int32_t restBone = -1;
};
```

`Mesh` gains:

```cpp
class Mesh {
    public:
        // ... existing fields ...

        std::optional<Skeleton> skeleton;
        std::vector<AnimationClip> clips;
        // CSR representation of vertex influences; valid only when skeleton exists:
        // Vertex v's influences are influences[influenceOffsets[v] .. influenceOffsets[v + 1]).
        // influenceOffsets.size() == vertices.size() + 1.
        std::vector<uint32_t> influenceOffsets;
        std::vector<VertexInfluence> influences;

        // Incremented whenever loadModel/loadObj replaces geometry or animation data.
        uint64_t revision = 0;
};
```

Data invariants (guaranteed by the loader, assertable at runtime):

1. When `skeleton` exists, `influenceOffsets.size() == vertices.size() + 1`,
   `influences` is non-empty with monotonic offsets and a final entry equal to
   `influences.size()`; each vertex has non-negative weights normalized to 1,
   and bone indices are within `bones`. **The per-vertex influence count is
   uncapped and is never truncated.** A vertex with no valid weights binds to
   `restBone` (weight 1); the loader appends a rest bone when needed.
2. `bones` are ordered parent before child; roots have no ordering dependency
   among themselves. Input with a cyclic dependency fails to load. Bone count
   has no engine cap; it is limited only by `uint32_t` indices and memory/device
   buffer range.
3. Animation channels may reference only real bones, never `restBone`; at most
   one channel exists per `(bone, path)`, and `times` within a channel are
   strictly increasing and non-negative.
4. Names in `clips` are unique; clips with empty channels (no usable keyframes)
   are discarded on load. Duplicate source names get `#2`, `#3`, … appended in
   order of appearance, with a warning.
5. `loadModel` / `loadObj` replace `vertices/faces/...` and
   `skeleton/clips/influenceOffsets/influences` as a whole and increment
   `revision`. Directly editing public containers does not trigger a revision
   change; runtime animation binding is responsible only for loader-managed
   replacements.
6. A `Mesh` with a `skeleton` may still contain fully non-skinned geometry (all
   such vertices use `restBone`, or the whole mesh is `restBone`); models
   without bones do not create a `skeleton` and use the existing static path.

Coordinate-space conventions (the most important point during import):

- **Skinned vertices are not transformed by node transforms.** They remain in
  bind pose and share model space with bones and inverse bind matrices.
  Non-skinned meshes still flatten through the existing `appendNode` logic.
- If a source format's skinned vertices are in a different space, the loader
  must normalize vertices, bones, and inverse bind matrices together into model
  space; it must not change only one side.
- Bind-pose bone world matrices can be derived top-down from the `bindPose`
  local TRS; for each joint bone, prefer the inverse bind matrix supplied by
  the source file (Assimp's `aiBone::mOffsetMatrix`). If "bind world matrix ×
  inverse bind matrix" deviates significantly from identity, warn only and do
  not silently rewrite the data (some assets legitimately have a first-frame
  pose that differs from the bind pose).
- Root motion is not extracted: root bone animation acts directly in model
  space; the object's `Transform` is unaffected.

## 5. AnimatorProp and playback semantics

### 5.1 Public interface

New header `src/engine/objects/properties/AnimatorProp.hpp`; generated classes
call `registerProperty(AnimatorProp)` per the existing generation spec. Control
field names remain as already agreed in the documentation:

```cpp
class AnimatorProp {
    public:
        // Writable by scripts/generated code.
        std::string clip;          // Empty = no clip; show the bind pose
        float speed = 1.0f;        // 1 = normal speed; 0 = pause advancement; negative = reverse
        bool loop = true;
        bool autoplay = true;      // Whether to start playing automatically on first bind or clip switch

        // Runtime state, read-only.
        double time() const;       // Time within the current clip (seconds)
        double duration() const;   // Current clip duration; 0 when there is no clip
        bool playing() const;
        bool finished() const;     // True only after non-looping playback reaches the end

        // Playback control: registers a pending command, executed by the next animation step.
        void play(const std::string& clipName = std::string());
        void pause();
        void stop();
        void seek(double seconds);

    private:
        friend class AnimationRuntime; // Advanced internally by the engine
        enum class Command : uint8_t { None, Play, Pause, Stop };
        Command command_ = Command::None;
        bool seekPending_ = false;
        double seekTime_ = 0.0;
        double time_ = 0.0;
        double duration_ = 0.0;
        bool playing_ = false;
        bool finished_ = false;
        bool stopped_ = true; // Not started/stopped; the next play restarts from the directional start
};
```

Design trade-off: `playing/time/...` are not writable public fields, avoiding
the ambiguity of a script and the engine each writing part of the state; use
methods to pause, stop, or seek. `clip/speed/loop/autoplay` remain fields,
preserving compatibility with generated code and script usage in the
documentation.

### 5.2 Semantics

| Case | Behavior |
| --- | --- |
| First binding (`Mesh` first becomes available or is replaced) | Resolve `clip` by name. On success, `duration = clip.duration`, `time = 0`, `finished = false`, `playing = autoplay`. When `autoplay` is true and playback must start from the "start", use `duration` if `speed < 0 && !loop`; otherwise use 0. |
| Changing the `clip` field to a new name | Treated as a clip switch: reset `time` and `finished`, update `duration` from the new clip's duration, and set `playing = autoplay`; switching does not blend. |
| `clip` is empty | Rest pose (rest-pose palette), `playing = false`, `finished = false`, `duration = 0`, `time = 0`. The first clip is never auto-selected. |
| `clip` is non-empty but not present in the model | Warn once and treat it as no clip (rest pose); playback recovers after `clip` is changed to an existing name. |
| Changing only `autoplay` | Does not change the current playback state; it takes effect only on the next first bind/clip switch. |
| Changing only `speed` / `loop` | Does not reset `time`. Setting `loop` to true clears `finished`, but does not resume playback. |
| `play(name)` | If `name` is non-empty, set `clip = name` (which may trigger a switch). If the clip is stopped, finished, or was just switched, restart from the direction's start; if it is only paused mid-clip, continue from the current `time`. Without a valid clip, warn only and do not change state. |
| `pause()` | `playing = false`; `time` is retained. A later `play()` continues from the current time. |
| `stop()` | `playing = false`, `time = 0`, `finished = false`, `stopped_ = true`; the next `play()` restarts from the direction's start. |
| `seek(t)` | Clamp `time` to `[0, duration]`, clear `finished`, set `stopped_ = false`, and leave `playing` unchanged. |
| Multiple control methods in one frame | The last of `play`/`pause`/`stop` overrides the earlier ones; `seek` is a separate command applied after playback control, so `seek` and `play` can be combined in the same frame. |
| Advancing (`loop = true`) | `time += dt * speed`; take modulo `duration` and normalize into `[0, duration)`; `finished` is always false. |
| Advancing (`loop = false`) | Clamp to `[0, duration]`; stop when `speed > 0` reaches `duration` or `speed < 0` reaches 0, then set `finished = true` and `playing = false`. |
| `speed == 0` | Time does not advance; `playing` stays true if it was playing. |
| `duration == 0` | No advancement; with `loop = false`, treat it as finished (`playing = false`, `finished = true`). |

Additional notes:

- Per animation-step order: resolve/switch clip → apply playback control
  commands (`play`/`pause`/`stop`) → apply `seek` → advance time. `seek` does
  not change `playing`, so `play()` + `seek(t)` can position at `t` and keep
  playing in the same frame.
- Loop wrapping uses `fmod`; add one `duration` to a negative time produced by
  negative speed so wrapping is correct for negative `speed` too.
- For a clip with `loop = false` and `speed < 0`, the "start" is `duration` and
  the "end" is 0; once finished, `play()` plays backward from `duration` again.
- With no clip or on binding failure, the animator still keeps its runtime
  state; rendering uses the rest-pose palette.
- Warnings must be throttled (once per object or failed clip name) to avoid
  flooding stderr every frame.

### 5.3 Update timing and binding

While traversing 3D objects, `Engine::Impl` advances each object's animation
after its own `onUpdate` and before its children:

```text
updateObjectsRecursive(object, dt):
    object->onUpdate(dt)
    stepAnimator(object, dt)        // new
    for child in const_children / dynamic_children: updateObjectsRecursive(child, dt)
    object->onReversedUpdate(dt)
```

- Changes to `clip`, calls to `pause()`, and the like in a script's `onUpdate`
  take effect within the same logical step; changes in `onInit`, `onStart`, or
  constructors take effect at the first `stepAnimator`.
- Changes in `onReversedUpdate` or `onRender` take effect starting with the next
  logical step.
- Only 3D objects with an `AnimatorProp` participate; 2D objects are not
  processed. An object without a `MeshProp` gets one warning and is skipped.
- Binding is lazy: `AnimationRuntime` keeps engine-side state for each
  `AnimatorProp`, recording the bound `Mesh*` and its `revision`. On first
  execution or when `revision` changes, it re-resolves `clip` and allocates
  pose buffers. This also covers the existing pattern where a behavior script
  only calls `mesh.loadModel(...)` in `onInit`; no explicit binding by
  `AnimatorProp` is required.
- Rendering may happen before the first `stepAnimator` (the generated project's
  render thread starts first). In that case the renderer cannot obtain a valid
  animation palette and uses the rest-pose palette computed directly from
  `Mesh`; the result is equivalent to animation time 0, with no crash and no
  partially written data.

### 5.4 Relationship with `sceneMutex_`

- The logic thread reads and writes `AnimatorProp` and engine-side animation
  state while `Engine::update` holds the lock; script edits to animation fields
  happen under the same lock.
- While `render()` holds the lock, the render thread copies every palette it
  needs into a `RenderItem` snapshot of its own; after releasing the lock it
  uses only the snapshots and the immutable palette data in `GpuMesh`.
- The per-frame palette buffer is written after waiting for the current slot's
  fence, so it never overwrites the previous frame's data still in use on the
  GPU (double buffering, same as the existing camera/lighting UBOs).

## 6. Pose evaluation

This runs once per animator per logical step (also while paused, so rendering
always has the latest pose):

```text
1. Resolve/switch the clip, apply pending commands, advance time, and handle looping or finishing (see §5).
2. Initialize local poses:
     localT[i] = bones[i].bindPose.translate
     localR[i] = bones[i].bindPose.rotate
     localS[i] = bones[i].bindPose.scale
3. For each channel of the current clip, sample at time and overwrite the corresponding component of the corresponding bone.
   A (bone, path) without a channel keeps the bind local value.
4. Compute world matrices in bone order (parent before child):
     world[i] = (parent >= 0 ? world[parent] : I) * composeTRS(localT, localR, localS)
5. Skinning matrix table:
     palette[i] = world[i] * mat4(bones[i].inverseBind)
     If restBone >= 0: palette[restBone] = I (not overwritten by clips and not part of the world chain above)
6. Save as a new palette snapshot (float matrices, column-major).
```

Sampling rules (`t` is clamped between the first and last keyframes; outside
the range, take the value of the first or last keyframe):

- **Step**: take the value of the keyframe at the start of the interval;
- **Linear**: interpolate translation/scale linearly per component; rotations
  use shortest-arc quaternion `slerp` (flip the second quaternion first when
  the dot product is negative), then normalize the result;
- Binary-search keyframes (`upper_bound(times, t) - 1`); a clip's channel count
  is typically bone count × 1–3, so per-channel search is sufficient.
- Current time is a `double` clamped between the first and last keyframe times;
  the binary search must also compare that `double` with the `float` keyframe
  times (with a custom comparator) and must not narrow the time to `float`
  first: when the time is slightly before the end but rounds to the end's float
  value, the lookup lands on `end()` and pushes the successor index past the
  keyframe array. If the result still falls outside the first/last keyframe,
  fall back to the nearest keyframe.
- Composition order is fixed as `T * R * S`; quaternions are normalized first to
  avoid numerical drift from imported data.
- The entire evaluation depends only on `Skeleton`, `AnimationClip`, and
  runtime state and does not touch the renderer; it can live in a separate
  internal module `src/engine/animation/AnimationRuntime.*` and be unit-tested
  without a window.
- Complexity: `O(bones + channels · log keyframes)` per animator per step;
  rasterization's per-vertex skinning runs on the GPU, and ray tracing's
  per-vertex skinning only happens in ray tracing mode.

## 7. Import and data loading

### 7.1 Assimp path (glTF/GLB, FBX, PMX/PMD, and others)

`Mesh::loadModel` continues to use Assimp for non-`.egm` files, but adds a
skeleton branch when assembling the `Mesh`:

1. **Identify skinned meshes**: meshes with `aiMesh::mNumBones > 0` are skinned;
   the rest are handled as before.
2. **Build the skeleton forest**:
   - Collect the nodes named by every `aiBone` referenced by skinned meshes;
     include those nodes and their ancestors up to the scene root in the bone
     set (ancestors may only be Armature/Root, but they count as bones and can
     be animated). Sort parent-first with DFS to produce an array where
     `parent < own index`.
   - Non-joint ancestor nodes also need inverse bind matrices (for palette
     completeness; they are generally not referenced by weights): use the
     inverse of the bind world matrix. For actual joint bones referenced by
     weights, prefer `aiBone::mOffsetMatrix`.
   - Multiple skeletons and multiple skinned meshes are merged into a single
     `Skeleton`; do not assume a single root bone.
3. **Do not bake node transforms into skinned vertices**: normalize vertices,
   bones, and inverse binds into model space per the coordinate conventions in
   §4. Non-skinned meshes keep the existing `appendNode` flattening. Record the
   vertex start index when appending vertices so weight indices can be
   remapped.
4. **Weights**: for each local vertex of each skinned mesh, collect all
   `aiBone` contributions (`mVertexId`/`mWeight` from `mWeights`); discard
   non-positive or non-finite weights; merge duplicate contributions for the
   same bone first; **keep every remaining influence without truncation**;
   sort by descending weight and ascending bone index, then renormalize; mark
   vertices whose weight sum is 0 as having no valid weights. Write the final
   result as CSR aligned with global vertices: `influenceOffsets` +
   `influences`.
5. **Rest bone**: if the same `Mesh` has vertices with no valid weights
   (including vertices of non-skinned meshes appended from the same file),
   append a `restBone` that is a root with identity `bindPose` and
   `inverseBind`; point weightless vertices at it and set their weight to 1.
   There is no engine cap on bone count, and no threshold truncates or rejects
   bones. Isolated parts that no weight uses and no clip drives do not
   automatically follow rigidly (out of v1 scope).
6. **Animation clips**:
   - Iterate `scene->mAnimations`; take the name from `aiAnimation::mName`, or
     use `Clip<index>` when it is empty; deduplicate per §4 after loading.
   - Process only translation/rotation/scale channels whose target node is in
     the bone set; ignore node animations whose target is outside the set
     (including non-skinned meshes, lights, cameras, and so on), and warn once
     per model in total.
   - Convert times to seconds: `t = keyTime / ticksPerSecond` (treat
     `ticksPerSecond <= 0` as 1); sort, drop negative times, and merge duplicate
     times (keep the later value).
   - Normalize rotation keyframes; store interpolation uniformly per channel as
     Step or Linear (`aiAnimInterpolation_Step` → Step, everything else →
     Linear). If mixed interpolation flags appear in one channel, downgrade to
     Linear and warn once; cubic spline tangents have already been discarded by
     Assimp, so also treat them as Linear and warn once, without claiming to
     recover the source curve.
   - `duration` is the maximum last-keyframe time across all channels; discard
     clips with no usable channels.
7. **Finalize**: `revision++`; models with no bones or animation keep exactly
   the same static data layout as today.

Known limitations (logged as warnings):

- Rigid node animation (meshes with no skin weights, driven only by node
  transforms) does not play;
- morph/weight animation channels are ignored;
- node transforms with shear or non-decomposable matrices are approximated as
  TRS (v1 local poses store only TRS);
- Assimp 5.4.3's glTF2 importer does not retain the sampler's `STEP` flag when
  generating keyframes and discards `CUBICSPLINE` tangents; glTF animation
  through the Assimp path is treated as Linear. Fidelity requires reading
  animation samplers directly with cgltf later.

### 7.2 `.egm` path

`.egm` currently stores only geometry, materials, textures, and the node
hierarchy, and it flattens the hierarchy on load. Skeleton/animation support is
added as an **optional extension**, under the principle that old files behave
exactly as before and new files extend the same container:

- The container header minor version goes from 0 to 1 (old loaders read only
  the major version, can parse geometry, and skip unknown chunks; old loaders
  will not play animation and do not guarantee correct poses for skinned
  nodes);
- new optional chunks `SKEL` (bones, parent indices, bind TRS, inverse bind
  matrices, name table) and `ANIM` (clips, channels, keyframe times/values);
- `GEOM` gains optional attribute semantics `JOINTS_0` / `WEIGHTS_0`; the mesh
  layout in `META` uses optional fields to specify skinning and inverse bind
  sources;
- skinned node instances no longer bake node transforms; without the extension
  chunks, the path is identical to today;
- `tools/egm_pack.py` gains write support and skeleton/animation summaries for
  `--info`; glTF/FBX files are not required to be converted to `.egm`.

`.egm` skeletonization is scheduled late in the milestones; until then, loading
animated models through the Assimp path is enough to support the engine, editor
preview, and generated projects.

### 7.3 Material parameter loading (Assimp path)

The model reader populates `MeshMaterial` in the following priority order so
that PBR/MMD materials do not all fall back to the default roughness of 0.5:

- **Base color and opacity**: prefer `AI_MATKEY_BASE_COLOR` (RGBA with alpha);
  otherwise read `COLOR_DIFFUSE`. Multiply by `AI_MATKEY_OPACITY` only when the
  diffuse property has no alpha (for example, MMD's `aiColor3D`), so glTF's
  `baseColorFactor.a` is not squared.
- **Alpha mode**: when glTF's `alphaMode` is available, `BLEND` → `Blend`,
  `MASK` → `Opaque` + `alphaCutoff`, and `OPAQUE` → `Opaque` with alpha set to
  1 and cutoff 0. For non-glTF materials, use `Blend` when opacity < 1 and
  `Opaque` otherwise (keeping the default 0.5 cutoff for texture alpha
  clipping).
- **Metallic**: read `AI_MATKEY_METALLIC_FACTOR`, defaulting to 0.
- **Roughness**: use `AI_MATKEY_ROUGHNESS_FACTOR` →
  `1 - AI_MATKEY_GLOSSINESS_FACTOR` → derive from the `AI_MATKEY_SHININESS`
  exponent: `roughness = (2 / (n + 2))^(1/4)` (the engine shader squares
  roughness into GGX alpha). MMD/PMX have no roughness or exponent, only
  `AI_MATKEY_SHININESS_STRENGTH` (PMX's specularity): when the specular color
  is black, treat it as no specular highlight and set roughness = 1; otherwise
  use the same formula scaled by the strength. Fall back to 0.5 only when no
  format provides any parameter.
- **reflectionColor**: use `AI_MATKEY_COLOR_SPECULAR` when present; otherwise
  use `mix(0.04, baseColor, metallic)` as F0 for the metallic workflow.
- **Normal strength / IOR**: read glTF normal-map `$tex.scale` and
  `AI_MATKEY_REFRACTI`.
- **ORM textures**: prefer `aiTextureType_DIFFUSE_ROUGHNESS` / `METALNESS`
  (glTF's metallicRoughness map: G = roughness, B = metallic); fall back to
  `aiTextureType_LIGHTMAP` when absent. If a glTF's occlusion and
  metallicRoughness are different textures, v1 uses only metallicRoughness and
  does not merge the R channel for now.
- `.pbr` sidecars override the same-named material after the reads above,
  with behavior unchanged.

## 8. Rendering

### 8.1 Shared skinning definition

- Each palette entry is a `mat4` (64 bytes, column-major), indexed identically
  to `Skeleton::bones`; the `restBone` entry is always identity.
- Blend matrix for vertex `v`: `M_v = Σ_j w_j · palette[bone_j]`.
- Position: `p' = M_v · vec4(p, 1)`; normal: `n' = normalize(mat3(M_v) · n)`,
  then multiplied by the object's `model` normal matrix. GPU and CPU use
  exactly the same formulas.
- Normals use the upper-left 3×3 of the blend matrix rather than the inverse
  transpose. This is exact for rigid transforms and uniform scaling and
  approximate for non-uniform bone scaling; v1 accepts this, and later a normal
  matrix can be added alongside the palette or dual-quaternion skinning
  adopted.
- Vertex weights are normalized at load time, and shaders do not renormalize
  them; the `restBone` entry is a valid identity matrix.
- Palette entry count equals bone count (including `restBone`), with no fixed
  cap; the per-frame palette buffer size for each skinned object is computed
  from the actual bone count (`bone count * 64` bytes). It is limited only by
  the Vulkan device's `maxStorageBufferRange` and available video memory;
  exceeding the limit produces a clear error instead of truncation.

### 8.2 Rasterization path

**Geometry and GPU buffers**

- `GpuMesh` keeps the original `Vertex` buffer (position/normal/UV, 32 bytes).
  Meshes with bones additionally create two buffers:

  | Vertex input binding | Contents | Stride | Attribute location |
  | --- | --- | --- | --- |
  | binding 0 | `Vertex`: position / normal / uv | 32 | 0, 1, 2 (existing) |
  | binding 1 | Per-vertex influence range `uvec2(first, count)` | 8 | 3 (`R32G32_UINT`) |

  - The range buffer is built from `Mesh::influenceOffsets`
    (`first = offset[v]`, `count = offset[v+1] - offset[v]`).
  - All influence entries are uploaded as a separate SSBO:
    `GpuInfluence { uint32_t bone; float weight; }` (8 bytes), built directly
    from `Mesh::influences`; bound at `set=1, binding=1`.
  - Binding 1 and the influence SSBO are used only by skinning pipelines; the
    static pipeline and static vertex layout are unchanged. Influence count is
    not expressed in vertex attributes, so there is no truncation at a limit
    such as four influences.
- `GpuMesh` also caches `restPalette` (computed from bind local TRS per §6) and
  the two buffer handles; `ensureMesh` creates them lazily.

**Pipeline variants**

- Each skinning-capable shader creates 3 additional raster pipelines: opaque,
  transparent back, and transparent front (matching the existing 3 variants).
  They use the same push constants and render pass, but the skinning pipeline
  layout (`set=0` original layout + `set=1` skinning layout) and skinning
  vertex input (binding 0 + binding 1, attributes 0..3).
- Shaders without skinning capability still have only the original 3 static
  pipelines.
- The OIT path currently uses the default shader
  (`mesh.vert.spv` + `mesh_oit.frag.spv`) unconditionally. Add a default
  skinning OIT pipeline (`mesh_skin.vert.spv` + `mesh_oit.frag.spv`);
  transparent submeshes select the static or skinning OIT pipeline based on
  `RenderItem::skinned`.
- Draw grouping extends from `shaderIndex` to `(shaderIndex, skinned)`, binding
  the matching pipeline on change. Each skinned object also needs its own
  skinning descriptor set at `set=1` (see below).

**Descriptor layout (new set 1)**

The existing `set = 0` is completely unchanged (camera dynamic UBO, lighting,
textures). Add `set = 1`, used only by skinning pipelines:

| binding | Type | Stage | Contents |
| --- | --- | --- | --- |
| 0 (new) | `STORAGE_BUFFER` | Vertex | Current object's palette, `mat4 boneMatrices[]`, sized by bone count |
| 1 (new) | `STORAGE_BUFFER` | Vertex | All vertex influences of the current object, `GpuInfluence influences[]` |

- `set=1` uses no dynamic offset: each skinned object gets one descriptor set
  per frame; `binding 0`'s `VkDescriptorBufferInfo.offset` points into that
  object's region of the current frame's palette buffer with
  `range = boneCount * 64`, and `binding 1` binds the object's influence SSBO
  (`range = influenceCount * 8`). Thus there is no fixed palette interval and
  no placeholder slots are needed.
- Each object with `RenderItem::skinned == true` in the current frame gets a
  palette region; regions are aligned up to
  `minStorageBufferOffsetAlignment` and packed sequentially. The frame buffer
  grows on demand (rebuilt after `vkDeviceWaitIdle`), with no fixed slot
  count.
- Skin descriptor sets come from each frame slot's own descriptor pool: after
  waiting for the current slot's fence, reset the pool, allocate and write
  descriptors for the current skinned object count, and use them while
  recording. Before the next frame overwrites them, no command references
  those sets. If pool capacity is insufficient, grow it on demand (rebuild the
  pool).
- Descriptor range is limited only by Vulkan `maxStorageBufferRange`; if a bone
  array's palette exceeds the device limit, report a clear rendering error
  rather than truncating bones or weights.

**Shader configuration and default shaders**

- `ShaderConfig` adds optional `skinVertex` and `skinFragment`:

  ```json
  {
      "vertex": "mesh.vert.spv",
      "fragment": "mesh.frag.spv",
      "skinVertex": "mesh_skin.vert.spv"
  }
  ```

  When `skinFragment` is omitted, `fragment` is used; a non-empty `skinVertex`
  means skinning is supported. The existing string key/value parser can parse
  these fields unchanged. If `skinVertex` is configured but the file is
  missing, warn and disable skinning for that shader; `save/toJson` must
  round-trip these fields.
- Custom skinning shader contract: vertex input is at location 3
  (`uvec2 inInfluenceRange`, from binding 1); `set=1, binding=0` is the palette
  SSBO and `set=1, binding=1` is the influence SSBO; push constant semantics
  are unchanged; `skinFragment`'s output interface matches the static fragment
  shader. Editor validation warns for a "skinned mesh + shader without
  `skinVertex`".
- The default `assets/shaders/src/mesh.vert` gains `SKINNING` conditional
  compilation; the default `assets/shaders/mesh.json` gains
  `"skinVertex": "mesh_skin.vert.spv"`. CMake adds an output that compiles
  `mesh_skin.vert.spv` from the same `mesh.vert` with `-DSKINNING=1`; the SDK
  default asset templates carry it as well. The fragment shader is unchanged
  (it consumes only `fragNormal/fragWorldPosition/fragTexCoord`).

  The key part of the vertex shader:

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

  // inside main:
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

**RenderItem and selection**

```cpp
struct RenderItem {
    // ... existing fields ...
    bool skinned = false;                 // Whether skinning is actually used
    std::vector<glm::mat4> skinPalette;   // Snapshot copied under the lock; empty when not skinned
};
```

- `skinned` is true when the `GpuMesh` has bone/influence data and the shader
  supports skinning;
- palette source priority: the animator palette for the current
  `Mesh::revision` (if already evaluated) → otherwise `GpuMesh::restPalette`
  (when there is no `AnimatorProp`, the first logical step has not run, or
  `clip` is empty or missing);
- if the mesh has bones but the shader cannot skin: warn once, draw using the
  original static pipeline and bind-pose vertices with `skinned = false`; the
  ray tracing branch also uses the rest pose based on this flag, keeping both
  paths consistent. The animator still advances in the background, and
  `AnimatorProp` state queries are unaffected;
- when bones are present and the shader supports skinning, the skinning
  pipeline is used even without an `AnimatorProp` (palette = rest pose), so
  assets whose rest pose is not identity display correctly.

**Draw flow**

- On a camera switch, bind the `set=0` descriptor set once with the existing
  `pipelineLayout_` and a single dynamic offset; static drawing follows the
  current path exactly.
- Before a skinned draw: switch to the skinning pipeline (if
  `(shaderIndex, skinned)` changed), bind the object's skinning descriptor set
  at `set=1` with `skinnedPipelineLayout_` (`set=0` keeps the camera bindings;
  their layouts only need to be compatible), bind the range buffer to binding
  1, and draw all submeshes of the object with push constants and indices;
  switching the pipeline layout does not affect the already-bound `set=0`.
- The OIT transparent stage works the same way: each transparent object selects
  the default static or skinning OIT pipeline according to `skinned`; when
  skinned, bind its own skinning descriptor set at `set=1` and bind the range
  buffer.
- The remaining draw logic for color/transparency/materials is unchanged.

### 8.3 Ray tracing path

- `buildRayTracingScene(items)` still runs inside `sceneMutex_` every frame;
  ray tracing uses CPU skinning and needs no changes to `rt.comp` or the
  `RtTriangle`/`RtMaterial` layouts.
- For triangle corners of `item.skinned == true`, use `item.skinPalette` with
  the §8.1 formulas to obtain model-space position/normal first, then multiply
  by `item.model` and the object normal matrix; unskinned objects use the
  existing logic.
- Material parameters and texture indices are unchanged; CPU-skinned normals
  use the same `mat3(M_v) * n` convention as the GPU vertex shader and are
  normalized.
- For skinned meshes without vertex normals, face normals still fill in the
  result after the skinned positions are computed.
- Multiple cameras/Canvases share the same `items` and palette snapshot; CPU
  skinning runs once per object per frame.
- When `item.skinned` is false (for example, a custom shader lacks
  `skinVertex`), ray tracing also uses the bind pose, matching the rasterization
  fallback.

### 8.4 Frame lifecycle and thread timing

1. `Engine::update(dt)` (logic thread, holds `sceneMutex_`): script updates →
   `stepAnimator` updates runtime state and the palette snapshot.
2. `Engine::render()` (render thread): under the lock, run `onRender`, collect
   3D `RenderItem`s (copy palette snapshots, determine `skinned`), and call
   `ensureMesh`; if ray tracing is enabled, rebuild the CPU scene; release the
   lock.
3. Ensure camera UBO capacity (existing logic); if needed,
   `vkDeviceWaitIdle` and rebuild frame buffers/descriptor pools/descriptor
   sets. Skinning palette buffers and per-frame skin descriptor pools each grow
   as needed without changing `set=0` resources.
4. Wait for the current frame slot's fence and acquire a swapchain image; write
   the current frame's camera/light UBOs.
5. For the current frame's skinned objects, compute palette region offsets in
   order and write them to the palette buffer; reset the current frame's skin
   descriptor pool, allocate and write a `set=1` descriptor set for each object
   (palette region + influence SSBO). Skip this step when there are no skinned
   objects.
6. Record and submit the command buffer (rasterization or ray tracing).

The palette buffer and skin descriptor sets of each frame slot are not reused
before the corresponding fence; the logic thread and render thread do not share
mutable `AnimatorProp`/palette memory. Static scenes allocate no palette
regions and do not use `set=1`, leaving the existing static drawing path
unchanged.

## 9. Code touchpoints

| File | Change |
| --- | --- |
| `src/engine/objects/properties/Skeleton.hpp` (new) | `Bone / VertexInfluence / AnimationPath / AnimationInterpolation / AnimationChannel / AnimationClip / Skeleton` |
| `src/engine/objects/properties/AnimatorProp.hpp` (new; possibly with `.cpp`) | §5.1 public interface, control methods, read-only runtime accessors |
| `src/engine/animation/AnimationRuntime.hpp/.cpp` (new, internal) | Sampling (Step/Linear), clip lookup, runtime advancement, pose evaluation, bind world matrices and `restPalette`, `blendSkinMatrix`, and other shared CPU functions |
| `src/engine/objects/properties/Mesh.hpp` | `skeleton / clips / influenceOffsets / influences / revision` |
| `src/engine/objects/properties/Mesh.cpp` | `loadObj` clears animation data and increments revision; any geometry replacement preserves the invariants |
| `src/engine/objects/ModelLoader.cpp` | Assimp skeleton forest, weights/influences, clip extraction; skinned meshes skip node flattening; `restBone`; revision |
| `src/engine/objects/EgmModel.cpp` | Optional `SKEL`/`ANIM` chunks, `JOINTS_0`/`WEIGHTS_0` attributes, skinned nodes not flattened |
| `src/engine/Engine.cpp` | `stepAnimator` in `updateObjectsRecursive`; shader JSON's `skinVertex/skinFragment`; skinning pipeline layout (`set=0` + `set=1`) and OIT skinning pipeline; `set=1` layout/per-frame descriptor pool/descriptor writes; per-frame palette buffer and capacity growth; `ensureMesh` range buffer, influence SSBO, and `restPalette`; `collectRenderItems` snapshots and selection; skin descriptors and binding 1 in `recordCommandBuffer` / `recordOitPass`; CPU skinning in `buildRayTracingScene`; cleanup paths |
| `src/engine/Engine.hpp` | No public signature changes (generated classes include the new headers directly) |
| `assets/shaders/src/mesh.vert`, `assets/shaders/mesh.json`, `CMakeLists.txt` | `SKINNING` vertex variant, `skinVertex` added to the default configuration, `mesh_skin.vert.spv` build rule and asset |
| `tools/egm_pack.py` | `SKEL`/`ANIM` writing and info output (later phase) |
| SDK/editor (later) | SDK headers package `Skeleton.hpp`/`AnimatorProp.hpp`; preview objects carry `AnimatorProp`; the Inspector reads `Mesh::skeleton` and `clips`; import validation warnings; default shader templates include the skinning variant |

New public types must be exported per the SDK shared library plan (including
`ENGINEG_API`; this will be handled when the SDK lands).

## 10. Validation, errors, and limits

| Case | Handling |
| --- | --- |
| Bone parent index out of range/cyclic, or parent index not less than the bone's own index | Load failure (`std::runtime_error`) |
| Very large bone/influence counts | No engine cap and no truncation; if the Vulkan device's descriptor range or memory capability is exceeded, loading and rendering report a clear error |
| Channel bone index out of range (file data) | Treated as a file error for `.egm`; data produced by importers is filtered/warned during loading |
| Channel `times` empty, non-increasing, or containing negative values | Sort/drop/merge on import with warnings; `.egm` validation fails |
| Weights non-finite, negative, or all zero | Filter invalid weights; vertices with no valid weights bind to `restBone`; renormalize weights |
| Any number of per-vertex influences | Merge per-bone contributions, keep all, and normalize; no truncation or warning |
| Duplicate clip names | Append `#2`, `#3`, … and warn |
| Clip with no usable channels | Discard and warn |
| `AnimatorProp` without `MeshProp` | Warn once at runtime and skip |
| Mesh has no bones/animation but the object has an `AnimatorProp` | The animator warns once and treats it as rest; static drawing is unaffected |
| `clip` does not exist | Warn once and show the rest pose; recovers after switching to a valid name |
| Skinned mesh uses a shader without `skinVertex` | Warn once; static bind-pose fallback; editor validation warns |
| Bind world matrix × inverse bind deviates significantly from identity | Diagnostic warning; do not modify data, continue using the supplied matrices |
| Rendering before the logic thread advances | Use the rest-pose palette; do not read incomplete data |
| Model with no bones/animation | Do not create `skeleton/influences/clips`; the static path behaves as before |

Performance bounds: the palette and influence table use GPU buffer space
linearly with the actual data size; each vertex's influence loop count equals
its actual influence count, and CPU evaluation depends only on bone count and
channel count. Many influences or many bones naturally make it slower, but
weights are never lost and meshes are never rejected.

## 11. Testing and acceptance

### 11.1 Headless math and state tests

An `animation_tests` target can be added that creates no window (links
`engineg` and glm, does not start Vulkan):

- Bind pose: `restPalette` is identity for consistent assets; for inconsistent
  assets, results follow the formula consistently;
- rotate a two-bone chain by known angles and verify world matrices, the
  palette, and weighted vertex positions/normals;
- Sampling: Step, Linear, shortest-arc quaternion slerp, and keyframe endpoint
  clamping; missing channels keep bind local values;
- Playback: looping with positive/negative time, non-looping forward
  completion, non-looping reverse playback, `speed = 0`, `duration = 0`;
- Controls: `autoplay`, directly renaming `clip`, `play(name)`, `pause`,
  `stop`, `seek`, and override order for multiple commands in one frame;
- Data: merging and normalizing any number of weights (including more than 8
  influences without truncation), CSR and palette for many bones (including
  1024+), weightless vertices falling back to `restBone`, and rebinding when
  `revision` changes;
- Loader: a small glTF/GLB with 2 bones and a clip, mixed weightless meshes,
  multiple skeletons, missing shader capability, and similar scenarios.

### 11.2 Rendering and integration acceptance

- glTF character with the default shader: rest pose, autoplay, looping, speed
  changes, pause, reverse playback, and `seek` all behave correctly;
- switching clips in `onUpdate` takes effect in the current frame; switching in
  `onReversedUpdate` takes effect on the next frame;
- transparent skinned meshes remain palette-driven through the OIT path;
- enable/disable camera `rayTracing` in the same scene: skinned silhouettes and
  poses match between rasterization and ray tracing;
- multiple cameras/Canvases bound to the same character: one evaluation,
  consistent views;
- custom shader: animation works with `skinVertex`; without it, fall back to
  the static bind pose with only one warning;
- editor preview (later): scene preview uses the SDK's default skinning shader,
  and the Inspector lists the model's clips with immediate preview selection;
- concurrency: continuous `update` on the logic thread and `render` on the
  render thread, with no data races or validation layer errors.

Acceptance criteria: models with skeletal animation can be imported, generated,
compiled, and run directly; scripts are not needed for animation evaluation;
scripts control playback solely through `AnimatorProp` fields and methods;
`src/test` samples and existing static model behavior do not regress.

## 12. Implementation milestones, risks, and open questions

### 12.1 Milestones

1. **M1 Data and CPU evaluation**: `Skeleton.hpp`, `AnimatorProp`,
   `AnimationRuntime`, `Mesh` extensions, Assimp loading
   (skeleton/weights/clips), `Engine::update` advancement, and headless tests.
   At this stage only palette values can be verified; rendering is unchanged.
2. **M2 Rasterization skinning**: range buffer, influence SSBO, `set=1` skin
   descriptors, per-frame palette buffer, default `mesh.vert` skinning variant,
   and OIT skinning; complete visible playback of skinned models and fallback
   warnings.
3. **M3 Ray tracing and stability**: CPU skinning in `buildRayTracingScene`,
   rasterization/ray tracing consistency verification, capacity growth, and
   cleanup paths; integrate the default assets and samples.
4. **M4 Ecosystem integration**: `.egm`'s `SKEL/ANIM` and `egm_pack.py`, SDK
   headers, and editor preview/validation (depends on the editor's own
   implementation progress).

### 12.2 Risks and mitigations

- **Bind-space differences across exporters**: glTF/FBX/PMX do not use
  identical space conventions for skinned vertices, bones, and inverse binds.
  Mitigation: explicitly normalize into model space at load time; add bind
  consistency diagnostics and sample tests for at least two formats.
- **Validation layer errors in skinning pipelines and descriptor layouts**:
  `set=0` is unchanged, while `set=1` and a second pipeline layout are added;
  each skinned object's descriptor range/offset, per-frame descriptor pool
  reset, and palette buffer double buffering must all be correct. Mitigation:
  keep the static path unchanged and cover raster/OIT/ray tracing scenes with
  validation layers.
- **CPU/GPU result divergence**: normal conventions, column-major matrices,
  weight normalization, and world matrix order can all cause the two paths to
  disagree. Mitigation: share one set of test skeletons and values, fix the
  formulas in headless tests, and check against ray tracing screenshots/values.
- **Custom shader compatibility**: shaders in existing projects without
  skinning capability can only fall back statically. Mitigation: editor hints
  during generation/validation, and documentation of the `skinVertex` contract
  and input layout.
- **Performance**: ray tracing's per-frame CPU skinning cost scales linearly
  with triangle count; the logic thread resamples every frame. v1 accepts
  this; later, caching sampling results for rest/paused states or moving
  palette evaluation to a dedicated thread (without changing the data
  contract) can be considered.

### 12.3 Open questions

1. Whether it is worth reading glTF CUBICSPLINE samplers directly with cgltf to
   preserve tangents later; v1 supports only Step/Linear through Assimp.
2. Whether custom shader capability declaration should use the two string keys
   `skinVertex`/`skinFragment` or switch to a nested object and extend the JSON
   parser.
3. Whether the timing of `.egm` skeletonization (M4) aligns with the editor
   import flow, and whether v1 only needs to guarantee the Assimp path works.
4. Whether "non-skinned rigid nodes following bones" and root motion extraction
   should be included in the next version (currently explicitly out of scope).
