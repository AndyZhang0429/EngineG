# BasicObject

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/engine/objects/BasicObject.md)
> Source: [BasicObject.hpp](../../../../../../../src/engine/objects/BasicObject.hpp) · [BasicObject.cpp](../../../../../../../src/engine/objects/BasicObject.cpp)
> File: [BasicObject.hpp / BasicObject.cpp](BasicObject.hpp.md)

## Overview

Base 3D scene object providing hierarchy, property composition, behavior lifecycle, and engine callbacks.

## Code comments

```cpp
        // Aggregate all mounted behaviors in registration order.

        // Idempotent lifecycle entry points. Engine starts behaviors before the
        // first frame and destroys them while the engine is still alive.

        // Children are borrowed, not owned. The engine only reads these lists.
```
