# EngineG Audio System Design

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/audio.md)
> Status: implemented (updated 2026-12-26; backend is OpenAL Soft, with engine-side mixing for the 2D audio node graph)
> Related: [Audio/Video Export Design](audio-video-export.md) · [Project Properties and Engine Composition](project-properties.md)

## Overview

The audio system uses two paths:

- **3D sources**: `audioEmitter` is spatialized and processed by OpenAL Soft, including distance attenuation, directivity, Doppler, and acoustic effects. 3D emitters do not enter the audio node graph.
- **2D sources and the node graph**: `audioSource2D`, recorders, and processing nodes form the project audio node graph. The engine-side mixer follows the authored links and outputs 32-bit float stereo PCM to OpenAL for playback.

The scene's 3D acoustics are computed by CPU acoustic ray tracing. Scene preview and static Game preview are silent; audio is produced only while running a game test.

## 1. Goals and Boundaries

Goals:

- 3D objects can emit sound through `audioEmitter`, with distance attenuation, directivity, occlusion, reflections, and Doppler.
- 2D objects can emit non-spatialized sound through `audioSource2D`; their output is routed through the audio node graph and never enters acoustics, Doppler, or 3D spatialization.
- A recorder (`recorder`) acts as the scene's acoustic receiver and appears as a single-point recording node in the audio graph.
- The node graph supports explicit branching (Copy), explicit mixing (Mix), and fixed inputs (Empty audio), with editing, validation, and code generation.
- When no audio device or acoustic tracing is available, the engine keeps running and reports a clear degradation.

v1 does not include:

- Wave acoustics, edge diffraction, or full room modes.
- Multiple independent recorders or split-screen mixing (one effective recorder).
- Cyclic audio graphs with feedback.
- Mandatory HRTF or Ambisonics; HRTF is optional when supported.
- Per-triangle acoustic tracing of dynamic skinned meshes.

## 2. Architecture

```mermaid
flowchart TB
    logic["Logic thread: updates, snapshots, playback controls"]
    acoustic["AcousticWorker<br/>CPU BVH acoustic tracing"]
    service["Audio service thread"]
    graph["2D audio node graph mixer<br/>32-bit float"]
    openal2d["OpenAL 2D playback source"]
    openal3d["OpenAL 3D sources / acoustic effects"]
    device["Audio device"]

    logic -->|"scene snapshot + commands"| service
    logic --> acoustic
    acoustic -->|"AcousticResponse"| service
    service --> graph
    graph -->|"final stereo PCM"| openal2d
    service -->|"3D PCM / spatial state"| openal3d
    openal2d --> device
    openal3d --> device
```

Responsibilities:

<<<<<<< HEAD
- **OpenAL Soft**: device and context, final output mixing, 3D spatialization, distance attenuation, directivity, Doppler, optional HRTF, and filtering/effects for the 3D and acoustic paths.
- **Engine**: decoding, the audio node graph, per-path mixing for 2D sources, transport and command queues, acoustic ray tracing, snapshots, and thread boundaries.
- **Decoding**: `miniaudio` decodes audio files to 48 kHz stereo 32-bit float PCM.
- **Format**: decoding, graph processing, and OpenAL input buffers use 32-bit float; filters and effects use double-precision intermediates. OpenAL selects the device sample rate and final output format.
- **2D/3D separation**: 3D emitters do not enter the audio node graph; 2D sources do not pass through the recorder, acoustic BVH, Doppler, or 3D spatialization.
=======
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
- Internal decoding is normalized to 48 kHz 32-bit float PCM. The engine-side
  node graph mixes 32-bit float PCM; filters/effects use double-precision
  intermediates, and OpenAL plays 32-bit float buffers. OpenAL handles the
  device sample rate, channel layout, and output format.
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
>>>>>>> 9449ab5ff60fc86edcd44f1e7d1a5603fcede5f4

## 3. Object Components and Data Model

Audio is composed through object property components:

| `props` key | C++ type | 3D/2D | Role |
| --- | --- | --- | --- |
| `audioEmitter` | `AudioEmitterProp` | 3D | 3D sound emitter |
| `audioSource2D` | `AudioSource2DProp` | 2D | 2D sound source, routed through the audio graph |
| `acoustic` | `AcousticProp` | 3D | Acoustic material and geometry |
| `recorder` | `RecorderProp` | 3D | Scene acoustic receiver and single-point recording node |

