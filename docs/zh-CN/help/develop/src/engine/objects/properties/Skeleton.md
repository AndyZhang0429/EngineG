# Skeleton

> 语言：简体中文 · [English (United States)](../../../../../../../en-US/help/develop/src/engine/objects/properties/Skeleton.md)
> 源码：[Skeleton.hpp](../../../../../../../../src/engine/objects/properties/Skeleton.hpp)
> 文件：[Skeleton.hpp](Skeleton.hpp.md)

## 概述

网格的骨骼森林数据，包含骨骼、逆绑定矩阵与骨骼索引信息。

## 代码注释

```cpp
    // Parent-first topological order; multiple roots (parent == -1) are allowed.

    // Optional identity root bone used by vertices without valid weights.
    // It is never targeted by animation channels. -1 means unused.
```
