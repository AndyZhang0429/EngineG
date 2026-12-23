# CodeGenerator

> 语言：简体中文 · [English (United States)](../../../../../../en-US/help/develop/src/editor/codegen/CodeGenerator.md)
> 源码：[CodeGenerator.hpp](../../../../../../../src/editor/codegen/CodeGenerator.hpp) · [CodeGenerator.cpp](../../../../../../../src/editor/codegen/CodeGenerator.cpp)
> 文件：[CodeGenerator.hpp / CodeGenerator.cpp](CodeGenerator.hpp.md)

## 概述

项目代码生成器，把 Objects/ 转换为 Generated/ 下的类、EngineState 和 main.cpp。

## 代码注释

```cpp
// Basic code generator: Objects/ -> Generated/Classes, EngineState, main.
// The generated project is rebuilt through the project's CMakeLists.txt.

        // Regenerates one object's class files plus EngineState. Used by the
        // editor for incremental, per-object generation.
```

## 用例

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

来源：[src/test/editor_data_tests.cpp](../../../../../../../src/test/editor_data_tests.cpp)
