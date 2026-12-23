# MeshTexture

> 语言：简体中文 · [English (United States)](../../../../../../../en-US/help/develop/src/engine/objects/properties/MeshTexture.md)
> 源码：[Mesh.hpp](../../../../../../../../src/engine/objects/properties/Mesh.hpp) · [Mesh.cpp](../../../../../../../../src/engine/objects/properties/Mesh.cpp)
> 文件：[Mesh.hpp / Mesh.cpp](Mesh.hpp.md)

## 概述

自包含模型文件中内嵌的图像，保存编码数据和纹理缓存键。

## 代码注释

```cpp
// An image stored inside a self-contained model file. The bytes are still
// encoded (PNG today); the engine decodes them through stb_image.

    // Dedup key used by the engine's texture caches.

    // Shared so copying a Mesh does not copy the image payloads.
```
