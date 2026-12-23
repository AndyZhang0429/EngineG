# Modals.cpp

> 语言：简体中文 · [English (United States)](../../../../../../en-US/help/develop/src/editor/panels/Modals.cpp.md)
> 源码：[Modals.cpp](../../../../../../../src/editor/panels/Modals.cpp)
> 目录：[src/editor/panels](README.md)

## 概述

实现项目、重命名、删除、放弃更改、消息和文件夹选择等模态窗口。

## 代码注释

```cpp
// Project, rename/delete/discard, message and folder-picker dialogs.

    // Popups must be opened at the same top-level context where their modal
    // windows are submitted. Opening them from inside another window (menu,
    // Welcome or Objects panel) associates them with the wrong popup stack.
```
