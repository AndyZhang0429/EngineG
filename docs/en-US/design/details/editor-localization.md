# EngineG Editor Localization (Strings)

> Language: English (United States) · [简体中文](../../../zh-CN/design/details/editor-localization.md)
> Status: Implemented (updated 2026-12-23)
> Code documentation: [Strings.hpp.md](../../help/develop/src/editor/Strings.hpp.md)
> Related: [Editor Design](editor-design.md) · [Editor UI](editor-ui.md)

## Overview

The editor localizes UI text through the global `Strings` namespace and language files.

## Design Details

- The interface language can switch at runtime; startup reads it from local editor configuration and uses English when it is unrecognized.
- Windows and popups use stable title keys as identifiers, so switching language preserves docking state.
- Language files use flat keys; a missing translation falls back to English and then to the key itself.
- Chinese fonts are loaded and merged in the order resource fonts, system fonts, then the default font.
- The editor UI, data layer, and tests share one localization state.

### Files and JSON structure

| File | Language | `language` code |
| --- | --- | --- |
| `assets/json/strings_en_US.json` | English (United States) | `en-US` |
| `assets/json/strings_zh_cn.json` | Simplified Chinese | `zh-CN` |

Both files are UTF-8 (no BOM):

```json
{
  "format": "engineg.strings",
  "version": 1,
  "language": "en-US",
  "strings": {
    "engineg.preferences.title": "Preferences",
    "engineg.preferences.key_bindings.action.scene": "Scene",
    "engineg.panel.scene.title": "Scene"
  }
}
```

Constraints:

- `format` is fixed to `engineg.strings`, and `version` is currently `1`.
- `strings` is a flat object mapping keys to UTF-8 text, **not nested**.
- Both languages must have exactly the same key set. When a translation is
  missing, `getString` falls back to English (United States) and then to the
  key itself.
- Keys are lowercase and dot-separated, shaped as `engineg.<module>.<purpose>`,
  for example `engineg.preferences.key_bindings.action.scene` and
  `engineg.validation.camera.fov_range`.
- A shared button or label keeps a single key (for example
  `engineg.common.cancel`) that panels reuse.

Strings with parameters:

- When used through `Strings::format(key, args...)`, the JSON uses `{0}`, `{1}`,
  ... placeholders.
- When used directly as an ImGui `Text*`/`SetTooltip` printf format string, the
  JSON uses `%s`, `%d`, and `%zu`. Placeholders must agree across both
  languages; `editor_data_tests` checks whether `%` placeholders correspond.

### C++ interface

Header: `src/editor/Strings.hpp`; implementation: `src/editor/Strings.cpp`
(built into `engineg_editor_data`, so editor UI, data layer, and tests share one
state).

- `enum class Language { English, Chinese, SimplifiedChinese = Chinese }`;
  `languageCode()` / `languageFromCode()` convert between `en-US`, `zh-CN`, and
  common aliases (`zh_CN`, `zh-Hans-CN`, `en_US`, and so on).
- `void setLanguage(Language language)` switches the current language and merges
  `uiLanguage` into `%APPDATA%/EngineG/editor.json` (preserving existing fields
  such as recent projects and key bindings). `setLanguage(language, false)`
  switches only in memory, for tests or temporary switches.
- `std::string getString(std::string key)` returns the UTF-8 text in the current
  language; when the key is missing it falls back to English (United States) and
  then to the key itself.
- `std::string format(...)` / `formatString(key, {...})` replace `{0}`, `{1}`,
  ... placeholders; `{{` / `}}` represent literal braces.
- The first call to `getString()` / `getLanguage()` initializes automatically;
  when the editor starts, it explicitly calls `Strings::initialize()` at the
  very beginning of constructing `EditorApp`.

### Default language and persistence

1. At startup, read `uiLanguage` from `%APPDATA%/EngineG/editor.json` (also
   accepting `language`); use English (United States) when the file is missing,
   the field is absent, or the value is unrecognized.
2. The **Preferences → Language** drop-down calls `Strings::setLanguage()`, and
   `saveEditorState()` then saves the editor state; the `uiLanguage` written by
   `saveEditorState()` matches the current `Strings` language.
3. `uiLanguage` is `en-US` or `zh-CN`; other fields in `editor.json` are
   preserved when writing.

`Strings` directory lookup order:

1. The `ENGINEG_ASSETS_JSON_DIR` environment variable (pointing directly at the
   JSON directory) or `ENGINEG_ASSETS_DIR` (with `json/` beneath it).
2. The compile-time `ENGINEG_SOURCE_DIR/assets/json` (defined by the
   `engineg_editor_data` target).
3. `assets/json` under the current working directory and its parents.

### Window and popup IDs

ImGui derives dock and popup IDs from window titles, so a translated title
cannot be used directly as an ID. Use `uiTitle(key)` from `EditorShared.hpp`
uniformly:

It returns `"<title>###<key>"`: the title is displayed in the current language
while the ID is always the stable `key`. Dock layouts and popup state therefore
survive a language switch. The `kPopup*` constants now store title keys.

### Chinese fonts

The default ImGui font contains Latin glyphs only. `configureEditorFonts()` in
`Editor.cpp` merges a system CJK font into the default font:

- Windows: `%WINDIR%/Fonts/msyh.ttc`, `msyh.ttf`, `simhei.ttf`, `simsun.ttc`;
- macOS: `PingFang.ttc` and similar;
- Linux: common paths for Noto Sans CJK, WenQuanYi Micro Hei, and similar fonts;
- Set `ENGINEG_CJK_FONT` to specify a font file.

Fonts are merged at startup, so switching between Chinese and English (United
States) at runtime does not rebuild the font atlas.

### Adding a string

1. Replace the hard-coded text in the relevant module under `src/editor/` with
   `Strings::getString("engineg.<module>.<name>")` (or `Strings::format`).
2. Add one entry to `strings` in both `assets/json/strings_en_US.json` and
   `assets/json/strings_zh_cn.json`, using the same key.
3. Keep placeholders identical in both languages when placeholders are present.
4. Configure and build with `-DENGINEG_BUILD_TESTS=ON` (off by default), build
   `engineg_editor` and `editor_data_tests`, and run
   `ctest --test-dir build --output-on-failure`.

### Adding a language

1. Add a value to `Strings::Language` and register its code in `languageCode()`
   / `tryLanguageFromCode()` / `languages()`.
2. Add `strings_<code>.json` under `assets/json/`, copy every key from
   `strings_en_US.json`, and translate the values.
3. Add the display name to `languageNameKey()` in `PreferencesPanel.cpp` and to
   the JSON language-name keys (`engineg.language.*`).
4. If the language needs extra glyphs, add a font source in
   `configureEditorFonts()`.
5. Add assertions to `testStrings()` in `src/test/editor_data_tests.cpp`.

## Features

- [English and Simplified Chinese language files, flat text keys, and identical key sets.](../../help/develop/src/editor/Strings.hpp.md)
- [Text lookup, missing-translation fallback, and parameter placeholder formatting.](../../help/develop/src/editor/Strings.hpp.md)
- [Reading, saving, and immediately applying the interface language.](../../help/develop/src/editor/Strings.hpp.md)
- [Stable window and popup IDs that preserve layout across language switches.](../../help/develop/src/editor/EditorShared.hpp.md)
- [CJK font discovery and merging.](../../help/develop/src/editor/EditorApp.md)
- [Workflows for adding strings and adding languages.](../../help/develop/src/editor/Strings.hpp.md)
