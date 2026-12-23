# PipelineGraph

> 语言：简体中文 · [English (United States)](../../../../../../en-US/help/develop/src/editor/pipeline/PipelineGraph.md)
> 源码：[PipelineModel.hpp](../../../../../../../src/editor/pipeline/PipelineModel.hpp) · [PipelineModel.cpp](../../../../../../../src/editor/pipeline/PipelineModel.cpp)
> 文件：[PipelineModel.hpp / PipelineModel.cpp](PipelineModel.hpp.md)

## 概述

编辑器侧管线图，包含节点、动态/属性连接、拓扑顺序与校验问题。

## 代码注释

```cpp
    // Dynamic links are the image graph used for topological ordering. Property
    // links expose values such as the canvas size but are not dynamic edges.
```
