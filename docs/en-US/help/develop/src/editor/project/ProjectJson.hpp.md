# ProjectJson.hpp / ProjectJson.cpp

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/editor/project/ProjectJson.hpp.md)
> Source: [ProjectJson.hpp](../../../../../../../src/editor/project/ProjectJson.hpp) · [ProjectJson.cpp](../../../../../../../src/editor/project/ProjectJson.cpp)
> Directory: [src/editor/project](README.md)

## Overview

Implements the project JSON read/write interface for data.json, Objects/, and engine.json.

## Code comments

```cpp
// Serializers always emit UTF-8, 4-space indentation and a trailing newline.

// Parsers check JSON structure, field types, unknown fields and format/version
// headers. They do not check semantic constraints such as identifier validity,
// hierarchy links or pipe references; validateProject() does that.
```
