# EngineG 游戏项目外部包

> 语言：简体中文 · [English (United States)](../../../en-US/design/details/external-packages.md)
> 状态：规划草案（2026-12-30 更新）
> 相关：[开发计划](../plan.md) · [项目结构设计](project-structure.md) · [编辑器界面](editor-ui.md) · [构建、代码生成与运行时模块](build-codegen-runtime.md) · [项目分发](project-distribution.md)

## 概述

游戏项目可能需要 EngineG 自身不包含的第三方库。本功能在编辑器中增加 **外部包** 面板：控制游戏项目是否使用 LibraryLoader，按包名管理游戏项目加载的包，并同步项目的 `CMakeLists.txt` 与 LibraryLoader Git 子模块。

该功能不改变构建 EngineG 和编辑器本身所需的依赖。未启用 LibraryLoader 的游戏项目，其 `CMakeLists.txt` 不包含外部包的 include、load、link 或 DLL 复制语句，游戏源码也无法使用本面板管理的包。启用 LibraryLoader 的项目会下载并登记 LibraryLoader 子模块，通过 LibraryLoader 加载选中的包，并使这些包的目标可供生成的游戏及其运行时模块使用。

面板不会弹出 LibraryLoader 目录选择框。无法自动解析的包会以错误形式显示在面板和构建日志中。

## 设计细节

### 1. 范围与边界

初始范围：

- 可停靠的 **外部包** 面板，包含 LibraryLoader 复选框、包列表和加入/删除控件。
- 每个项目持久化的设置：是否启用 LibraryLoader，以及游戏项目加载哪些包。
- 通过包名加入包、重复检查和基于 LibraryLoader 配方的合法包名校验。
- 在游戏项目 `CMakeLists.txt` 中生成受管理的代码块。
- 通过 Git 子模块启用 LibraryLoader；停用时修改 CMakeLists 并解除子模块登记，但保留 LibraryLoader 文件。
- 将选中的包链接到游戏目标及其生成运行时模块，并部署包的运行时 DLL。
- 无交互操作：加入包、配置或构建游戏时不得弹出 LibraryLoader 对话框。

初始不包含：

- 面板中的版本范围、包特性、构建选项或目标选择。
- 在项目包列表之外浏览、安装、卸载或删除包。
- 编辑包依赖图；包依赖由 LibraryLoader 解析。
- 通过本面板修改 EngineG 自身的依赖列表。
- 在项目停用 LibraryLoader 时删除 LibraryLoader 工作目录。
- 在关闭 LibraryLoader 设置的游戏中使用其包。

### 2. 项目设置

设置保存在 `Objects/engine.json` 的 `externalPackages` 中：

```json
{
  "externalPackages": {
    "useLibraryLoader": false,
    "packages": []
  }
}
```

- `useLibraryLoader` 是 bool，默认 `false`；不含该对象的旧项目按关闭处理。
- `packages` 是按加入顺序保存的规范化 LibraryLoader 配方名数组，默认空数组。
- 取消勾选 `useLibraryLoader` 时保留包列表。面板将列表显示为禁用状态，直到再次启用 LibraryLoader 之前不会加载或链接任何包。
- 包名去除首尾空白后使用配方目录名作为规范形式，并在列表中唯一。LibraryLoader 包名不区分大小写；面板保存规范目录名。
- 当 LibraryLoader 可用时，面板和项目校验从 `external/libraryloader/cmake/packages/<name>/package.cmake` 读取包信息。可显示的信息包括包名、版本、导入目标，以及配方是可下载还是仅本地查找。
- 不含 `externalPackages` 的旧项目按 LibraryLoader 关闭、包列表为空读取。

### 3. 面板布局与交互

面板是可停靠的编辑器窗口，标题为 **外部包**，参与布局持久化和编辑器的面板聚焦机制。

```text
[ ] 使用 LibraryLoader

+-------------+------------------+---------+------------------+
| 包          | 来源/状态        | 版本    | 目标             |
| ffmpeg      | 下载             | 9.1     | ffmpeg::avcodec  |
| ...         |                  |         |                  |
+-------------+------------------+---------+------------------+
包名：[__________________]  [加入]  [删除所选]
```

