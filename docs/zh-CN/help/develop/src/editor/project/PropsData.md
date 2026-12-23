# PropsData

> 语言：简体中文 · [English (United States)](../../../../../../en-US/help/develop/src/editor/project/PropsData.md)
> 源码：[ProjectData.hpp](../../../../../../../src/editor/project/ProjectData.hpp) · [ProjectData.cpp](../../../../../../../src/editor/project/ProjectData.cpp)
> 文件：[ProjectData.hpp / ProjectData.cpp](ProjectData.hpp.md)

## 概述

物体的一组可选属性；已设置的属性决定物体能力，并由校验限定可用子集。

## 代码注释

```cpp
// Every property is optional; the set of present properties defines what the
// object can do. A world only permits its own subset (enforced by validation).
```