Combination rules:

- `audioEmitter` is 3D-only; `audioSource2D` is 2D-only.
- An object has at most one `audioEmitter`, one `audioSource2D`, one `acoustic`, and one `recorder`.
- Only objects with `audioEmitter` or `audioSource2D` act as sources; `audioSource2D` never enters the 3D acoustic path.
- Objects with `recorder` act as the 3D acoustic receiver. v1 uses one effective recorder; without a recorder, 3D sound is silent and a warning is emitted, while 2D sound is unaffected.
- Legacy `bus` fields, if present in old projects, are accepted and ignored; the current mix structure comes entirely from `audioTools` / `audioLinks`.

### 3.1 3D Emitter `AudioEmitterProp`

| Field | Type | Default | Meaning |
| --- | --- | --- | --- |
| `clip` | string | `""` | Clip path relative to `Assets/Audio/` |
| `autoplay` | bool | `true` | Start playback after initialization |
| `loop` | bool | `true` | Loop playback |
| `volume` | float | `1.0` | Source gain |
| `pitch` | float | `1.0` | Base pitch |
| `attenuationModel` | `"inverse"` / `"linear"` / `"exponential"` | `"inverse"` | Distance attenuation model |
| `minDistance` | float | `1.0` | Attenuation start distance |
| `maxDistance` | float | `100.0` | Maximum audible distance |
| `rolloff` | float | `1.0` | Attenuation strength |
| `innerAngle` | float (degrees) | `360` | Directivity inner cone |
| `outerAngle` | float (degrees) | `360` | Directivity outer cone |
| `outerGain` | float [0,1] | `1.0` | Outer-cone gain |
| `doppler` | float [0,2] | `1.0` | Doppler scale |
| `occlusion` | bool | `true` | Direct-path occlusion/transmission |
| `reflections` | bool | `true` | Early reflections and tail |

- The emission axis is the object's local **-Z**; position, velocity, and orientation come from the world transform.
- Read-only runtime state: `playing()`, `paused()`, `time()`, `duration()`, `finished()`.
- Controls: `play()`, `pause()`, `stop()`, `seek(seconds)`, `setClip(path)`; commands take effect on the next audio block.

### 3.2 2D Source `AudioSource2DProp`

| Field | Type | Default | Meaning |
| --- | --- | --- | --- |
| `clip` | string | `""` | Clip path relative to `Assets/Audio/` |
| `autoplay` | bool | `true` | Start playback after initialization |
| `loop` | bool | `true` | Loop playback |
| `volume` | float | `1.0` | Source gain |
| `pitch` | float | `1.0` | Base pitch |
| `pan` | float [-1,1] | `0.0` | Stereo pan |

- Transport and read-only interfaces match the 3D emitter.
- Sources are decoded to stereo float PCM. The graph exposes two mono outputs, `outL` and `outR`; mono clips produce two identical outputs.
- `pan` is applied to the decoded left/right channels before the graph; `volume` and `pitch` apply on the playback path.
- 2D sources bypass the recorder, acoustic BVH, Doppler, and 3D spatialization.

### 3.3 Acoustic Properties `AcousticProp`

`AcousticProp` inserts the object into the acoustic BVH; objects without it are transparent to sound.

| Field | Type | Default | Meaning |
| --- | --- | --- | --- |
| `enabled` | bool | `true` | Disable acoustic participation when false |
| `geometry` | `"auto"` / `"mesh"` / `"box"` | `"auto"` | Mesh when available, otherwise box |
| `absorption` | float[3] [0,1] | `[0.15, 0.15, 0.15]` | Low/mid/high absorption |
| `transmission` | float[3] [0,1] | `[0.0, 0.0, 0.0]` | Transmitted energy |
| `scattering` | float [0,1] | `0.2` | Diffuse reflection fraction |

- Bands: low < 500 Hz, mid 500–2000 Hz, high > 2000 Hz.
- Reflected energy per band is `1 - absorption - transmission`; validation rejects `absorption[i] + transmission[i] > 1`.
- `transmission` all zero means an opaque wall; repeated direct-path transmission multiplies per band.
- Acoustic properties are evaluated per object; v1 does not split by submesh or material. Skinned/dynamic objects use boxes or proxies.

