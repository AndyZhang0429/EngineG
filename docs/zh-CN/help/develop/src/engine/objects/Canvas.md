# Canvas

> 语言：简体中文 · [English (United States)](../../../../../../en-US/help/develop/src/engine/objects/Canvas.md)
> 源码：[Canvas.hpp](../../../../../../../src/engine/objects/Canvas.hpp)
> 文件：[Canvas.hpp](Canvas.hpp.md)

## 概述

2D 画布属性，保存要显示的图形管线指针；画布矩形来自 Transform2D。

## 代码注释

```cpp
// A 2D canvas property. The canvas rectangle is described by its Transform2D
// (x/y top-left, width/height normalized). The GraphicPipe output endpoint is
// bound by the engine.

    // Pipe whose output is displayed by this canvas.
```
