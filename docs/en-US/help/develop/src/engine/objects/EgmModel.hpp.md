# EgmModel.hpp / EgmModel.cpp

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/engine/objects/EgmModel.hpp.md)
> Source: [EgmModel.hpp](../../../../../../../src/engine/objects/EgmModel.hpp) · [EgmModel.cpp](../../../../../../../src/engine/objects/EgmModel.cpp)
> Directory: [src/engine/objects](README.md)

## Overview

Defines the loader interface for the self-contained .egm model container.

## Code comments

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
