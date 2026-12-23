# PropertyPipeData

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/editor/project/PropertyPipeData.md)
> Source: [ProjectData.hpp](../../../../../../../src/editor/project/ProjectData.hpp) · [ProjectData.cpp](../../../../../../../src/editor/project/ProjectData.cpp)
> File: [ProjectData.hpp / ProjectData.cpp](ProjectData.hpp.md)

## Overview

Explicit typed link carrying one integer property value from an output port to an input port.

## Code comments

```cpp
// Explicit pipe carrying one integer property value from an output port (for
// example a canvas's actual width) to an input port (for example a camera's
// target width). Image pipes keep their GraphicPipe resource and camera/canvas
// bindings above; property pipes are first-class typed links stored here.
```
