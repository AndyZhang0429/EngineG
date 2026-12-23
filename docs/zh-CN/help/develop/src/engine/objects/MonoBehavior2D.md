# MonoBehavior2D

> 语言：简体中文 · [English (United States)](../../../../../../en-US/help/develop/src/engine/objects/MonoBehavior2D.md)
> 源码：[MonoBehavior2D.hpp](../../../../../../../src/engine/objects/MonoBehavior2D.hpp)
> 文件：[MonoBehavior2D.hpp](MonoBehavior2D.hpp.md)

## 概述

手写 2D 行为脚本基类，生命周期与引擎绑定规则与 MonoBehavior 相同。

## 代码注释

```cpp
// 2D counterpart of MonoBehavior. The owner is a BasicObject2D, while the
// callback lifetime and engine binding rules are identical.

        // Called once before onStart, after all behaviors are attached to the engine.
```