- 顶部只有一个复选框，控制游戏项目是否使用 LibraryLoader。
- 只有复选框勾选时才启用列表。未勾选时列表、包名输入框、加入和删除按钮都禁用，复选框本身始终可操作。
- 每行显示包信息。至少显示包名；配方元数据可用时显示版本、导入目标和来源/状态。没有配方信息的包显示为不可用。
- 底部一行包含包名输入框、**加入** 和 **删除所选**。加入要求包名非空且在项目 LibraryLoader 提供的配方中存在；删除移除当前选中行，未选中任何行时给出提示。
- 加入空名称、路径、包含不支持字符的名称、重复名称，或不存在对应 LibraryLoader 配方的名称时加入失败；列表和 CMakeLists.txt 保持不变，面板显示失败原因。
- 加入或删除成功后更新项目设置并重新生成 CMakeLists.txt 的受管理代码块。删除最后一个包时 LibraryLoader 仍保持启用，包列表为空。
- 子模块操作、CMakeLists 修改和 LibraryLoader 失败以带详细信息的持久状态文本显示，不依赖短暂提示。

### 4. CMakeLists.txt 规则

面板只管理游戏项目 `CMakeLists.txt` 中由标记包围的代码块；只更新这些块，不修改无关的用户 CMake 命令：

```cmake
cmake_minimum_required(VERSION 3.20)
project(Demo LANGUAGES CXX)

find_package(EngineG CONFIG REQUIRED)

# BEGIN ENGINEG LIBRARY LOADER
# Managed by the External Packages panel. Do not edit by hand.
set(PACKAGE_PROMPT OFF CACHE BOOL "Disable LibraryLoader interactive prompts" FORCE)
include("${CMAKE_CURRENT_SOURCE_DIR}/external/libraryloader/cmake/LibraryLoader.cmake")
load_package(ffmpeg NONE NONE)
load_package(zlib NONE NONE)
# END ENGINEG LIBRARY LOADER

engineg_add_project(Demo)

# BEGIN ENGINEG EXTERNAL PACKAGES
link_packages(Demo PRIVATE ffmpeg zlib)
link_packages(DemoRuntime PRIVATE ffmpeg zlib)
copy_package_dlls(Demo)
copy_package_dlls(DemoRuntime)
# END ENGINEG EXTERNAL PACKAGES
```

- 关闭 LibraryLoader 时，移除两个受管理代码块以及全部 LibraryLoader include、`load_package`、`link_packages` 和包级 `copy_package_dlls` 调用，文件回到普通的 `find_package(EngineG)` 与 `engineg_add_project` 形式。
- 启用 LibraryLoader 但包列表为空时，保留 LibraryLoader include 代码块，包链接/复制代码块为空或省略。
- 在 include LibraryLoader 之前强制关闭 `PACKAGE_PROMPT`；编辑器调用 CMake 时同时传入 `-DPACKAGE_PROMPT=OFF`。配置、构建或测试游戏项目时 LibraryLoader 不得打开目录选择框；无法自动解析的包应由面板和构建日志显示错误。
- 初始面板没有版本字段，生成的 `load_package` 调用使用配方名与 `NONE NONE` 版本范围。LibraryLoader 负责解析包依赖，并选择下载、缓存或本地探测。
- 游戏目标和生成的运行时模块都链接所选包。包的 DLL 和登记的运行时目录复制到两个输出旁边，供游戏和编辑器内游戏测试加载。
- 面板不要求用户手改生成的 CMakeLists.txt。如果用户移动或修改标记，面板将代码块视为格式错误并报错，而不是覆盖无关内容。

### 5. LibraryLoader 子模块生命周期

