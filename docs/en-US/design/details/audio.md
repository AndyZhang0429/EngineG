# EngineG Audio System Design

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/audio.md)
> Status: Implemented (updated 2026-12-26; OpenAL Soft backend)
> Related: [Audio/Video Export Design](audio-video-export.md) · [Project Properties and Engine Composition](project-properties.md)

## Overview

The audio system provides unified mixing and acoustic effects for 3D emitters, 2D sources, and recorders, with OpenAL Soft as the output backend. Acoustic tracing uses the scene BVH to estimate occlusion and transmission, and ray tracing with next-event estimation to estimate early reflections and reverb tails; OpenAL handles spatialization and Doppler.

## Design Details

- 3D emitters, 2D sources, recorders, and object acoustic properties are independent properties that can be combined on the same object.
- A recorder establishes the scene's acoustic listening point; 3D emitters enter the acoustic path through it, while 2D sources mix directly into the buses.
- The audio pipeline is defined by global pipeline configuration; source outputs mix through buses, effect sends, and the master output.
- Acoustic ray tracing computes occlusion, reflections, and reverb tails on an independent worker using scene snapshots; smoothed results drive the acoustic effects.
- The engine handles source and acoustic semantics, audio decoding, and tracing; OpenAL handles device output, spatialization, effects, and Doppler.
- When no audio device is available, the audio system degrades to silence while the engine and editor keep running.

### 1. Goals and boundaries

Goals:

- 3D objects in the scene can emit sound through `audioEmitter`; 2D objects can
  emit non-spatialized sound through a dedicated `audioSource2D` source object.
- A single recorder (`recorder`, `RecorderProp`) acts as the scene's acoustic
  receiver and drives mixing; 3D sound supports distance attenuation,
  directivity, occlusion, reflections, and Doppler.
- 3D emitters and 2D sources connect to the same mixing graph (buses, effect
  chains, sends, and `Master`), while 2D sources bypass the acoustic and Doppler
  paths.
- The audio backend uses **OpenAL Soft**: OpenAL handles device output, mixing,
  3D spatialization, Doppler, and EFX reverb, filtering, and bus sends.
- Object-level acoustic materials are supported; **acoustic ray tracing**
  computes direct-sound transmission and occlusion, early reflections, and the
  reverb tail.
- A global **audio pipeline** (buses, effect chains, sends, and master output)
  is configurable.
- The design stays consistent with the existing `Objects/`, property component
  composition, code generation, editor, SDK, and packaging flows.
- When no audio device is available, ray tracing is unavailable, or CPU capacity
  is low, the engine remains usable and degrades explicitly.

In this document, "audio tracing" refers specifically to
**acoustic ray tracing**—tracing sound paths through scene geometry—and is
unrelated to render ray tracing. The renderer's `VK_KHR_ray_query` BLAS/TLAS
serves only the image; audio neither reads nor depends on it.

Not in v1:

- Wave acoustics, edge diffraction, and full room modes.
- Per-recorder or split-screen mixing (v1 supports a single recorder).
- Arbitrary DSP node graphs with feedback (v1 uses the subset of sends and
  effect slots expressible through OpenAL EFX).
- Mandatory HRTF or Ambisonics (HRTF is optional when OpenAL Soft supports it;
  standard stereo 3D spatialization is the default).
- Exact per-triangle acoustic tracing of animated skinned meshes (proxies or
  bounding boxes are used initially).

### 2. Overall architecture

```mermaid
flowchart TB
    logic["Logic thread: Engine::update(dt)<br/>transform / behaviors"]
    snapshot["AudioSceneSnapshot<br/>3D emitters / 2D sources / recorder / acoustic objects"]
    acoustic["AcousticWorker<br/>CPU BVH, ray tracing"]
    service["Audio service thread<br/>command consumption / streaming decode / source scheduling"]
    openal["OpenAL Soft<br/>3D sources / 2D relative sources / EFX mixing / Doppler"]
    device["Audio device"]

    logic -->|"publish snapshot + command queue"| snapshot
    snapshot --> acoustic
    snapshot --> service
    acoustic -->|"double-buffered AcousticResponse"| service
    service -->|"PCM buffer queue + source/listener/EFX properties"| openal
    openal -->|"mixed output"| device
```

Implementation boundaries:

- **OpenAL backend**: **OpenAL Soft** (OpenAL 1.1 + EFX) is the unified audio
  backend. It owns the device and context, source mixing, 3D spatialization,
  distance attenuation, directivity, Doppler, optional HRTF, and EFX filters,
  effects, and auxiliary sends. The engine no longer implements its own
  device-callback mixer or 3D spatialization.
- **Decoding layer**: OpenAL does not decode container formats. An engine-side
  decoder (which can reuse `miniaudio` from LibraryLoader, using only its
  decoding capability and not its device or mixing) decodes WAV, FLAC, OGG, and
  similar formats to PCM and writes it to OpenAL buffer queues; streaming
  playback queues multiple buffers.
- Internal decoding is normalized to 48 kHz PCM (16-bit or 32-bit float buffers,
  depending on OpenAL and extension support). OpenAL handles the device sample
  rate, channel layout, and output format.
- **Engine responsibilities**: source and acoustic semantics, PCM decoding and
  buffer queues, compiling the logical bus graph to OpenAL EFX, acoustic ray
  tracing, and mapping ray results to OpenAL direct filters, auxiliary sources,
  and EFX sends.
- **Thread boundary**: OpenAL Soft owns its internal mixing and device threads.
  The engine's audio service thread consumes snapshots and commands, performs
  streaming decoding, and updates OpenAL state. The logic thread and acoustic
  worker do not operate on OpenAL objects directly; the OpenAL mixing thread
  does not access scene objects or wait on `sceneMutex_`.
- v1 uses a single recorder. 2D sources feed the mixing graph's buses directly
  and bypass the recorder, acoustics, and Doppler.

### 3. Object components and data model

The existing model—object capabilities are determined by the set of property
components—is retained, and four property components are added:

