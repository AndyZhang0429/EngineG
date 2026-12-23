# Skeleton

> Language: English (United States) · [简体中文](../../../../../../../zh-CN/help/develop/src/engine/objects/properties/Skeleton.md)
> Source: [Skeleton.hpp](../../../../../../../../src/engine/objects/properties/Skeleton.hpp)
> File: [Skeleton.hpp](Skeleton.hpp.md)

## Overview

Mesh skeleton-forest data including bones, inverse bind matrices, and bone-index information.

## Code comments

```cpp
    // Parent-first topological order; multiple roots (parent == -1) are allowed.

    // Optional identity root bone used by vertices without valid weights.
    // It is never targeted by animation channels. -1 means unused.
```