### 3.4 Recorder `RecorderProp`

`RecorderProp` has no authored fields. It marks a 3D object as the scene's acoustic receiver and provides a single-point recording node in the graph:

- Position, orientation, and velocity come from the object's world transform.
- In the audio graph, Recorder is a mono node with one input `in` and one output `out`; the output is the single-point recording/monitor signal.
- v1 uses one effective recorder; with multiple recorders the editor warns and the runtime uses the first traversed one.
- Without a recorder, 3D sound is silent; 2D sources are unaffected.

## 4. Audio Node Graph

### 4.1 Nodes and Ports

Graph data is stored in `Objects/engine.json` under `audioTools` and `audioLinks`. Nodes come from object components and the tool list:

| Node | Inputs | Outputs | Meaning |
| --- | --- | --- | --- |
| 2D source (`audioSource2D`) | none | `outL`, `outR` | Two mono outputs; mono clips also get both |
| Recorder (`recorder`) | `in` | `out` | Single-point recording/monitoring |
| Copy | `in` | `out1`, `out2` | Explicit branching |
| Mix | `in1`, `in2` | `out` | Explicit merging |
| Effect | `in` | `out` | Mono effect |
| Empty audio (tool type `empty`) | none | `out` | Silent source for empty inputs |
| Left (`-1`), Right (`-2`) | `in` | none | Fixed channel outputs |

Processing nodes (Copy, Mix, and effects) are **mono ports**. Stereo requires two independent chains:

```text
Source2D.outL → EQ → Left
Source2D.outR → EQ → Right
```

### 4.2 Connection Rules

- Each output port has at most one link; use Copy to branch.
- Each input port has at most one link; **one input cannot receive multiple links**.
- Whenever the audio graph has content (a source, recorder, tool, or link), these inputs must be connected:
  - Recorder `in`;
  - every input of Copy, Mix, and effect nodes;
  - Left and Right `in`.
- Both Mix inputs must be connected. Mix is an explicit merge point; a single input port never accepts multiple links.
- `Empty audio` is not fixed. Add it on demand from the right-click **Add Fixed Input → Empty audio** menu. It is stored as an ordinary tool node in `audioTools`, can be added multiple times, and can be deleted. Code generation emits it as `AudioGraphNodeKind::Silence` with no audio input.
- Neither Source2D output must be connected; an unused channel simply produces no sound.
- The legacy Source2D `out` port no longer exists. Old projects must reconnect to `outL` / `outR`. The editor draws links with invalid ports in red so they can be selected and removed.

### 4.3 Paths and Mixing

- Paths start separately from Source2D `outL` and `outR`; each path records which source channel it reads.
- Paths follow authored links through Copy, Mix, effects, and Recorder nodes. Copy duplicates paths; Mix is the explicit merge point.
- Processing nodes operate on mono signals; effect chains run in the engine-side mixer, not through OpenAL EFX.
- Final paths accumulate into Left/Right outputs; the result is queued to OpenAL as 32-bit float stereo PCM.
- 3D emitters are outside the graph and use the OpenAL 3D path; both outputs meet at the OpenAL device output.

### 4.4 Processing Nodes and EQ Curves

- Node types include Copy, Mix, Equalizer, Echo, Reverb, Chorus, Flanger, Compressor, Distortion, filters (lowpass/highpass/bandpass), Ring Modulator, Autowah, and others; parameters are validated and written to `audioTools[].params`.
- Equalizer uses an Audacity-style curve editor: 20 Hz–20 kHz logarithmic frequency and ±18 dB gain, with points stored in `audioTools[].curve`.
- Curves are implemented by an engine-side filter on the 32-bit float path; a single-point curve becomes an overall gain during code generation.
- Reset clears the control points and returns to 0 dB.

### 4.5 Editor Operations

- The **Audio** panel has **Node Graph** and **Settings** tabs, plus **Auto Layout** and **Fit**.
- 2D player and recorder nodes are generated from scene objects; Left/Right outputs are fixed.
- Right-click empty canvas:
  - **Add effect**: Copy, Mix, and effect nodes;
  - **Add Fixed Input**: Empty audio;
  - automatic layout, fit, and other actions.
- Right-click a link to disconnect it; select a node or link to edit/delete it in the property strip.
- Graph changes are saved to `engine.json`; there is no separate reload/save-and-apply step.
- When the current graph violates connection rules, validation reports explicit errors; invalid legacy link ports are shown in red.