| `props` key | C++ type | 3D/2D | Purpose |
| --- | --- | --- | --- |
| `audioEmitter` | `AudioEmitterProp` | 3D | 3D emitter: source, playback, spatialization, attenuation, bus |
| `audioSource2D` | `AudioSource2DProp` | 2D | 2D source: source, playback, volume/pitch/pan, bus |
| `acoustic` | `AcousticProp` | 3D | Object acoustic properties: absorption, transmission, scattering |
| `recorder` | `RecorderProp` | 3D | Recorder: position/orientation/velocity; acoustic receiver for the scene |

Composition rules:

- `audioEmitter` can be attached only to 3D objects, and `audioSource2D` only to
  2D objects.
- An object can have at most one `audioEmitter`, one `audioSource2D`, one
  `acoustic`, and one `recorder`.
- `acoustic` does not require an `audioEmitter`; static objects such as walls,
  doors, and glass carry only `acoustic`.
- Only objects with `audioEmitter` or `audioSource2D` enter the pipeline as
  sources; `audioSource2D` always takes the non-spatialized branch, joining only
  the mixing graph and bypassing the recorder, acoustics, and Doppler.
- Only objects with `recorder` (or the editor preview recorder) act as the 3D
  acoustic receiver; 2D source output does not depend on a `recorder`.
- Both `audioEmitter` and `audioSource2D` connect to the shared mixing graph
  through `bus`, which must be defined in the pipeline.

#### 3.1 3D emitter `AudioEmitterProp`

A 3D emitter can be attached only to a 3D object. The fields below are authoring
fields generated into the object class; runtime fields are not included:

| Field | Type | Default | Description |
| --- | --- | --- | --- |
| `clip` | string | `""` | Audio clip path relative to `Assets/Audio/` |
| `autoplay` | bool | `true` | Start automatically after construction |
| `loop` | bool | `true` | Loop the audio clip |
| `volume` | float | `1.0` | Source gain |
| `pitch` | float | `1.0` | Base pitch (multiplied by the Doppler factor) |
| `bus` | string | `"SFX"` | Target audio bus; must be defined in the pipeline |
| `attenuationModel` | `"inverse"` / `"linear"` / `"exponential"` | `"inverse"` | Distance attenuation model |
| `minDistance` | float | `1.0` | No attenuation within this distance |
| `maxDistance` | float | `100.0` | Muted beyond this distance; may be used as a culling distance |
| `rolloff` | float | `1.0` | Attenuation strength |
| `innerAngle` | float (degrees) | `360` | Directivity inner cone, full gain |
| `outerAngle` | float (degrees) | `360` | Directivity outer cone; beyond it, gain is `outerGain` |
| `outerGain` | float [0,1] | `1.0` | Gain outside the outer cone |
| `doppler` | float [0,2] | `1.0` | Doppler scale; 0 disables it |
| `occlusion` | bool | `true` | Enable direct-sound occlusion/transmission tracing |
| `reflections` | bool | `true` | Enable early-reflection/reverb-tail tracing |

- The emission axis is the object's local **-Z**, matching cameras and lights.
- The world position of a 3D emitter is determined by its object's `Transform`;
  the engine derives Doppler and position updates from world transforms
  automatically, so users do not need to write velocity fields.
- Fields map to the OpenAL source as follows: `volume` → `AL_GAIN`, `pitch` →
  `AL_PITCH`, `attenuationModel`/`minDistance`/`maxDistance`/`rolloff` →
  distance attenuation parameters, `innerAngle`/`outerAngle`/`outerGain` →
  `AL_CONE_*`, and `doppler` → Doppler control. Position, velocity, and
  orientation are updated by the engine every control period.
- Runtime read-only state: `playing()`, `paused()`, `time()`, `duration()`,
  `finished()`.
- Transport control: `play()`, `pause()`, `stop()`, `seek(seconds)`,
  `setClip(path)`; changes take effect on the next audio block. Doppler and
  spatialization are handled inside the engine and require no script polling.

Example (ordinary audio clip emitter):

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

#### 3.2 2D source `AudioSource2DProp`

A 2D source is a non-spatialized source intended for 2D development. It bypasses
the recorder, acoustic BVH, Doppler, and 3D spatialization, but shares the audio
pipeline with 3D emitters and joins the mixing graph through `bus`:

| Field | Type | Default | Description |
| --- | --- | --- | --- |
| `clip` | string | `""` | Audio clip path relative to `Assets/Audio/` |
| `autoplay` | bool | `true` | Start automatically after construction |
| `loop` | bool | `true` | Loop the audio clip |
| `volume` | float | `1.0` | Source gain |
| `pitch` | float | `1.0` | Base pitch |
| `pan` | float [-1,1] | `0.0` | Stereo pan: -1 is hard left, 0 is center, +1 is hard right |
| `bus` | string | `"SFX"` | Target audio bus; must be defined in the pipeline |

- Runtime read-only state matches that of a 3D emitter: `playing()`, `paused()`,
  `time()`, `duration()`, `finished()`; the control methods are `play()`,
  `pause()`, `stop()`, `seek(seconds)`, and `setClip(path)`.
- A 2D source's sound does not change with the object's position or size in
  `Layout2D`; it has no directivity, distance attenuation, occlusion,
  reflections, or acoustic tracing.
- A 2D source maps to an OpenAL non-spatialized relative source
  (`AL_SOURCE_RELATIVE`); pan is implemented through relative position or stereo
  angle, `volume`/`pitch` map to `AL_GAIN`/`AL_PITCH`, and `bus` maps to the
  corresponding OpenAL EFX send and filter configuration.
- As an input source of the mixing graph, a 2D source feeds `bus` and passes
  through that bus's OpenAL EFX effects, filters, and gain. It is mixed with 3D
  emitters by the OpenAL mixer and shares the voice limit (`maxVoices`), voice
  virtualization, command queue, and bus routing with them.
- As with 3D emitters, runtime fields are not written to `Objects/<id>.json`; an
  audio clip decoding failure affects only that source and logs a warning,
  without preventing other sources from mixing.
- The editor provides a **2D Audio Source** object preset for 2D sources (see
  §9.2): it creates a 2D object and adds `audioSource2D`, which can produce
  sound without render properties.

Example:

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

#### 3.3 Object acoustic properties `AcousticProp`

`AcousticProp` places an object in the acoustic BVH. Objects without this
property component are acoustically transparent, so existing projects are
unaffected.

