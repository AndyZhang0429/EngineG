# CameraPropData

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/editor/project/CameraPropData.md)
> Source: [ProjectData.hpp](../../../../../../../src/editor/project/ProjectData.hpp) · [ProjectData.cpp](../../../../../../../src/editor/project/ProjectData.cpp)
> File: [ProjectData.hpp / ProjectData.cpp](ProjectData.hpp.md)

## Overview

Stored camera property: projection, ray tracing, and skybox settings.

## Code comments

```cpp
    // Relative to Assets/Shaders. Empty selects the engine's built-in
    // ray-tracing shader.

    // Relative to Assets/Skyboxes. A cubemap or shader definition JSON.

    // Passed unchanged to the skybox shader; units are user-defined.

    // Always the base camera background; alpha 0 is transparent.
```
