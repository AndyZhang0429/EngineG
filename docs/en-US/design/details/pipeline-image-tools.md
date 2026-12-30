# EngineG Pipeline and Image Tools

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/pipeline-image-tools.md)
> Updated: 2026-12-30
> Related: [Development Plan](../plan.md) · [Editor Design](editor.md) · [Code Generation Specification](codegen-spec.md)

## Overview

Pipeline and image tools describe camera and canvas nodes, typed ports, image-tool nodes, and offscreen image graph editing and execution.

## Items

- [x] Camera and Canvas nodes with typed `image` and `int` ports.
- [x] Camera `image` output, Canvas `image` input, Canvas `actualWidth`/`actualHeight` outputs, and Camera `targetWidth`/`targetHeight` inputs.
- [x] Single-connection-per-port rules, type checking, connection replacement, right-click pipe cutting, Delete/Disconnect, and optional integer property pipes.
- [x] Hidden-camera detection and **Add Graphic Pipe Input to Cameras**.
- [x] Image tools: Invert, Blend, Split, Copy, Color, Value, and Image.
- [x] Offscreen image graph with topological execution, validation messages, and Canvas output.
- [x] Image-pipe resolution follows the camera's integer inputs; Canvas stretches the received image when sizes differ.
- [x] A hidden camera's `image` output is a fully transparent image; the image graph and subsequent image tools continue to process that output instead of falling back to the default camera.

## Planned: Video Curves

- [ ] The 0.1.5 plan adds a video/image **Curves** processing node: master (RGB) curves at minimum, extensible to separate red, green, and blue channel curves.
- [ ] Provide a reusable curve editor: add/remove and drag control points, smooth interpolation, reset, and live preview.
- [ ] Integrate the Curves node with the image graph, code generation, and validation, producing images like the existing image tools.