| Field | Type | Default | Description |
| --- | --- | --- | --- |
| `enabled` | bool | `true` | When disabled, the object is excluded from tracing |
| `geometry` | `"auto"` / `"mesh"` / `"box"` | `"auto"` | `auto`: use the mesh when a mesh exists; otherwise use a box |
| `absorption` | float[3] [0,1] | `[0.15, 0.15, 0.15]` | Low/mid/high-frequency absorbed energy ratio |
| `transmission` | float[3] [0,1] | `[0.0, 0.0, 0.0]` | Energy ratio retained after transmission |
| `scattering` | float [0,1] | `0.2` | Ratio of reflection from specular to diffuse |

- **Bands** (v1): low < 500 Hz; mid 500–2000 Hz; high > 2000 Hz. All three
  coefficient arrays follow this order.
- Reflected energy per band is `1 - absorption - transmission`, clamped to 0;
  `absorption[i] + transmission[i] > 1` is rejected by validation.
- An all-zero `transmission` denotes a soundproof wall; glass, curtains, and
  similar materials can have partial transmission. When direct sound crosses a
  surface multiple times, the coefficients multiply in sequence.
- `scattering` changes only the distribution of reflection directions, not
  energy conservation.
- `mesh` uses the triangles of `MeshProp`; `box` uses the six faces of the
  object's local unit cube scaled by `Transform`. `auto` falls back to a box
  when there is no mesh.
- Acoustic properties are **per object**; v1 does not compute them per `Mesh`
  submesh or material. Skinned meshes use a bounding box or proxy in v1 to avoid
  rebuilding a full BVH every frame.
- Each object provides one acoustic material; tracing uses the hit object's id
  to look up the three-band material parameters.

Common presets (editor fill-in values only; still editable):

| Preset | absorption (low/mid/high) | transmission (low/mid/high) | scattering |
| --- | --- | --- | --- |
| Concrete | 0.02 / 0.03 / 0.05 | 0 / 0 / 0 | 0.20 |
| Wood | 0.15 / 0.10 / 0.08 | 0 / 0 / 0 | 0.15 |
| Glass | 0.05 / 0.03 / 0.02 | 0.80 / 0.70 / 0.50 | 0.05 |
| Metal | 0.02 / 0.01 / 0.02 | 0 / 0 / 0 | 0.10 |
| Curtain | 0.35 / 0.55 / 0.70 | 0.05 / 0.02 / 0.00 | 0.50 |
| Carpet | 0.25 / 0.45 / 0.65 | 0 / 0 / 0 | 0.70 |

Example (a wall):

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

#### 3.4 Recorder `RecorderProp`

The recorder is the scene's acoustic receiver. It receives spatialization and
acoustic tracing results and serves as the receive end for mixing and recording:

- It can be attached to a 3D camera or any 3D object; position, orientation, and
  velocity come from the world transform.
- v1 honors a single active `recorder`. With multiple `recorder` property
  components, the editor issues a warning and the runtime uses the first one in
  scene traversal. Without a recorder, 3D sound is muted with a one-time
  warning, while 2D sound is unaffected.
- The editor's Scene preview can use the editor camera as a temporary recorder;
  Game preview and runs launched with Start use the project's `recorder`. Only
  the preview view that currently has focus drives sound.

> The planned audio/video export also splits the RecorderProp configuration into
> Preview (Default) and Export (Default) sets; project preview and audio/video
> export read only their respective set, with no cross-set fallback. See
> [Audio/Video Export Design](audio-video-export.md).

### 4. Audio pipeline

#### 4.1 Signal path

```mermaid
flowchart TB
    subgraph engine["Engine (decode / acoustics / scheduling)"]
        clip3d["Audio clip (3D emitter)"] --> decode3d["Decode / PCM buffer queue"]
        clip2d["Audio clip (2D source)"] --> decode2d["Decode / PCM buffer queue"]
        acoustics["AcousticResponse<br/>direct occlusion/transmission, early reflections, tail"]
    end
    subgraph openal["OpenAL Soft"]
        src3d["3D primary source<br/>filter/gain/spatialization/Doppler"]
        taps["Early-reflection tap sources<br/>delay/direction/gain"]
        src2d["2D relative source<br/>volume/pitch/pan"]
        efx["EFX filters / effect slots / auxiliary sends"]
        mixer["OpenAL mixer"]
    end
    decode3d --> src3d
    decode3d -.->|"buffer copy + delay"| taps
    acoustics -->|"direct-path filter/gain"| src3d
    acoustics -->|"per-tap delay/direction/gain"| taps
    acoustics -.->|"tail send parameters"| efx
    decode2d --> src2d
    src3d --> efx
    taps --> efx
    src2d --> efx
    efx --> mixer
    mixer --> device["Audio device"]
```

A 2D source is decoded to PCM and written to an OpenAL relative source,
bypassing the recorder, Doppler, and acoustic paths; volume, pitch, pan, and the
`bus`-specific EFX filters and sends feed the OpenAL mixer. A 3D emitter writes
to an OpenAL 3D source, with spatialization, attenuation, directivity, and
Doppler handled by OpenAL. Acoustic tracing results map to direct filtering and
gain on the primary source, additional delayed reflection-tap sources, and EFX
send parameters for the tail. Both source types share one OpenAL mixer and EFX
pipeline and output to the audio device.

#### 4.2 Global audio settings

Global audio settings (sample rate, voice limit, acoustics, and Doppler) are
stored in `Objects/engine.json` under `audioPipeline`, together with the audio
node graph and saved with the project. There is no `Assets/Audio/pipeline.json`
asset; `data.json.engine.audio` keeps only master volume and mute. Codegen emits
`EngineState::audioPipeline()`, and runtime/editor preview apply it through
`Engine::setAudioPipeline()`. When absent, the built-in defaults are used:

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

- Master volume and mute are initialized from the project properties
  `engine.audio.masterVolume` / `muted`, modified at runtime through
  `AudioControl`, and never written back to project properties.
- Default audio quality is `medium`; changes to acoustics quality, voice limit,
  sample rate, and Doppler are applied automatically by editor preview and
  runtime.
- Processing nodes in the audio node graph are still compiled into OpenAL EFX
  effect slots and auxiliary sends; they are limited by
  `AL_MAX_AUXILIARY_SENDS` and the available effect-slot count. Validation
  reports unsupported or over-limit graphs.
