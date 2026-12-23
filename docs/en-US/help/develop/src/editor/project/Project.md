# Project

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/editor/project/Project.md)
> Source: [ProjectData.hpp](../../../../../../../src/editor/project/ProjectData.hpp) · [ProjectData.cpp](../../../../../../../src/editor/project/ProjectData.cpp)
> File: [ProjectData.hpp / ProjectData.cpp](ProjectData.hpp.md)

## Overview

In-memory project truth shared by the editor UI, command layer, and generator.

## Code comments

```cpp
// In-memory project truth. The same structs are used by the editor UI, the
// command layer and the generator.

    // IDs are never reused while the session is open. On load it becomes
    // max(existing id) + 1.
```
