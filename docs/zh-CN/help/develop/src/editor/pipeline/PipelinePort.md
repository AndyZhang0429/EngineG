# PipelinePort

> 语言：简体中文 · [English (United States)](../../../../../../en-US/help/develop/src/editor/pipeline/PipelinePort.md)
> 源码：[PipelineModel.hpp](../../../../../../../src/editor/pipeline/PipelineModel.hpp) · [PipelineModel.cpp](../../../../../../../src/editor/pipeline/PipelineModel.cpp)
> 文件：[PipelineModel.hpp / PipelineModel.cpp](PipelineModel.hpp.md)

## 概述

管线节点上的一个输入/输出端口，保存端口类型、动态/必需标志与字符串值。

## 代码注释

```cpp
    // True for dynamic image content (used for topological ordering). Integer
    // IO inputs can be dynamic=false while still being drawn in the IO box.
```
