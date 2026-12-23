# MeshMaterial

> Language: English (United States) · [简体中文](../../../../../../../zh-CN/help/develop/src/engine/objects/properties/MeshMaterial.md)
> Source: [Mesh.hpp](../../../../../../../../src/engine/objects/properties/Mesh.hpp) · [Mesh.cpp](../../../../../../../../src/engine/objects/properties/Mesh.cpp)
> File: [Mesh.hpp / Mesh.cpp](Mesh.hpp.md)

## Overview

Mesh material: name, texture references, colors, metallic/roughness, normal scale, IOR, and alpha settings.

## Code comments

```cpp
    // Texture paths relative to the model file. Empty means untextured.
    // Used by file based models (OBJ/glTF/...).

    // Occlusion (R), roughness (G), metalness (B), glTF-style ORM.

    // Texture indices into Mesh::textures for self-contained models (.egm).
    // -1 means the material is untextured through that slot.

    // Absorption/albedo tint and reflection/gloss tint (F0).

    // Intrinsic refractive index of the material (0 = unspecified).
```
