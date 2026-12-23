# EditorRuntime.cpp

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/editor/runtime/EditorRuntime.cpp.md)
> Source: [EditorRuntime.cpp](../../../../../../../src/editor/runtime/EditorRuntime.cpp)
> Directory: [src/editor/runtime](README.md)

## Overview

Implements in-process game runtime loading/shutdown and behavior lifecycle ownership.

## Code comments

```cpp
// In-process game runtime activation/shutdown. The editor loads generated
// project code as a shared module and owns its behavior lifecycle on the UI
// thread.
```
