# PipelineMappingNode

> 语言：简体中文 · [English (United States)](../../../../../en-US/help/develop/src/engine/PipelineMappingNode.md)
> 源码：[PipelineMappingGraph.hpp](../../../../../../src/engine/PipelineMappingGraph.hpp)
> 文件：[PipelineMappingGraph.hpp](PipelineMappingGraph.hpp.md)

## 概述

映射图中的一个已校验节点，引用场景物体或管线工具/固定输入。

## 代码注释

```cpp
    // A camera node uses object3D; a canvas node uses object2D.

    // Pipeline-only nodes leave both pointers null and use kind.
```
