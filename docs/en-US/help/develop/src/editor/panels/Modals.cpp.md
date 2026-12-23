# Modals.cpp

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/editor/panels/Modals.cpp.md)
> Source: [Modals.cpp](../../../../../../../src/editor/panels/Modals.cpp)
> Directory: [src/editor/panels](README.md)

## Overview

Implements project, rename, delete, discard, message, and folder-picker modal windows.

## Code comments

```cpp
// Project, rename/delete/discard, message and folder-picker dialogs.

    // Popups must be opened at the same top-level context where their modal
    // windows are submitted. Opening them from inside another window (menu,
    // Welcome or Objects panel) associates them with the wrong popup stack.
```
