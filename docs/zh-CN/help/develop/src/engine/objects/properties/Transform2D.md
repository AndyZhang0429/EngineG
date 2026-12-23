# Transform2D

> 语言：简体中文 · [English (United States)](../../../../../../../en-US/help/develop/src/engine/objects/properties/Transform2D.md)
> 源码：[Transform2D.hpp](../../../../../../../../src/engine/objects/properties/Transform2D.hpp)
> 文件：[Transform2D.hpp](Transform2D.hpp.md)

## 概述

屏幕空间 2D 变换：归一化位置与宽高，z 表示渲染顺序。

## 代码注释

```cpp
// Screen-space 2D transform.
//
// x/y are normalized coordinates relative to the top-left corner of the
// render target. z is the render order (ascending); equal z values are
// undefined behavior. width/height are normalized too.
```
