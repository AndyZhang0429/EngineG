# EngineG 编辑器本地化（Strings）

> 语言：简体中文 · [English (United States)](../../../en-US/design/details/editor-localization.md)
> 状态：已实现（2026-12-23 更新）
> 代码文档：[Strings.hpp.md](../../help/develop/src/editor/Strings.hpp.md)
> 相关文档：[编辑器设计](editor-design.md) · [编辑器 UI](editor-ui.md)

## 概述

编辑器通过全局 `Strings` 命名空间与语言文件提供界面文案本地化。

## 设计细节

- 界面语言可在运行时切换；启动时从本地编辑器配置读取语言，无法识别时使用英文。
- 窗口与弹窗使用稳定的标题键作为标识，切换语言保持停靠状态。
- 语言文件采用扁平键；缺失翻译先回退英文，再回退键名。
- 中文字体按资源字体、系统字体与默认字体的顺序加载并合并。
- 编辑器界面、数据层与测试共用同一份本地化状态。

### 文件与 JSON 结构

| 文件 | 语言 | `language` 代码 |
| --- | --- | --- |
| `assets/json/strings_en_US.json` | English (United States) | `en-US` |
| `assets/json/strings_zh_cn.json` | 简体中文 | `zh-CN` |

每个文件均为 UTF-8（无 BOM）编码：

```json
{
  "format": "engineg.strings",
  "version": 1,
  "language": "zh-CN",
  "strings": {
    "engineg.preferences.title": "首选项",
    "engineg.preferences.key_bindings.action.scene": "场景",
    "engineg.panel.scene.title": "场景"
  }
}
```

约束：

- `format` 固定为 `engineg.strings`，`version` 当前为 `1`；
- `strings` 是扁平的“键 → UTF-8 文案”对象，**不嵌套**；
- 两份语言的键集合必须完全一致；缺翻译时 `getString` 先回退英文，再回退键名本身；
- 键名统一使用小写、点号分层，格式为 `engineg.<module>.<purpose>`，例如 `engineg.preferences.key_bindings.action.scene`、`engineg.validation.camera.fov_range`；
- 同一条通用按钮/标签只保留一个键（如 `engineg.common.cancel`），由各面板复用。

带参数的文案：

- 通过 `Strings::format(key, args...)` 使用时，JSON 中写 `{0}`、`{1}`……占位符；
- 直接作为 ImGui `Text*`/`SetTooltip` 的 printf 格式串使用时，JSON 中写 `%s`、`%d`、`%zu`。两种语言中的占位符必须一致，`editor_data_tests` 会检查 `%` 占位符是否对应。

### C++ 接口

头文件：`src/editor/Strings.hpp`；实现：`src/editor/Strings.cpp`（编入 `engineg_editor_data`，编辑器 UI、数据层与测试共用同一份状态）。

- `enum class Language { English, Chinese, SimplifiedChinese = Chinese }`；`languageCode()` / `languageFromCode()` 在 `en-US`、`zh-CN` 及常见别名（`zh_CN`、`zh-Hans-CN`、`en_US` 等）之间转换。
- `void setLanguage(Language language)`：切换当前语言并把 `uiLanguage` 合并写入 `%APPDATA%/EngineG/editor.json`（保留最近项目、快捷键等已有字段）。`setLanguage(language, false)` 只切换内存状态，供测试或临时切换使用。
- `std::string getString(std::string key)`：返回当前语言的 UTF-8 文案；键不存在时回退英文，再回退键名。
- `std::string format(...)` / `formatString(key, {...})`：替换 `{0}`、`{1}`……占位符；`{{` / `}}` 表示字面花括号。
- 首次调用 `getString()` / `getLanguage()` 时会自动初始化；编辑器启动时在构造 `EditorApp` 的最开始显式调用 `Strings::initialize()`。

### 默认语言与持久化

