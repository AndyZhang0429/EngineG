# PipelineMappingNode

> Language: English (United States) · [简体中文](../../../../../zh-CN/help/develop/src/engine/PipelineMappingNode.md)
> Source: [PipelineMappingGraph.hpp](../../../../../../src/engine/PipelineMappingGraph.hpp)
> File: [PipelineMappingGraph.hpp](PipelineMappingGraph.hpp.md)

## Overview

One validated mapping-graph node referencing a scene object or pipeline tool/fixed input.

## Code comments

```cpp
    // A camera node uses object3D; a canvas node uses object2D.

    // Pipeline-only nodes leave both pointers null and use kind.
```
