# BasicObject

> 语言：简体中文 · [English (United States)](../../../../../../en-US/help/develop/src/engine/objects/BasicObject.md)
> 源码：[BasicObject.hpp](../../../../../../../src/engine/objects/BasicObject.hpp) · [BasicObject.cpp](../../../../../../../src/engine/objects/BasicObject.cpp)
> 文件：[BasicObject.hpp / BasicObject.cpp](BasicObject.hpp.md)

## 概述

3D 场景物体基类，提供层级、属性组合、行为生命周期与引擎回调。

## 代码注释

```cpp
        // Aggregate all mounted behaviors in registration order.

        // Idempotent lifecycle entry points. Engine starts behaviors before the
        // first frame and destroys them while the engine is still alive.

        // Children are borrowed, not owned. The engine only reads these lists.
```
