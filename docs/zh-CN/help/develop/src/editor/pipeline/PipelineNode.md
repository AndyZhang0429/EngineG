# PipelineNode

> 语言：简体中文 · [English (United States)](../../../../../../en-US/help/develop/src/editor/pipeline/PipelineNode.md)
> 源码：[PipelineModel.hpp](../../../../../../../src/editor/pipeline/PipelineModel.hpp) · [PipelineModel.cpp](../../../../../../../src/editor/pipeline/PipelineModel.cpp)
> 文件：[PipelineModel.hpp / PipelineModel.cpp](PipelineModel.hpp.md)

## 概述

编辑器侧的管线节点，可表示项目物体、工具或固定输入，并保存端口、属性和工具参数。

## 代码注释

```cpp
    // Positive object ids are project objects; negative ids are pipeline-only
    // tools/sources stored in engine.json.pipelineTools.

    // Parameters copied from engine.json.pipelineTools when this is a
    // pipeline-only tool/source node.
```
