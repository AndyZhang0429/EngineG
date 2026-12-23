# EditorRuntime.cpp

> 语言：简体中文 · [English (United States)](../../../../../../en-US/help/develop/src/editor/runtime/EditorRuntime.cpp.md)
> 源码：[EditorRuntime.cpp](../../../../../../../src/editor/runtime/EditorRuntime.cpp)
> 目录：[src/editor/runtime](README.md)

## 概述

实现进程内游戏运行时的加载、卸载及其行为生命周期管理。

## 代码注释

```cpp
// In-process game runtime activation/shutdown. The editor loads generated
// project code as a shared module and owns its behavior lifecycle on the UI
// thread.
```
