# PropertyPipeData

> 语言：简体中文 · [English (United States)](../../../../../../en-US/help/develop/src/editor/project/PropertyPipeData.md)
> 源码：[ProjectData.hpp](../../../../../../../src/editor/project/ProjectData.hpp) · [ProjectData.cpp](../../../../../../../src/editor/project/ProjectData.cpp)
> 文件：[ProjectData.hpp / ProjectData.cpp](ProjectData.hpp.md)

## 概述

把整数属性值从输出端口连接到输入端口的显式类型化连接。

## 代码注释

```cpp
// Explicit pipe carrying one integer property value from an output port (for
// example a canvas's actual width) to an input port (for example a camera's
// target width). Image pipes keep their GraphicPipe resource and camera/canvas
// bindings above; property pipes are first-class typed links stored here.
```
