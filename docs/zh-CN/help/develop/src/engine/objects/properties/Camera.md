# Camera

> 语言：简体中文 · [English (United States)](../../../../../../../en-US/help/develop/src/engine/objects/properties/Camera.md)
> 源码：[Camera.hpp](../../../../../../../../src/engine/objects/properties/Camera.hpp)
> 文件：[Camera.hpp](Camera.hpp.md)

## 概述

相机状态：视场角、裁剪面、屏幕位置、光线追踪、天空盒与清屏颜色。

## 代码注释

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
