# Strings.hpp / Strings.cpp

> 语言：简体中文 · [English (United States)](../../../../../en-US/help/develop/src/editor/Strings.hpp.md)
> 源码：[Strings.hpp](../../../../../../src/editor/Strings.hpp) · [Strings.cpp](../../../../../../src/editor/Strings.cpp)
> 目录：[src/editor](README.md)

## 概述

编辑器本地化接口：语言选择、字符串查找、缺失回退与格式化。

## 代码注释

```cpp
// Editor localization: language selection and UTF-8 string lookup by key.
//
// Every user-facing editor string lives in assets/json/strings_<language>.json.
// Keys use dotted, lower-case names such as
// "engineg.preferences.key_bindings.action.scene". The active language defaults to
// the "uiLanguage" field of %APPDATA%/EngineG/editor.json and falls back to
// English when that file or field is missing.

// Loads the catalogs and the language saved in AppData. Called automatically
// on the first getString()/getLanguage() call; calling it explicitly at
// startup makes the initial language deterministic before any UI is built.

// Switches the active language and (by default) saves it to AppData so the
// next editor start uses it. Pass persist=false for in-memory switches.

// Returns the UTF-8 text for key in the active language. Missing translations
// fall back to English, then to the key itself so callers never crash.

// Replaces {0}, {1}, ... in a translated pattern with the supplied arguments.
```

## 用例

```cpp
    Strings::setLanguage(Strings::Language::English, false);
    CHECK(Strings::getString("engineg.preferences.title") == "Preferences");
    CHECK(Strings::getString("engineg.language.chinese") == "简体中文");
    CHECK(Strings::format("engineg.editor.window_title_project", "Demo") ==
          "EngineG Editor - Demo");
    CHECK(Strings::getString("engineg.missing.key") == "engineg.missing.key");

    Strings::setLanguage(Strings::Language::Chinese, false);
    CHECK(Strings::getString("engineg.preferences.title") == "首选项");
    CHECK(Strings::getString("engineg.language.english") ==
          "English (United States)");
    CHECK(Strings::format("engineg.editor.window_title_project", "Demo") ==
          "EngineG 编辑器 - Demo");
    Strings::setLanguage(Strings::Language::English, false);
```

来源：[src/test/editor_data_tests.cpp](../../../../../../src/test/editor_data_tests.cpp)
