# MeshTexture

> Language: English (United States) · [简体中文](../../../../../../../zh-CN/help/develop/src/engine/objects/properties/MeshTexture.md)
> Source: [Mesh.hpp](../../../../../../../../src/engine/objects/properties/Mesh.hpp) · [Mesh.cpp](../../../../../../../../src/engine/objects/properties/Mesh.cpp)
> File: [Mesh.hpp / Mesh.cpp](Mesh.hpp.md)

## Overview

Image embedded in a self-contained model file, with encoded bytes and a texture-cache key.

## Code comments

```cpp
// An image stored inside a self-contained model file. The bytes are still
// encoded (PNG today); the engine decodes them through stb_image.

    // Dedup key used by the engine's texture caches.

    // Shared so copying a Mesh does not copy the image payloads.
```
