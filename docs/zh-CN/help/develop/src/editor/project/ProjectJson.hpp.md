# ProjectJson.hpp / ProjectJson.cpp

> 语言：简体中文 · [English (United States)](../../../../../../en-US/help/develop/src/editor/project/ProjectJson.hpp.md)
> 源码：[ProjectJson.hpp](../../../../../../../src/editor/project/ProjectJson.hpp) · [ProjectJson.cpp](../../../../../../../src/editor/project/ProjectJson.cpp)
> 目录：[src/editor/project](README.md)

## 概述

实现 data.json、Objects/ 与 engine.json 的项目 JSON 读写接口。

## 代码注释

```cpp
// Serializers always emit UTF-8, 4-space indentation and a trailing newline.

// Parsers check JSON structure, field types, unknown fields and format/version
// headers. They do not check semantic constraints such as identifier validity,
// hierarchy links or pipe references; validateProject() does that.
```
