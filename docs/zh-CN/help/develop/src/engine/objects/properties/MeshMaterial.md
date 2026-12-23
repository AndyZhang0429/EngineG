# MeshMaterial

> 语言：简体中文 · [English (United States)](../../../../../../../en-US/help/develop/src/engine/objects/properties/MeshMaterial.md)
> 源码：[Mesh.hpp](../../../../../../../../src/engine/objects/properties/Mesh.hpp) · [Mesh.cpp](../../../../../../../../src/engine/objects/properties/Mesh.cpp)
> 文件：[Mesh.hpp / Mesh.cpp](Mesh.hpp.md)

## 概述

网格材质：名称、贴图引用、颜色、金属度/粗糙度、法线缩放、折射率与透明设置。

## 代码注释

```cpp
    // Texture paths relative to the model file. Empty means untextured.
    // Used by file based models (OBJ/glTF/...).

    // Occlusion (R), roughness (G), metalness (B), glTF-style ORM.

    // Texture indices into Mesh::textures for self-contained models (.egm).
    // -1 means the material is untextured through that slot.

    // Absorption/albedo tint and reflection/gloss tint (F0).

    // Intrinsic refractive index of the material (0 = unspecified).
```
