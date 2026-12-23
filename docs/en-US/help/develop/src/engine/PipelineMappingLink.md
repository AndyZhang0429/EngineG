# PipelineMappingLink

> Language: English (United States) · [简体中文](../../../../../zh-CN/help/develop/src/engine/PipelineMappingLink.md)
> Source: [PipelineMappingGraph.hpp](../../../../../../src/engine/PipelineMappingGraph.hpp)
> File: [PipelineMappingGraph.hpp](PipelineMappingGraph.hpp.md)

## Overview

A typed link between mapping nodes with dynamic/stretch flags and endpoint ports.

## Code comments

```cpp
    // Integer links carry property values (for example canvas width/height into
    // camera IO inputs) and do not participate in dynamic render ordering.

    // Image links fill the canvas rectangle; a source/target size mismatch is
    // stretched to the canvas target.

    // Port names make integer links meaningful to the renderer: the source
    // canvas's actualWidth/actualHeight feeds targetWidth/targetHeight.
```
