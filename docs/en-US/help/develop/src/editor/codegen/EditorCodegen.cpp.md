# EditorCodegen.cpp

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/editor/codegen/EditorCodegen.cpp.md)
> Source: [EditorCodegen.cpp](../../../../../../../src/editor/codegen/EditorCodegen.cpp)
> Directory: [src/editor/codegen](README.md)

## Overview

Implements editor-driven incremental code generation outside the background build.

## Code comments

```cpp
// Editor-driven incremental code generation outside the background build.

    // Generated/ can also contain classes for objects that were deleted while
    // the editor was closed, or while a previous editor session had already
    // cleared its dirty flags. Any file outside the expected set is stale.

    // The manifest is what CodeGenerator::generate() uses to detect stale
    // class files. If it no longer matches the object set, run a full
    // regeneration even when all expected files happen to exist.
```
