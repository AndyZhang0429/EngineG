# Mesh

> 语言：简体中文 · [English (United States)](../../../../../../../en-US/help/develop/src/engine/objects/properties/Mesh.md)
> 源码：[Mesh.hpp](../../../../../../../../src/engine/objects/properties/Mesh.hpp) · [Mesh.cpp](../../../../../../../../src/engine/objects/properties/Mesh.cpp)
> 文件：[Mesh.hpp / Mesh.cpp](Mesh.hpp.md)

## 概述

网格数据：顶点、面、子网格、材质、内嵌纹理、骨骼、动画与源路径，并提供 OBJ/Assimp 加载入口。

## 代码注释

```cpp
        // Optional per-vertex attributes, parallel to vertices.

        // Empty subMeshes means one implicit submesh covering all faces.

        // Images embedded in a self-contained model file (.egm); empty for
        // file based models, which reference external textures by path.

        // Path the geometry was loaded from, empty for procedural meshes.

        // Optional skeletal data. When skeleton exists, influenceOffsets has
        // vertices.size() + 1 entries and vertex v uses
        // influences[influenceOffsets[v] .. influenceOffsets[v + 1]).

        // Incremented whenever loadModel/loadObj replaces geometry or
        // animation data. Animators use it to detect a rebind.

        // Base color in linear RGB, used for an implicit untextured submesh.

        // Replaces the current geometry with a Wavefront OBJ file.
        // Only positions and faces are imported for now; normals, UVs and
        // materials are ignored. Throws std::runtime_error on failure.

        // Loads a model through Assimp. Supports the formats enabled in the
        // Assimp build, including OBJ, glTF/GLB, FBX and PMX/PMD.
```
