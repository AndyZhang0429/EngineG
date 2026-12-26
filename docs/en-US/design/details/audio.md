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

- **OpenAL Soft**: device and context, final output mixing, 3D spatialization, distance attenuation, directivity, Doppler, optional HRTF, and filtering/effects for the 3D and acoustic paths.
- **Engine**: decoding, the audio node graph, per-path mixing for 2D sources, transport and command queues, acoustic ray tracing, snapshots, and thread boundaries.
- **Decoding**: `miniaudio` decodes audio files to 48 kHz stereo 32-bit float PCM.
- **Format**: decoding, graph processing, and OpenAL input buffers use 32-bit float; filters and effects use double-precision intermediates. OpenAL selects the device sample rate and final output format.
- **2D/3D separation**: 3D emitters do not enter the audio node graph; 2D sources do not pass through the recorder, acoustic BVH, Doppler, or 3D spatialization.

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

- The graph is acyclic; feedback DSP would require a future extension.
- 3D acoustics and the 2D node graph are separate paths; the 2D graph does not participate in acoustic tracing.
- All processing nodes are mono; stereo processing needs two independent chains.
- Legacy Source2D `out` links require manual migration to `outL` / `outR`; legacy `bus` fields are ignored.