- Effect parameters are written to OpenAL by the audio service thread and
  smoothed over roughly 10–20 ms; muting and switches use short fades to avoid
  sample-level jumps.
- `convolver` (the `ir` directory), custom DSP chains, master limiters, and
  custom snapshots are outside the current scope.

#### 4.3 Per-source audio path

- **3D emitter**: PCM is written to an OpenAL 3D source, and OpenAL performs
  spatialization, distance attenuation, directivity, Doppler, and optional HRTF.
  The acoustic direct response maps to that source's direct filter and gain;
  early-reflection taps map to additional delayed OpenAL sources with their own
  direction and gain; the tail is sent through EFX reverb.
- **2D source**: PCM is written to an OpenAL relative source, bypassing the
  recorder, Doppler, and acoustics. It reaches the OpenAL mixer through
  `AL_GAIN`, `AL_PITCH`, pan, and the `bus`-specific EFX filters and sends, and
  shares mix output and voice budget with 3D emitters.
- **Reverb tail**: Implemented with OpenAL EFX reverb whose parameters are
  mapped from ray statistics (see §5). The acoustic tail and any reverb used as
  a creative effect on a bus are configured separately to avoid double stacking.
- **Voice limits**: When `maxVoices` is exceeded, the engine virtualizes or
  fades out the corresponding OpenAL source based on effective loudness,
  distance, and priority. Culled voices retain their playback position and fade
  in when restored; available OpenAL sources and EFX slots also constrain the
  total.

#### 4.4 Pipeline control API

Scripts access global control through `engine().audio()` (runtime semantics;
exact signatures are finalized during implementation):

- `setMasterVolume(v)` and `setMuted(bool)`;
- `setBusGain(name, v)` and `setBusMuted(name, bool)`;
- Adjust acoustic quality or disable tracing (for settings menus or performance
  degradation).

Playback and pause on emitters and 2D sources are handled by their own property
component methods. Commands pass through the queue from the logic thread to the
audio service thread, which translates them into OpenAL source, buffer, and EFX
updates. The logic thread does not call OpenAL directly, and the OpenAL mixing
thread never manipulates engine objects.

The initial values of `setMasterVolume()` and `setMuted()` come from the project
property `data.json.engine.audio`; runtime changes only modify the state of the
engine's audio part and are not written back to the project properties.

### 5. Acoustic ray tracing

#### 5.1 Geometry and BVH

- Acoustic geometry is collected from objects with `AcousticProp.enabled`:
  `mesh` uses world-transformed triangles, `box` uses the unit box, and `auto`
  chooses as described in §3.3.
- An independent CPU BVH is built (triangles plus object id and material id).
  Static object BVHs are built once; when world transforms change, entries are
  updated through the dirty set.
- The acoustic BVH is fully independent of the renderer's ray-tracing scene:
  whether render RT resources are disabled, use a software fallback, or run on
  the GPU, the acoustic system keeps working.
- Each frame or control period, the logic thread publishes an
  `AudioSceneSnapshot` containing transforms, materials, dirty flags, and source
  playback state for recorders, 3D emitters, 2D sources, and acoustic objects.
  The acoustic worker traces against this copy and never touches the scene
  object tree.
- Moving skinned meshes participate through a bounding box or static proxy in
  v1, avoiding full skinned-triangle rebuilds in the acoustic worker.
- Self-occlusion: ray origins are offset by a small epsilon from the emitter or
  recorder world position along the normal or any direction; by default, the
  emitter's own object does not occlude its direct sound.

#### 5.2 Direct sound: occlusion and transmission

For each 3D emitter with `occlusion` enabled:

1. Take the emitter-to-recorder segment and process all acoustic hits along it
   (possibly through glass, curtains, and other transmissive surfaces),
   multiplying the `transmission` values for each band in sequence.
2. If all band energies are below a threshold or zero, the direct sound is
   occluded; otherwise, the result is the direct sound's three-band transmission
   gain.
3. Apply distance attenuation, air absorption, and directivity to obtain the
   direct path's direction, delay (path length divided by the speed of sound),
   and three-band gain.
4. Occlusion state crossfades over about 80–150 ms to prevent clicks when
   recorder or object movement jitters across a boundary.

OpenAL mapping: the occlusion/transmission result for the direct path is written
to the 3D primary source's direct filter and gain. v1 approximates the
three-band response with an OpenAL filter (primarily low-pass) plus gain; exact
three-band filtering is deferred to later DSP or extensions.

#### 5.3 Early reflections and reverb tail

The design uses **recorder-emitted path tracing** plus next-event estimation
(NEE) toward emitters:

1. Each control period, the recorder emits `N` rays from a low-discrepancy
   sequence, with at most `B` reflections (v1 recommends 1–3, depending on the
   quality tier).
2. When a ray hits an acoustic surface, it samples a reflection branch (specular
   or diffuse) or a transmission branch according to `absorption`,
   `transmission`, and `scattering`, and attenuates energy per band.
3. At each hit point, perform one visibility/transmission NEE toward each active
   3D emitter; if the path is valid, accumulate an early-reflection sound path
   weighted by reflectance, solid angle or distance, and directivity. The path's
   arrival direction is the recorder-to-first-reflection-surface direction, and
   its delay is the total path length.
4. The number of sound paths and the energy per frame have finite budgets. Each
   emitter keeps a fixed maximum number of early-reflection taps (for example,
   8–16), clustered by delay and energy; excess energy folds into the reverb
   tail.
5. The remaining energy produces the **reverb tail** from ray statistics:
   per-band decay rates and energy are estimated from path hit statistics,
   mapped to OpenAL EFX reverb parameters, and mixed in through an auxiliary
   send. Convolution IRs are a later enhancement and do not block v1.
6. Ray hits use only objects with `AcousticProp`; objects without this property
   component are treated as air and do not block sound.

Characteristics:

- Early reflections and direct sound are taps of the same source at different
  times and frequencies; delay, three-band gain, and direction together
  determine spatial impression and intelligibility.
- Rays use a low-discrepancy sequence and accumulate across multiple control
  periods to reduce stochastic noise; old and new responses crossfade when
  movement or occlusion switches.
