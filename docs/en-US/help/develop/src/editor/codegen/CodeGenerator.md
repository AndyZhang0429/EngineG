# CodeGenerator

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/editor/codegen/CodeGenerator.md)
> Source: [CodeGenerator.hpp](../../../../../../../src/editor/codegen/CodeGenerator.hpp) · [CodeGenerator.cpp](../../../../../../../src/editor/codegen/CodeGenerator.cpp)
> File: [CodeGenerator.hpp / CodeGenerator.cpp](CodeGenerator.hpp.md)

## Overview

Project code generator that turns Objects/ into Generated/ classes, EngineState, and main.cpp.

## Code comments

```cpp
// Basic code generator: Objects/ -> Generated/Classes, EngineState, main.
// The generated project is rebuilt through the project's CMakeLists.txt.

        // Regenerates one object's class files plus EngineState. Used by the
        // editor for incremental, per-object generation.
```

## Examples

```cpp
void testCodeGeneratorBasics(){
    const fs::path root = makeTempRoot("codegen");
    ProjectSession session;
    std::string error;
    CHECK(session.create(root, makeOptions(), error));

    const bool generated = CodeGenerator::generate(
        session.project(),
        root,
        error
    );
    if(!generated){
        std::fprintf(stderr, "codegen failed: %s\n", error.c_str());
    }
    CHECK(generated);
    CHECK(fs::is_regular_file(root / "Generated" / "Classes" / "Root3D.hpp"));
    CHECK(fs::is_regular_file(root / "Generated" / "Classes" / "Root3D.cpp"));
    CHECK(fs::is_regular_file(root / "Generated" / "Classes" / "UiRoot.hpp"));
    CHECK(fs::is_regular_file(root / "Generated" / "Classes" / "UiRoot.cpp"));
    CHECK(fs::is_regular_file(root / "Generated" / "EngineState.hpp"));
    CHECK(fs::is_regular_file(root / "Generated" / "EngineState.cpp"));
    CHECK(fs::is_regular_file(root / "Generated" / "main.cpp"));
    CHECK(fs::is_regular_file(root / "Generated" / ".manifest.json"));
```

Source: [src/test/editor_data_tests.cpp](../../../../../../../src/test/editor_data_tests.cpp)
