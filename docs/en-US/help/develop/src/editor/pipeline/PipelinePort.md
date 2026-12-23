# PipelinePort

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/editor/pipeline/PipelinePort.md)
> Source: [PipelineModel.hpp](../../../../../../../src/editor/pipeline/PipelineModel.hpp) · [PipelineModel.cpp](../../../../../../../src/editor/pipeline/PipelineModel.cpp)
> File: [PipelineModel.hpp / PipelineModel.cpp](PipelineModel.hpp.md)

## Overview

An input or output port on a pipeline node, with kind, dynamic/required flags, and a string value.

## Code comments

```cpp
    // True for dynamic image content (used for topological ordering). Integer
    // IO inputs can be dynamic=false while still being drawn in the IO box.
```