- All tracing runs on CPU workers, and results are published as a
  double-buffered `AcousticResponse`; the audio service thread only reads the
  smoothed response and updates OpenAL.
- Frequency ceiling and ray decision: each sound path retains only three-band
  gains. Three-band filtering is implemented with two crossovers plus gains;
  real-time early reflections do not use full per-frequency convolution.
- **OpenAL mapping**: the direct path writes to the 3D primary source's direct
  filter and gain; early-reflection taps compile to additional delayed OpenAL
  sources (sharing decoded buffers, with independent delay, direction, and
  gain); tail parameters write to an EFX reverb auxiliary send. Because EFX
  permits only one direct filter and a limited number of auxiliary sends, v1
  approximates taps with filtering and gain; per-tap three-band DSP is deferred.
- Diffraction is not computed; diffraction at wall corners and door gaps is
  deferred.

#### 5.4 Update rate, budget, and quality tiers

| Tier | Direct sound | Early reflections | Tail | Ray/update convention (default) |
| --- | --- | --- | --- | --- |
| `off` | Distance/directivity only; no BVH queries | None | None | No rays |
| `low` | One direct segment per emitter | None | None | 30–60 Hz |
| `medium` | Direct + transmission | 16 recorder rays, 1 reflection | EFX reverb (ray statistics) | About 20 Hz |
| `high` | Direct + transmission | 64 recorder rays, 1–2 reflections | EFX reverb (finer statistics; IR later) | About 20–30 Hz |

These figures are configurable initial budgets, to be finalized through
performance testing. Parameters live under `audioPipeline.acoustics` in `Objects/engine.json`.

Budget protection:

- Select emitters for tracing by `maxDistance`, mute state,
  `occlusion`/`reflections` flags, and active-voice priority.
- Reflection tracing uses shared recorder rays, so cost does not multiply
  directly with the number of emitters; NEE runs only for emitters within
  budget.
- When the acoustic worker falls behind, it reuses the previous smoothed batch
  and reduces the ray count for the next batch, so it neither blocks OpenAL
  mixing or the audio service thread nor causes underruns.
- When the scene is too large or CPU capacity is insufficient, the quality tier
  drops automatically and a warning is reported in the Console/Profiler.

#### 5.5 Doppler and path delay

Path length determines arrival delay (for early-reflection taps and optionally
direct sound), and motion changes path length. In v1, OpenAL computes Doppler
from source and listener velocities and the speed of sound (§6). The path delay
of early-reflection taps only controls arrival time; it updates and smooths per
control period and does not add a second Doppler stage. If a future version
needs to model Doppler caused by propagation delay precisely, it must disable
native OpenAL Doppler and implement path delay as a per-sample variable delay
line; only one of the two may be used.

### 6. Doppler effect

#### 6.1 OpenAL Doppler

- Doppler is computed by OpenAL. Every control period, the audio service thread
  writes the world positions and velocities of 3D emitters and the recorder to
  OpenAL sources and the listener (`AL_POSITION`/`AL_VELOCITY`). Velocities are
  derived from world transforms in consecutive snapshots and low-pass smoothed;
  once physics is integrated, rigid-body linear velocity can be read directly.
- Speed of sound and global switch:
  `AL_SPEED_OF_SOUND = pipeline.doppler.speedOfSound / metersPerUnit`; when
  `pipeline.doppler.enabled=false`, OpenAL Doppler is disabled
  (`AL_DOPPLER_FACTOR=0`).
- `AudioEmitterProp.doppler` scales each source: `0` disables Doppler for that
  source; other values scale source velocity or pitch with the semantics of
  `1 + (raw - 1) * doppler`, clamped by `pipeline.doppler.maxShift`, and finally
  multiplied by `pitch`. The result is smoothed over about 20–50 ms.
- `RecorderProp` maps to the OpenAL listener, with velocity derived
  automatically from its transform. 2D sources use relative sources with zero
  velocity and do not participate in Doppler.
- The physical model used by OpenAL is equivalent to the following (`d` is the
  unit vector from recorder to emitter; `v_s` and `v_l` are the emitter and
  recorder velocities):

```text
raw = (c + dot(v_l, d)) / (c + dot(v_s, d))
```

  The engine does not resample for Doppler itself; it only sets source and
  listener velocities, the speed of sound, and scaling parameters, and verifies
  the resulting pitch changes in tests.

#### 6.2 v1 approximation

- Doppler applies to the overall output of the emitter's OpenAL primary source
  and reflection-tap sources, using the same pitch factor.
- Early-reflection paths already have their own delays; v1 does not compute
  Doppler separately for each path's different relative velocity.
- If per-path Doppler or propagation-delay Doppler is needed later, OpenAL's
  native Doppler can be disabled in favor of variable delay lines; this requires
  larger delay lines and handling for path topology changes.

### 7. Threading, lifetime, and Engine integration

#### 7.1 Threading model

| Thread | Responsibilities |
| --- | --- |
| Logic thread | `Engine::update`, object transforms and behaviors, audio property component updates, publishing snapshots and commands for the scene, recorder, 3D emitters, and 2D sources |
| Audio service thread (engine) | Consumes snapshots and commands; performs streaming decoding and OpenAL buffer queues; updates OpenAL source, listener, and EFX state; reads `AcousticResponse` and updates direct filters, reflection-tap sources, and tail EFX sends |
| Acoustic worker | BVH updates, direct and reflection tracing, tail parameter estimation; writes the double-buffered `AcousticResponse` |
| OpenAL Soft internal mixing thread | Mixes OpenAL sources, performs 3D spatialization, Doppler, EFX filtering and effects, and device output; never accesses engine objects |

Real-time constraints:

- The audio service thread, acoustic worker, and OpenAL mixing thread do not
  access `BasicObject`, do not hold `sceneMutex_`, and never wait on scene
  locks; they process value-type snapshots and commands only.
- OpenAL API calls are confined to the audio service thread; the logic thread
  and acoustic worker do not directly manipulate OpenAL source, buffer, or EFX
  objects.
- Each 3D emitter's and 2D source's command queue is an SPSC ring buffer; the
  audio service thread prefills streaming buffer queues to prevent OpenAL source
  underruns.