## 5. Global Audio Settings

Global audio settings and the node graph live in `audioPipeline` inside `Objects/engine.json`. `Assets/Audio/pipeline.json` is no longer used. `data.json.engine.audio` contains only `masterVolume` and `muted`.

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

- Code generation emits `EngineState::audioPipeline()`; generated `main.cpp` and the editor runtime config call `engine.setAudioPipeline(...)`.
- If audio device/OpenAL initialization fails, the engine tries a null output; if that also fails, audio is disabled with a warning and the engine/editor keep running.
- Runtime control uses `engine().audio()` (`AudioControl`): `available()`, `masterVolume()`, `muted()`, `setMasterVolume(v)`, `setMuted(bool)`, `setAcousticsQuality(name)`. There is no bus-gain API.
- Scene preview and static Game preview are silent. The Audio panel shows active voices and audio service status.

## 6. 3D Emitters, Recorders, and Acoustics

- **3D path**: `audioEmitter` PCM goes to an OpenAL 3D source; spatialization, attenuation, directivity, and Doppler are handled by OpenAL.
- **Direct acoustics**: the engine traces the source-to-recorder path through a CPU BVH and drives 3D source filtering/gain with occlusion and transmission results.
- **Early reflections and tails**: rays are emitted from the recorder and evaluated with NEE; early reflections create delayed tap sources, and remaining energy forms the reverb tail.
- **Recorder**: `RecorderProp` is the scene's acoustic listening point; its node in the graph is the single-point recording node.
- **No recorder**: 3D sound is muted with a warning; the 2D graph still plays.

Acoustic parameters live under `audioPipeline.acoustics`; quality levels are `off`, `low`, `medium`, and `high`. v1 uses one recorder.

## 7. Threading, Lifecycle, and Preview

- The logic thread updates the scene, components, and playback requests, and publishes snapshots and commands.
- The audio service thread consumes snapshots/commands, decodes, runs the 2D graph mixer, maintains OpenAL queues, and updates 3D/acoustic state as needed.
- The acoustic worker runs ray tracing on its own thread from snapshots and hands results to the audio service through double buffers.
- The logic thread never calls OpenAL directly; the audio thread never accesses the scene object tree.
- All audio APIs degrade safely when the audio device is unavailable.
- Scene preview and static Game preview do not play audio; audio output is enabled for a game test.
- Changes in the Audio panel are written to `engine.json` and take effect on the next game test or code generation.

## 8. Assets and Project Structure

```text
Assets/
└─ Audio/
   ├─ Clips/    # audio clips
   └─ IR/       # reserved impulse responses
```

- `clip` resolves relative to `Assets/Audio/`; legacy projects may also reference audio paths relative to `Assets/`.
- Supported formats depend on miniaudio decoding; WAV, FLAC, and OGG are the main targets.
- Audio files are runtime assets and are not generated as C++; `Assets/**` is copied recursively during packaging.
- `pipeline.json` is no longer a project asset; global settings live under `audioPipeline` in `engine.json`.
- Early-reflection taps use decoded PCM for static OpenAL buffers; very long clips only contribute to tail statistics and do not create tap sources.

## 9. Code Generation, Validation, and Tests

Code generation:

- `Objects/<id>.json` supports `audioEmitter`, `audioSource2D`, `acoustic`, and `recorder`.
- `audioTools` / `audioLinks` in `engine.json` generate `AudioGraph audioGraph()`; `audioPipeline` generates `AudioPipeline audioPipeline()`.
- Generated `main.cpp` calls `engine.setAudioGraph(state.audioGraph())` and `engine.setAudioPipeline(state.audioPipeline())`.
- An Empty audio tool generates `AudioGraphNodeKind::Silence`; a single-point Equalizer curve generates a `gain` effect node.
- 2D source graph links use `outL` / `outR`; processing nodes use `in` / `out`, Copy uses `out1` / `out2`, and Mix uses `in1` / `in2`.

Validation:

- Audio clips exist and are decodable.
- Component world compatibility; recorder count and 3D-silence warnings.
- Audio graph node IDs, port names, types, and parameters are valid; each input/output port has at most one link; required inputs are connected when the graph has content; both Mix inputs are connected.
- The editor validation area shows these results; legacy Source2D `out` links report a missing port.

