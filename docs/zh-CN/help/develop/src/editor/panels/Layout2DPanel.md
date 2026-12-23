# Layout2DPanel

> 语言：简体中文 · [English (United States)](../../../../../../en-US/help/develop/src/editor/panels/Layout2DPanel.md)
> 源码：[Layout2DPanel.hpp](../../../../../../../src/editor/panels/Layout2DPanel.hpp) · [Layout2DPanel.cpp](../../../../../../../src/editor/panels/Layout2DPanel.cpp)
> 文件：[Layout2DPanel.hpp / Layout2DPanel.cpp](Layout2DPanel.hpp.md)

## 概述

2D 布局编辑面板：在独立宽高比的编辑画框中绘制并编辑归一化 2D 布局。

## 代码注释

```cpp
// The visual 2D layout editor. It renders a normalized 2D layout in a frame
// whose aspect ratio is independent from the runtime window size, and edits
// Transform2D position/size directly with drag and resize handles.

        // Cancels an in-progress drag; used when the project is closed.
```