- OpenAL Soft's internal thread performs real-time mixing, spatialization, and
  EFX processing; the engine never decodes, allocates memory, or waits on locks
  inside the mixing thread.
- Scene snapshots are published by `Engine::update`; between publications, the
  audio service thread interpolates position, gain, and pitch and updates
  OpenAL.

#### 7.2 Engine lifetime

- `Engine` consists of a **graphics part** (window, Vulkan, rendering) and an
  **audio part** (`AudioSystem`). At construction it holds the project's
  `EngineProperties` (see
  [Project Properties and Engine Composition](project-properties.md)); the audio
part uses `audio.masterVolume` and `audio.muted` as startup
  configuration.
- During construction, once the scene roots and recorder are ready, the engine
  initializes `AudioSystem` and the OpenAL device and context, and applies the
  project properties' initial volume and mute. During destruction, the audio
  service thread and OpenAL context are torn down before the graphics part and
  object tree.
- `Engine::update(dt)` publishes the audio snapshot after behavior updates;
  property components set in `onInit` take effect on the first audio period;
  `onStart` creates or restores OpenAL sources and starts playback.
- `setPaused(true)` pauses audio logic and output (keeping the device open or
  muting, depending on configuration); `reloadSceneAssets()` clears and rebuilds
  the audio scene, BVH, and assets; `setSceneRoots()` stops the old scene's
  sounds and rebuilds.
- The editor's embedded preview does not play audio. Game tests launched with
  Start and generated game runtimes use the project's `EngineProperties` and,
  by default, the project's `RecorderProp` (mapped to the OpenAL listener). The
  audio service runs on its own thread, independent of logic updates and
  rendering stalls.
- If no audio device is available or OpenAL initialization fails, the engine
  prefers OpenAL Soft's null output device and otherwise disables the audio
  service. The engine and editor keep running and emit a single warning; all
  audio APIs become safe no-ops.

### 8. Assets and project structure

New runtime asset root:

```text
Assets/
└─ Audio/
   ├─ Clips/                     # Audio files for 3D emitters and 2D sources
   └─ IR/                        # Optional convolution reverb impulse responses (later extension)
```

- The `clip` path of 3D emitters and 2D sources is relative to `Assets/Audio/`.
- Supported audio files are determined by the decoding layer (OpenAL receives
  PCM only); initial targets are WAV, FLAC, and OGG Vorbis, with MP3 and Opus
  available as needed. A decoding failure affects only that source and logs a
  warning.
- Project export and game packaging already copy `Assets/**` recursively, so
  audio assets are included automatically; runtime packages do not need to
  include `Objects`.
- The pipeline is a runtime asset and does not go through code generation; the
  editor reads the same file for validation, Inspector hints, and pipeline
  editing.

Dependencies:

- **OpenAL Soft**: An OpenAL 1.1 + EFX backend implementation providing the
  device and context, mixing, 3D spatialization, distance attenuation,
  directivity, Doppler, EFX filters, effects, and auxiliary sends, plus optional
  HRTF (`ALC_SOFT_HRTF`). It must be introduced as a LibraryLoader package or as
  a dynamic library distributed with the SDK; on Windows it is typically
  `OpenAL32.dll`, and the editor and runtime package must carry the same
  runtime.
- `miniaudio` (an existing LibraryLoader package): Used only for decoding audio
  files to PCM (it creates no output device and performs no mixing); one `.cpp`
  in the engine defines `MINIAUDIO_IMPLEMENTATION`. Other decoding libraries can
  be substituted without affecting the OpenAL backend.
- The engine no longer implements its own device-callback mixer, 3D
  spatialization, Doppler, or EFX effects; it retains acoustic ray tracing,
  bus-graph-to-OpenAL-EFX compilation, PCM streaming buffers, and source
  scheduling.
- Render ray-tracing dependencies are unchanged.

### 9. Code generation, editor, and SDK

#### 9.1 Data and code generation

- `Objects/<id>.json` supports `props.audioEmitter`, `props.audioSource2D`,
  `props.acoustic`, and `props.recorder`.
- Generated classes inherit the corresponding property component types as
  before; generated initializers write authoring fields only, not runtime
  read-only fields (the same convention as `AnimatorProp`).
- The generator emits the audio fields of `Generated/EngineProperties.hpp` from
  `data.json.engine.audio`; `main.cpp` passes them to `Engine` through
  `EngineProperties`.
- Global audio settings live in `audioPipeline` inside `engine.json`; codegen
  emits `EngineState::audioPipeline()` and runtime/editor preview apply it
  through `Engine::setAudioPipeline()`. Audio files are still runtime assets
  and generate no C++; the engine loads them after `setAssetRoot`.
- Generator defaults match the C++ defaults; unknown fields fail validation, and
  omitted optional fields use their defaults.
- Scripts access emitters and 2D sources through
  `dynamic_cast<AudioEmitterProp*>(owner())`,
  `dynamic_cast<AudioSource2DProp*>(owner())`, and similar casts; global mixing
  is accessed through `engine().audio()`.

#### 9.2 Editor

- The Inspector adds four component blocks, with fields rendered as in §3:
  - `AudioEmitter`: file, playback, volume, pitch, spatialization,
    attenuation, directivity, Doppler, and occlusion/reflection toggles;
  - `AudioSource2D`: file, playback, volume, pitch, and pan (no spatialization,
    attenuation, Doppler, or acoustic fields);
  - `Acoustic`: material presets, three-band `absorption`/`transmission`,
    `scattering`, and `geometry`;
  - `Recorder`: marks a 3D object as the recorder or acoustic receiver.
- The Objects panel's context menu adds **Audio Emitter** and
  **2D Audio Source** presets: the former is for 3D objects (add `acoustic`
  manually when occlusion is needed); the latter creates a 2D object with
  `audioSource2D` under the 2D root (it produces sound without render
  properties; add `rect` or `canvas` when a visible UI element is needed).
- The Files panel supports dragging an audio clip onto a 3D emitter's or 2D
  source's Clip field. Files under `Assets/Audio/` are stored relative to it;
  other audio files under `Assets/` are stored relative to `Assets/` as a
  compatibility path.