Tests and build:

- Automated: `animation_tests`, `audio_tests`, `editor_data_tests`.
- Example build: `cmake --build build --target engineg engineg_editor audio_tests editor_data_tests -j 8`, then `ctest --test-dir build --output-on-failure`.
- Audio graph tests cover path compilation, Source2D dual outputs, Copy/Mix/Empty nodes, port validation, and code generation.

## 10. Planned: AudioManager Write Queue

The following interface is not implemented yet; it is a plan for unified audio write scheduling:

- `AudioManager` owns a fixed-length, random-access queue of 32-bit float audio points.
- Modules request writes through `queryWrite(AudioHook*)`.
- Each audio update consumes points from the front for the mixing chain and advances the write list.
- `AudioHook` exposes `updateWrite(std::size_t current_pos, Queue::iterator current_write_head)`, returning the number of points written; returning 0 completes the request.
- `AudioManager` tracks the active write hooks and their current positions.

The write window, multi-hook ordering, thread synchronization, and hook lifetime rules will be finalized when this module is implemented.

## 11. Known Limitations

<<<<<<< HEAD
- The graph is acyclic; feedback DSP would require a future extension.
- 3D acoustics and the 2D node graph are separate paths; the 2D graph does not participate in acoustic tracing.
- All processing nodes are mono; stereo processing needs two independent chains.
- Legacy Source2D `out` links require manual migration to `outL` / `outR`; legacy `bus` fields are ignored.
=======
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
- An `equalizer` processing node shows its live EQ curve directly in the node graph. **Edit EQ Curve...** opens an Audacity-style curve editor: a 20 Hz–20 kHz logarithmic frequency axis and ±18 dB gain axis. It starts with no control points; the first point is created by clicking the curve. Points can be dragged, removed with right-click or Delete, and a freehand draw mode is available. The control-point curve is stored as `audioTools[].curve` and is applied by the engine-side mixer as a FIR curve; a single point acts as overall gain. Reset clears the points and returns to 0 dB.
- The editor provides an Audio panel, audio property inspectors/presets, asset drag-and-drop, and pipeline validation; Scene preview is silent and audio is produced only while running a game test. The Audio panel edits a node graph: 2D audio players and recorders are generated from scene objects; each 2D player exposes `outL` and `outR` mono outputs, while Recorder is a single-point recorder with one output. Processing nodes (Copy, Mix, and effects) are mono ports and can be added through the context menu; the fixed Empty audio input and Left/Right channel outputs are always present. Whenever the graph has content, every input (including Recorder and the Left/Right outputs) must have exactly one link; Copy branches (1 input, 2 outputs), combining signals requires an explicit Mix node (2 inputs, 1 output), and empty inputs use the fixed Empty audio source. Each output port has at most one link. The canvas supports pan/zoom, auto layout, right-click disconnect, and property editing for the selected node or link. Like the image pipeline panel, its top toolbar provides **Auto Layout** and **Fit**. The graph and global audio settings are saved in `engine.json`, applied automatically, and require no separate Reload or Save & Apply buttons. 3D emitters do not appear in the graph. The runtime engine-side mixer processes the 2D graph, and OpenAL only plays the final PCM. Separate preview/export configuration belongs to the Audio/Video Export design.

## Items

- [x] Implement 3D emitters (`audioEmitter`): spatialized playback, distance attenuation, and directivity.
- [x] Implement 2D sources (`audioSource2D`): non-spatialized mixing that bypasses the recorder, Doppler, and acoustic path.
- [x] Implement the recorder (`recorder`): the scene's acoustic receiver and mix-monitoring endpoint.
- [x] Implement object acoustic properties (`acoustic`): absorption, transmission, and scattering materials.
- [x] Implement the audio pipeline: project audio node graph (source, processing/Copy/Mix nodes, the fixed Empty audio source, and Left/Right output nodes) with single-link input and output ports.
- [x] Implement acoustic ray tracing: direct-sound occlusion and transmission, early reflections, and reverb tails.
- [x] Implement the Doppler effect and OpenAL 3D spatialization.
- [x] Implement editor, code generation, and SDK integration: property editing, validation, assets, and runtime integration.
>>>>>>> 9449ab5ff60fc86edcd44f1e7d1a5603fcede5f4
