# EgmModel.hpp / EgmModel.cpp

> 语言：简体中文 · [English (United States)](../../../../../../en-US/help/develop/src/engine/objects/EgmModel.hpp.md)
> 源码：[EgmModel.hpp](../../../../../../../src/engine/objects/EgmModel.hpp) · [EgmModel.cpp](../../../../../../../src/engine/objects/EgmModel.cpp)
> 目录：[src/engine/objects](README.md)

## 概述

定义 .egm 自包含模型容器的加载接口。

## 代码注释

```cpp
// Loader for the EngineG Model container (.egm).
//
// The container keeps geometry (SoA, optionally quantized), indices, materials,
// textures and the node hierarchy in one self-contained file. Everything is
// validated before use: magic/version, chunk table bounds, per chunk CRC32,
// decompressed sizes, META counts and every index or chunk reference.
//
// Node transforms are applied while flattening, because the engine currently
// renders exactly one Mesh per object; the hierarchy itself stays in the file.

// Reads a .egm file and returns the flattened geometry. Throws
// std::runtime_error with a descriptive message when the file is invalid.
```
