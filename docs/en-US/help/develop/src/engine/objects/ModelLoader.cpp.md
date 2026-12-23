# ModelLoader.cpp

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/engine/objects/ModelLoader.cpp.md)
> Source: [ModelLoader.cpp](../../../../../../../src/engine/objects/ModelLoader.cpp)
> Directory: [src/engine/objects](README.md)

## Overview

Implements model-file loading: geometry, materials, skeleton, skinning, and animation clips.

## Code comments

```cpp
// Converts a Blinn-Phong style exponent into the perceptual roughness used by
// the engine shader. The shader squares roughness to get the GGX alpha, so
// alpha = sqrt(2 / (n + 2)) becomes roughness = (2 / (n + 2))^(1/4).

    // PBR base color (RGBA) takes precedence. Non-PBR formats usually store a
    // 3-component diffuse color and a separate opacity value.

        // PBR metallic workflow: dielectric F0 = 0.04, metal F0 = base color.

            // MMD/PMX exposes no roughness or exponent: specular strength is
            // the only glossy signal. A black specular color means the surface
            // has no specular response at all, which maps to fully rough.

            // glTF OPAQUE ignores alpha completely.

// Builds the bone forest from all skinned meshes in the scene. Joint nodes and
// all of their ancestors (armature/root nodes) become bones; the order is the
// scene's DFS order, so every parent precedes its children.

    // Self-contained container: format, validation and texture decoding live in
    // EgmModel.cpp; Assimp is not involved.
```
