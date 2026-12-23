# PipelineGraph

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/editor/pipeline/PipelineGraph.md)
> Source: [PipelineModel.hpp](../../../../../../../src/editor/pipeline/PipelineModel.hpp) · [PipelineModel.cpp](../../../../../../../src/editor/pipeline/PipelineModel.cpp)
> File: [PipelineModel.hpp / PipelineModel.cpp](PipelineModel.hpp.md)

## Overview

Editor-side pipeline graph with nodes, dynamic/property links, topological order, and validation issues.

## Code comments

```cpp
    // Dynamic links are the image graph used for topological ordering. Property
    // links expose values such as the canvas size but are not dynamic edges.
```
