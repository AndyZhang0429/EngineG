# Project

> 语言：简体中文 · [English (United States)](../../../../../../en-US/help/develop/src/editor/project/Project.md)
> 源码：[ProjectData.hpp](../../../../../../../src/editor/project/ProjectData.hpp) · [ProjectData.cpp](../../../../../../../src/editor/project/ProjectData.cpp)
> 文件：[ProjectData.hpp / ProjectData.cpp](ProjectData.hpp.md)

## 概述

内存中的项目真源，供编辑器 UI、命令层和生成器共用。

## 代码注释

```cpp
// In-memory project truth. The same structs are used by the editor UI, the
// command layer and the generator.

    // IDs are never reused while the session is open. On load it becomes
    // max(existing id) + 1.
```
