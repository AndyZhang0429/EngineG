# MonoBehavior2D

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/engine/objects/MonoBehavior2D.md)
> Source: [MonoBehavior2D.hpp](../../../../../../../src/engine/objects/MonoBehavior2D.hpp)
> File: [MonoBehavior2D.hpp](MonoBehavior2D.hpp.md)

## Overview

Base class for hand-written 2D behavior scripts with the same lifecycle and engine-binding rules as MonoBehavior.

## Code comments

```cpp
// 2D counterpart of MonoBehavior. The owner is a BasicObject2D, while the
// callback lifetime and engine binding rules are identical.

        // Called once before onStart, after all behaviors are attached to the engine.
```
