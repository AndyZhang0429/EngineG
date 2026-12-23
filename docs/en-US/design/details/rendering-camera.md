# EngineG Rendering and Camera Settings

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/rendering-camera.md)
> Updated: 2026-12-23
> Related: [Development Plan](../plan.md) · [Editor Design](editor-design.md) · [Skybox and Camera Background Design](skybox-design.md) · [Skeletal Animation System Design (Engine Side)](skeletal-animation-design.md)

## Overview

Rendering and camera settings describe per-camera raster/ray-tracing selection, supersampling, ray-tracing shader configuration, and canvas mapping.

## Items

- [x] Raster cameras use each mesh's `Shader` property.
- [x] Cameras can independently enable ray tracing with per-camera supersampling. Supersampling is passed to the ray-tracing shader through push constants.
- [x] Cameras can specify `raytracingShader` as a JSON config under `Assets/Shaders/`; the JSON's `shader` entry names a compute SPIR-V shader. An empty setting selects the built-in `rt.comp`.
- [x] Mixed raster and ray-tracing cameras are supported; each camera is rendered independently.
- [x] Raster and ray-traced views use the camera's canvas mapping and per-camera viewport.