- A new **Audio** panel provides the same node-graph editing flow as the image
  pipeline: every 2D audio player and recorder is a mono node, processing nodes
  represent filter/EFX effects and a Copy node, and fixed Left/Right channel
  nodes receive the mono links. Each output port may connect to at most one
  link; reconnecting a connected output replaces its previous link, and
  branching requires a Copy node (one input, two outputs). Processing
  nodes and links are stored in `engine.json` as `audioTools` / `audioLinks`;
  codegen emits `EngineState::audioGraph()` and runtime/editor preview apply it
  through `Engine::setAudioGraph()`. 3D emitters do not enter this graph and
  keep using the existing OpenAL 3D spatialization path. Global settings (sample
  rate, voice limit, acoustics, and Doppler) live under `audioPipeline` in
  `engine.json`.
- Scene preview and static Game preview do not play audio; sound is produced
  only while a game test is running, using the project's `recorder`; there is
  only one recorder.
- Game tests use the node graph and global settings configured by generated
  code; the audio service runs on its own thread, independent of logic and
  video.
- 2D sources do not depend on a `recorder`: in Game preview and runs launched
  with Start they follow the audio node graph routing; a 2D source with no
  path to a channel output is silent. They also participate in mixing in
  editor Scene preview.
- The Scene's acoustic debug layer (optional toggle) draws recorder rays, direct
  paths, reflection points, occlusion state, and per-emitter delay and Doppler;
  it does not participate in runtime rendering.

#### 9.3 Validation

Before Build, validate at least the following:

- The audio clip file exists and its format is decodable;
- `audioEmitter` can be attached only to 3D objects and `audioSource2D` only to
  2D objects; a world mismatch is an error;
- The `bus` of each `audioEmitter` / `audioSource2D` exists in the pipeline;
  pipeline buses have unique names, no cycles, existing `parent`/`send` targets,
  valid effect types and parameters, and compile to OpenAL EFX (effects and
  filters are supported by OpenAL Soft, send counts do not exceed the device's
  `AL_MAX_AUXILIARY_SENDS`, and effect slot counts stay within limits);
- A scene has at most one active recorder (otherwise, warn and provide a
  deterministic fallback); a 3D emitter without a recorder produces a warning;
- 2D sources need no `recorder` and do not participate in `acoustic`, Doppler,
  or the acoustic BVH;
- `acoustic` array lengths and value ranges are valid, and
  `absorption + transmission <= 1`; acoustic geometry can be resolved;
- Acoustic proxy degradation for skinned or geometry-less objects produces a
  warning when used.

#### 9.4 SDK and runtime

- New property component headers and the `EngineProperties` and `AudioControl`
  interfaces enter the engine's public headers; the corresponding classes and
  free functions must be exported through the `ENGINEG_API` export scheme in
  §5.1 of [Project Structure Design](project-structure.md).
- Generated projects need no additional linked libraries (miniaudio decoding is
  compiled into `engineg.dll`). The **OpenAL Soft runtime dynamic library**
  ships with the SDK and runtime package (shared by the editor and generated
  projects) and is packaged under the existing runtime DLL rules; whether to
  link an import library or load it at runtime is decided during implementation.
- `Engine` construction and destruction are still driven by the generated
  `main.cpp`; `main.cpp` passes the `EngineProperties` generated from
  `data.json.engine`, and the audio part initializes from it. No additional
  generated parameters are needed.

### 10. Performance, quality, and testing

#### 10.1 Quality tiers and budgets

- See §5.4 for quality tiers and ray budgets. `off` performs only non-ray
  acoustic setup, `low` keeps weak CPUs usable, `medium` is the default, and
  `high` targets demonstrations and high-end machines.
- The default `maxVoices` is about 64; stereo is the primary channel layout, and
  active voices that exceed the budget are virtualized by effective loudness,
  distance, and priority.
- The number of acoustic worker threads is configurable (1–2 threads in v1);
  static BVHs are reused, and dynamic objects update through dirty flags.
- Performance metrics include OpenAL Soft mixing and source overhead, streaming
  buffer underrun counts, acoustic tracing time per batch, active voice and ray
  counts, and EFX slot and auxiliary send usage; the editor's Profiler/Console
  can display them.

#### 10.2 Testing

- **Offline mixing tests** (OpenAL Soft loopback/null output): Inject fixed PCM
  into 3D emitters and 2D sources, render to in-memory PCM, and verify
  spatialization, bus gains, sends, EFX filters and effects, fades, and 2D/3D
  routing without an audio device.
- **2D sources**: Verify `audioSource2D` `clip` playback, looping, seeking, and
  pausing; OpenAL relative-source `volume`, `pitch`, and `pan`; bus/EFX routing;
  voice limits; and the command queue. Confirm that they still output without a
  recorder, do not enter the acoustic BVH or Doppler path, and add no acoustic
  worker load.
- **Doppler**: Given 3D emitter and recorder velocities and directions, verify
  direction, scaling, clamping, and smoothing through OpenAL pitch changes;
  verify that stopping, disabling Doppler, and 2D sources produce no Doppler
  change.
- **Acoustic tracing**: Using known geometry (a box or two walls), verify direct
  occlusion, glass transmission, consistency between delay and path length, and
  reflection counts; check that occlusion transitions do not click.
- **Acoustic materials**: Validate the `absorption`/`transmission` and
  reflectance calculations and the three-band filter output.
- **Threads and lifetime**: `setSceneRoots`, `reloadSceneAssets`, Start/Stop, no
  audio device, and destruction order.
- **OpenAL backend integration**: OpenAL Soft device and context creation,
  null-device fallback, EFX slot and auxiliary send limits, streaming buffer
  underruns and recovery, and safe degradation when the dynamic library is
  missing.
- **Editor**: Round-trip serialization, generation, and validation for 3D
  emitters, 2D sources (including the 2D Audio Source preset), `acoustic`, and
  `recorder` property components; validation of `audioPipeline` and the audio graph in
  OpenAL EFX; preservation of audio asset paths during project export and
  packaging.

#### 10.3 Acceptance scenarios

1. Place a source and a recorder in a room and open or close a glass door;
   direct sound and early reflections change with the door state.
2. A source passes the recorder at high speed; pitch changes continuously
   without clicks.
3. Place a 2D source in a 2D Layout and assign the `UI`/`SFX` bus; adjust bus
   effects or sends and confirm the output changes; a 2D source still plays when
   the project has no `recorder`.
