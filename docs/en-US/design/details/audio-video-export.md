# EngineG Audio/Video Export

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/audio-video-export.md)
> Updated: 2026-12-23
> Related: [Development Plan](../plan.md) · [Audio/Video Export Design](media-export-design.md) · [Audio System Design](audio-design.md) · [Editor Design](editor-design.md)

## Overview

Audio/video export records planned work for export configuration, capability queries, and export jobs; see [Audio/Video Export Design](media-export-design.md).

## Items

- [ ] Provide audio/video export in the editor, including export containers, encoders, and the export UI.
- [ ] Give `CameraProp` and `RecorderProp` Preview (Default) and Export (Default) configuration sets, with a drop-down at the top-right of each property block.
- [ ] Add public `Engine` hardware ray-tracing and DLSS availability queries, and camera `tryHardwareRayTracing` and `dlssMode` options.
- [ ] Implement audio/video export jobs with explicit sample rate, logic frame rate, render frame rate, and simulation frames/time parameters, outputting at the project default window size.