- 游戏项目将 LibraryLoader 放在 `external/libraryloader`，与 EngineG 源码树使用的子模块布局一致。子模块 URL 是 SDK/编辑器构建配置的 LibraryLoader 仓库，并登记到 `.gitmodules` 与 Git 索引。
- 启用 LibraryLoader 是显式操作：
  - 项目是 Git 仓库且子模块尚未登记时，编辑器对 `external/libraryloader` 执行 Git 子模块添加并登记。
  - 目录已由之前的启用操作保留下来且是有效的 LibraryLoader 检出时，编辑器重新登记并复用，不要求重新克隆。
  - 项目不是 Git 仓库时，子模块添加失败，复选框保持关闭并显示错误；编辑器不自动初始化或改写用户仓库。
  - Git 命令失败时，复选框保持关闭，不写入 LibraryLoader 代码块，并显示错误。
- 停用 LibraryLoader：
  - 移除受管理的 CMakeLists 代码块，游戏无法再使用外部头文件和库。
  - 解除子模块登记：从 Git 索引和 `.gitmodules` 中移除条目，但保留 `external/libraryloader` 工作目录及其 Git 元数据。
  - 不删除 LibraryLoader 目录、克隆缓存或包缓存；再次启用时可以复用现有检出。
  - 保留已保存的包列表，供以后再次启用时恢复；停用期间项目忽略该列表。
- 子模块操作只影响游戏项目的 LibraryLoader 条目，不改动其他子模块、无关 Git 修改或 EngineG 仓库自己的 LibraryLoader 子模块。
- 子模块操作无法干净完成时，编辑器尽可能回滚自己的 CMakeLists 和设置修改，并报告 Git 错误。

### 6. 构建、运行时与校验

- 启用 LibraryLoader 后，游戏构建使用包含 LibraryLoader 代码块的 CMakeLists，下载或解析所列配方，并链接到游戏和运行时目标；正常的代码生成与游戏测试流程不变。
- 关闭 LibraryLoader 后，即使 `externalPackages.packages` 中仍保存包，外部包也不可用。源码包含不可用头文件时构建失败；面板不会静默回退到 EngineG 自身的库。
- 对启用 LibraryLoader 的项目，若子模块缺失、所列包没有有效配方，或 CMakeLists 受管理代码块格式错误，项目校验报错；这些错误阻止构建和游戏测试，并链接到外部包面板。
- 构建与配置输出显示在现有构建日志中，不隐藏 LibraryLoader 诊断信息；失败信息包含包名以及缺失的依赖或命令。
- 包解析与编辑器自身 EngineG 依赖配置相互独立；在游戏中启用包不改变 EngineG 编辑器二进制的依赖。

### 7. 测试与验证

- 项目数据测试覆盖 `externalPackages` 默认值、JSON 往返、包顺序、重复处理和关闭时保留包列表。
- 面板逻辑测试覆盖禁用控件、有效加入、无效/重复加入、删除和选中行行为。
- CMake 生成测试比较启用、停用、空列表和多包时的输出，并验证无关 CMake 文本未被修改。
- Git 测试使用临时仓库和临时本地 LibraryLoader 检出，验证启用、停用、无需重新克隆的再次启用，以及停用后文件保留。
- CMake 集成测试验证在 include LibraryLoader 前已关闭 `PACKAGE_PROMPT`，且加载所选包时不要求交互式选择框。
- 运行时集成测试验证游戏及其运行时模块能包含并链接一个所选包，且包 DLL 部署到两个输出旁边。

## 事项

- [ ] 加入带 `useLibraryLoader` 与有序包列表的 `externalPackages` 设置。
- [ ] 加入 **外部包** 面板，包含启用复选框、包列表、包信息、包名输入框、加入和删除按钮。
- [ ] 按 LibraryLoader 配方校验包名，拒绝空、非法、重复和不存在的名称。
- [ ] 为启用、停用和空包列表生成并更新受管理的 CMakeLists 代码块，同时保留无关 CMake 内容。
- [ ] 实现 LibraryLoader Git 子模块的启用、停用、解除和复用，且不删除工作目录。
- [ ] 强制 LibraryLoader 无交互运行，并在面板与构建日志中显示缺失包。
- [ ] 将包链接到游戏与运行时目标，并部署运行时 DLL。
- [ ] 为无效 LibraryLoader 状态增加项目校验错误，并增加面板、CMake 输出、Git 生命周期和运行时用包的测试。
