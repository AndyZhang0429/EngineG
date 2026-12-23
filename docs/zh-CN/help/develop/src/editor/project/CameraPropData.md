# CameraPropData

> 语言：简体中文 · [English (United States)](../../../../../../en-US/help/develop/src/editor/project/CameraPropData.md)
> 源码：[ProjectData.hpp](../../../../../../../src/editor/project/ProjectData.hpp) · [ProjectData.cpp](../../../../../../../src/editor/project/ProjectData.cpp)
> 文件：[ProjectData.hpp / ProjectData.cpp](ProjectData.hpp.md)

## 概述

相机属性数据：投影、光线追踪与天空盒设置。

## 代码注释

```cpp
    // Relative to Assets/Shaders. Empty selects the engine's built-in
    // ray-tracing shader.

    // Relative to Assets/Skyboxes. A cubemap or shader definition JSON.

    // Passed unchanged to the skybox shader; units are user-defined.

    // Always the base camera background; alpha 0 is transparent.
```