4. Assign a 3D emitter and a 2D source to different buses; adjust buses and
   effects and confirm the output changes; old sounds stop after destruction or
   a root change.
5. The engine still starts without an audio device or GPU ray tracing; acoustic
   tracing can be disabled independently.

### 11. Implementation phases

| Phase | Content | Acceptance |
| --- | --- | --- |
| A0 Foundation | OpenAL Soft integration with null/loopback, PCM decoding layer, audio pipeline settings and effect mapping, 3D emitter, 2D source (`audioSource2D`), recorder, clip playback, and basic bus/EFX | Runs without a device; both 3D emitters and 2D sources route to buses and mix to output |
| A1 Direct acoustics | `AcousticProp`, CPU BVH, direct occlusion/transmission, mapping to OpenAL 3D source direct filters and gains, quality tiers | Sound behind a wall is muffled; closing or opening a door takes effect |
| A2 Doppler and spatialization | 3D emitter and recorder velocities, OpenAL Doppler, optional HRTF, recorder UI parameters, and the editor preview recorder | Pitch changes continuously during motion; 2D sources are unaffected |
| A3 Reflections/tail | Recorder rays with NEE, early-reflection tap sources, EFX reverb tail, crossfades, and debug display | Early-reflection delays match path lengths; the default quality tier runs in real time |
| A4 Editor/pipeline | Audio panel, Inspector (including the 2D Audio Source preset), OpenAL EFX pipeline validation, SDK headers and exports, OpenAL Soft runtime packaging, and asset drag-and-drop | The full project flow from Objects to a runtime package works |
| A5 Extensions | Opus, convolution IR, more complete HRTF configuration, GPU acoustic tracing, and custom DSP chains outside OpenAL | Scheduled separately as needed; does not block A0–A4 |

### 12. Risks and open questions

1. **OpenAL Soft dependency and distribution**: A new OpenAL Soft package is
   needed, and the runtime dynamic library (for example, `OpenAL32.dll`) must
   ship with the SDK and game packages. The version, license notices, and
   cross-platform build and dynamic-loading approach must be confirmed.
2. **EFX pipeline mapping limits**: Auxiliary send slot counts, effect types,
   and the single direct filter limit in OpenAL EFX constrain what
   the audio pipeline can express. Is v1 acceptable with only the mappable subset
   supported, and how should over-limit or unsupported effects degrade?
3. **Single recorder**: Is one recorder enough for v1? Split-screen or
   multi-camera listening would require an independent mix view per recorder.
4. **Tail and reverb precision**: v1 maps ray statistics to EFX reverb; is
   per-source convolution IR needed (and should a convolution reverb extension
   be introduced)?
5. **Acoustic geometry quality**: Is v1's proxy bounding box acceptable for
   animated skinned or destructible objects?
6. **Spatialization and HRTF**: Is standard stereo 3D in OpenAL plus optional
   HRTF sufficient, or is Ambisonics/B-format needed?
7. **Budgets**: Maximum active voices, rays per batch, OpenAL source and EFX
   slot counts, and control rates must be measured on target machines before
   they are frozen.

## Implementation Notes

- Runtime code lives in `src/engine/audio/` (`AudioPipeline`, `AudioSystem`, `AudioAcoustics`); property components live in `src/engine/objects/properties/`.
- Classic OpenAL EFX filters have no cutoff-frequency parameter. A filter's `frequency` in an audio graph tool is retained with a validation warning; the actual mapping uses its gain parameters.
- At most 8 early-reflection taps are rendered per emitter. Each tap uses a static OpenAL buffer holding the decoded PCM; clips longer than 15 seconds only contribute to reverb-tail statistics and do not create tap sources.
- Optional HRTF is configured by `acoustics.hrtf` and requested through `ALC_SOFT_HRTF`; devices without support fall back to standard stereo spatialization.
- Doppler uses OpenAL Soft's per-source `AL_DOPPLER_FACTOR`; `doppler.maxShift` is enforced by the audio service by limiting the predicted pitch shift.
- An `equalizer` processing node shows its live EQ curve directly in the node graph. **Edit EQ Curve...** opens an Audacity-style curve editor: a 20 Hz–20 kHz logarithmic frequency axis and ±18 dB gain axis. It starts with no control points; the first point is created by clicking the curve. Points can be dragged, removed with right-click or Delete, and a freehand draw mode is available. The control-point curve is stored as `audioTools[].curve` and is fitted to the four-band OpenAL EFX Equalizer (low shelf, two peaks, high shelf) for playback; Reset clears the points and returns to 0 dB.
- The editor provides an Audio panel, audio property inspectors/presets, asset drag-and-drop, and pipeline validation; Scene preview is silent and audio is produced only while running a game test. The Audio panel edits a node graph: 2D audio players and recorders are generated from scene objects, processing nodes (including Copy) are added through the context menu, and the Left/Right channel outputs are fixed. Nodes connect mono outputs to inputs; each output port has at most one link. The canvas supports pan/zoom, auto layout, right-click disconnect, and property editing for the selected node or link. Like the image pipeline panel, its top toolbar provides **Auto Layout** and **Fit**. The graph and global audio settings are saved in `engine.json`, applied automatically, and require no separate Reload or Save & Apply buttons. 3D emitters do not appear in the graph. Runtime uses only the node graph for mixing. Separate preview/export configuration belongs to the Audio/Video Export design.

## Items

- [x] Implement 3D emitters (`audioEmitter`): spatialized playback, distance attenuation, and directivity.
- [x] Implement 2D sources (`audioSource2D`): non-spatialized mixing that bypasses the recorder, Doppler, and acoustic path.
- [x] Implement the recorder (`recorder`): the scene's acoustic receiver and mix-monitoring endpoint.
- [x] Implement object acoustic properties (`acoustic`): absorption, transmission, and scattering materials.
- [x] Implement the audio pipeline: project audio node graph (source, processing/Copy and Left/Right output nodes) with single-link output ports.
- [x] Implement acoustic ray tracing: direct-sound occlusion and transmission, early reflections, and reverb tails.
- [x] Implement the Doppler effect and OpenAL 3D spatialization.
- [x] Implement editor, code generation, and SDK integration: property editing, validation, assets, and runtime integration.
