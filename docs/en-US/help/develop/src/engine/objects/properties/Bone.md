# Bone

> Language: English (United States) · [简体中文](../../../../../../../zh-CN/help/develop/src/engine/objects/properties/Bone.md)
> Source: [Skeleton.hpp](../../../../../../../../src/engine/objects/properties/Skeleton.hpp)
> File: [Skeleton.hpp](Skeleton.hpp.md)

## Overview

One bone in a mesh's skeleton forest, storing its name, parent, and inverse bind transform.

## Code comments

```cpp
// One bone of a mesh's skeleton forest. Bones are stored parent-first, so
// parent is always smaller than the bone's own index (or -1 for a root).

    // Local TRS in the bind pose.

    // Column-major: model-space bind pose -> bone-local space.
```