1. 启动时读取 `%APPDATA%/EngineG/editor.json` 的 `uiLanguage`（兼容读取 `language`）；文件不存在、字段缺失或值无法识别时使用 English (United States)。
2. **首选项 → 语言** 下拉框调用 `Strings::setLanguage()`，随后由 `saveEditorState()` 保存编辑器状态；`saveEditorState()` 写入的 `uiLanguage` 与 `Strings` 当前语言保持一致。
3. `uiLanguage` 取值为 `en-US` 或 `zh-CN`，写回时保留 `editor.json` 中其它字段。

`Strings` 的目录查找顺序：

1. 环境变量 `ENGINEG_ASSETS_JSON_DIR`（直接指向 JSON 目录）或 `ENGINEG_ASSETS_DIR`（其下的 `json/`）；
2. 编译期 `ENGINEG_SOURCE_DIR/assets/json`（由 `engineg_editor_data` 目标定义）；
3. 当前工作目录及其上级的 `assets/json`。

### 窗口/弹窗 ID

ImGui 用窗口标题生成停靠与弹窗 ID，因此不能直接把翻译后的标题当作 ID。统一使用 `EditorShared.hpp` 中的 `uiTitle(key)`：

它返回 `"<title>###<key>"`：显示当前语言的标题，ID 始终是稳定的 `key`。因此切换语言后，停靠布局与弹窗状态都不会丢失。`kPopup*` 常量现在保存的是标题键。

### 中文字体

默认 ImGui 字体只含拉丁字形。`Editor.cpp` 的 `configureEditorFonts()` 会把系统中文字体合并到默认字体：

- Windows：`%WINDIR%/Fonts/msyh.ttc`、`msyh.ttf`、`simhei.ttf`、`simsun.ttc`；
- macOS：`PingFang.ttc` 等；
- Linux：Noto Sans CJK、文泉驿微米黑等常见路径；
- 可用 `ENGINEG_CJK_FONT` 指定字体文件。

字体在启动时合并，因此运行中切换中英文无需重建字体图集。

### 新增一条文案

1. 在 `src/editor/` 对应模块里用 `Strings::getString("engineg.<module>.<name>")`（或 `Strings::format`）替换硬编码；
2. 在 `assets/json/strings_en_US.json` 与 `assets/json/strings_zh_cn.json` 的 `strings` 中各加一条，键名相同；
3. 带占位符时保持两种语言的占位符一致；
4. 以 `-DENGINEG_BUILD_TESTS=ON` 配置并构建（默认关闭），构建 `engineg_editor` 与 `editor_data_tests`，并运行 `ctest --test-dir build --output-on-failure`。

### 新增一种语言

1. 在 `Strings::Language` 增加枚举值，并在 `languageCode()` / `tryLanguageFromCode()` / `languages()` 中登记代码；
2. 在 `assets/json/` 增加 `strings_<code>.json`，复制 `strings_en_US.json` 的全部键并翻译；
3. 在 `PreferencesPanel.cpp` 的 `languageNameKey()` 与 JSON 的语言名称键（`engineg.language.*`）中补充显示名；
4. 如果该语言需要额外字形，在 `configureEditorFonts()` 中补充字体来源；
5. 在 `src/test/editor_data_tests.cpp` 的 `testStrings()` 中增加断言。

## 功能

- [英文与简体中文语言文件、扁平文案键及一致的键集合。](../../help/develop/src/editor/Strings.hpp.md)
- [文案读取、缺失回退与参数占位符格式化。](../../help/develop/src/editor/Strings.hpp.md)
- [界面语言的读取、保存与即时切换。](../../help/develop/src/editor/Strings.hpp.md)
- [稳定的窗口与弹窗 ID，切换语言不丢失布局。](../../help/develop/src/editor/EditorShared.hpp.md)
- [中文字体发现与合并。](../../help/develop/src/editor/EditorApp.md)
- [新增文案与新增语言的流程。](../../help/develop/src/editor/Strings.hpp.md)
