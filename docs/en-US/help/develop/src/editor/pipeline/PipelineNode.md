# PipelineNode

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/editor/pipeline/PipelineNode.md)
> Source: [PipelineModel.hpp](../../../../../../../src/editor/pipeline/PipelineModel.hpp) · [PipelineModel.cpp](../../../../../../../src/editor/pipeline/PipelineModel.cpp)
> File: [PipelineModel.hpp / PipelineModel.cpp](PipelineModel.hpp.md)

## Overview

An editor-side pipeline node representing a project object, tool, or fixed input, with ports, properties, and tool parameters.

## Code comments

```cpp
    // Positive object ids are project objects; negative ids are pipeline-only
    // tools/sources stored in engine.json.pipelineTools.

    // Parameters copied from engine.json.pipelineTools when this is a
    // pipeline-only tool/source node.
```
