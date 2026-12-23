# Mesh

> Language: English (United States) · [简体中文](../../../../../../../zh-CN/help/develop/src/engine/objects/properties/Mesh.md)
> Source: [Mesh.hpp](../../../../../../../../src/engine/objects/properties/Mesh.hpp) · [Mesh.cpp](../../../../../../../../src/engine/objects/properties/Mesh.cpp)
> File: [Mesh.hpp / Mesh.cpp](Mesh.hpp.md)

## Overview

Mesh data: vertices, faces, submeshes, materials, embedded textures, skeleton, clips, and source path, with OBJ/Assimp load entry points.

## Code comments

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
