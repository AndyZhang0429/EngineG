# EditorCodegen.cpp

> 语言：简体中文 · [English (United States)](../../../../../../en-US/help/develop/src/editor/codegen/EditorCodegen.cpp.md)
> 源码：[EditorCodegen.cpp](../../../../../../../src/editor/codegen/EditorCodegen.cpp)
> 目录：[src/editor/codegen](README.md)

## 概述

实现后台构建之外的编辑器内增量代码生成。

## 代码注释

```cpp
// Editor-driven incremental code generation outside the background build.

    // Generated/ can also contain classes for objects that were deleted while
    // the editor was closed, or while a previous editor session had already
    // cleared its dirty flags. Any file outside the expected set is stale.

    // The manifest is what CodeGenerator::generate() uses to detect stale
    // class files. If it no longer matches the object set, run a full
    // regeneration even when all expected files happen to exist.
```
