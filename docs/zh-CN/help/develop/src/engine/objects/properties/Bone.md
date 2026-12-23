# Bone

> 语言：简体中文 · [English (United States)](../../../../../../../en-US/help/develop/src/engine/objects/properties/Bone.md)
> 源码：[Skeleton.hpp](../../../../../../../../src/engine/objects/properties/Skeleton.hpp)
> 文件：[Skeleton.hpp](Skeleton.hpp.md)

## 概述

骨架森林中的一根骨骼，保存名称、父子关系与逆绑定变换。

## 代码注释

```cpp
// One bone of a mesh's skeleton forest. Bones are stored parent-first, so
// parent is always smaller than the bone's own index (or -1 for a root).

    // Local TRS in the bind pose.

    // Column-major: model-space bind pose -> bone-local space.
```
