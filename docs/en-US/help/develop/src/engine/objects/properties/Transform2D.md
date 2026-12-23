# Transform2D

> Language: English (United States) · [简体中文](../../../../../../../zh-CN/help/develop/src/engine/objects/properties/Transform2D.md)
> Source: [Transform2D.hpp](../../../../../../../../src/engine/objects/properties/Transform2D.hpp)
> File: [Transform2D.hpp](Transform2D.hpp.md)

## Overview

Screen-space 2D transform: normalized position and size, with z as render order.

## Code comments

```cpp
// Screen-space 2D transform.
//
// x/y are normalized coordinates relative to the top-left corner of the
// render target. z is the render order (ascending); equal z values are
// undefined behavior. width/height are normalized too.
```
