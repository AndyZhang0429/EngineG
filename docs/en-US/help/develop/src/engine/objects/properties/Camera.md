# Camera

> Language: English (United States) · [简体中文](../../../../../../../zh-CN/help/develop/src/engine/objects/properties/Camera.md)
> Source: [Camera.hpp](../../../../../../../../src/engine/objects/properties/Camera.hpp)
> File: [Camera.hpp](Camera.hpp.md)

## Overview

Camera state: field of view, clipping planes, screen position, ray tracing, skybox, and clear color.

## Code comments

```cpp
        // Vertical field of view in radians. The camera looks down its local -Z.

        // Renderer properties belong to the camera, not the Engine.

        // Integer supersampling factor: 1 = off, 2 = 2x2 = 4 rays per pixel.

        // Shader config under Assets/Shaders; empty uses the built-in
        // ray-tracing shader.

        // Per-camera skybox settings.

        // Relative to Assets/Skyboxes. Cubemap or shader definition JSON.

        // Passed unchanged to the skybox shader; units are user-defined.

        // Always the base background; alpha 0 is transparent.
```
