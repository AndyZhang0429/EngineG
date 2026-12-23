# ProjectSession

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/editor/project/ProjectSession.md)
> Source: [ProjectSession.hpp](../../../../../../../src/editor/project/ProjectSession.hpp) · [ProjectSession.cpp](../../../../../../../src/editor/project/ProjectSession.cpp)
> File: [ProjectSession.hpp / ProjectSession.cpp](ProjectSession.hpp.md)

## Overview

Owns one open project and its on-disk truth under data.json and Objects/, handling create, load, save, and validation.

## Code comments

```cpp
// Owns one open project and its on-disk truth under Objects/ and data.json.
// P0 covers creation, loading, saving and validation; code generation, build
// and run are layered on top by later editor milestones.

        // Creates a new project at an empty (or not yet existing) directory.
        // Required directories, root objects, CMakeLists.txt, .gitignore and
        // shader templates are written. Existing non-empty directories are
        // rejected and never overwritten.

        // Loads data.json, Objects/engine.json and all Objects/<id>.json.
        // Malformed JSON, wrong formats/versions and file naming errors are
        // fatal. Semantic validation problems (missing links, duplicate
        // classes, invalid props, ...) still open the project and are exposed
        // through validation() so the user can repair them.

        // Writes data.json, engine.json and every object atomically; obsolete
        // numeric object files are removed. Semantic validation does not block
        // saving (it blocks Build in later milestones).
```

## Examples

```cpp
void testCreateOpenAndReopen(){
    const fs::path root = makeTempRoot("create");
    ProjectCreateOptions options = makeOptions();
    options.data.name = "Demo";
    options.data.target = "Demo";
    options.data.window = WindowData{1600, 900, "Demo"};

    ProjectSession session;
    std::string error;
    const bool created = session.create(root, options, error);
    if(!created){
        std::fprintf(stderr, "create failed: %s\n", error.c_str());
    }
    CHECK(created);
    CHECK(session.isOpen());
    CHECK(session.root() == fs::absolute(root).lexically_normal());
```

Source: [src/test/editor_data_tests.cpp](../../../../../../../src/test/editor_data_tests.cpp)
