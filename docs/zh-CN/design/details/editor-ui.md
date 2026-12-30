# EngineG 编辑器 UI 设计

> 语言：简体中文 · [English (United States)](../../../en-US/design/details/editor-ui.md)
> 状态：v4 草案（2026-12-28 更新）。v4 取代 v3。
> 代码文档：[src/editor](../../help/develop/src/editor/README.md)
> 相关文档：[编辑器设计](editor.md) · [编辑器功能设计](editor-function.md) · [Git 检视面板](git-review.md) · [游戏项目外部包](external-packages.md) · [项目浏览器预览与打开](project-browser.md)

## 概述

编辑器 UI 基于 ImGui 停靠布局，将项目、对象与属性、管线、文件、脚本、预览和构建等操作组织为可停靠面板。

## 设计细节

- 窗口标题使用稳定键作为停靠标识；切换界面语言保持停靠状态。
- 面板按职责分为编辑面板、视图面板与专用面板；文件、脚本、管线、项目、控制台与代码等各有独立入口。
- 对象树、检视器、场景与 2D 布局共享选择。
- 管线图编辑器使用节点、类型化端口与连接；连接或参数不合法时显示校验提示。
- 菜单、首选项与快捷键管理编辑器命令；快捷键更改即时生效并持久化。
- 界面文案来自语言文件；中文字体在启动时合并；错误与日志在相应面板或构建日志中显示。
- 启动时加载本地布局与语言，关闭时保存首选项。
- 规划中的 Git 检视面板提供仓库操作入口，并在中央停靠区的只读差异视图中切换文本差异与物品级差异。
- 规划中的 **外部包** 面板控制游戏项目的 LibraryLoader 子模块、包列表以及生成的 CMakeLists.txt。
- 规划中的项目浏览器交互支持单击文件后在检视器中预览，双击文件时用 VS Code（脚本/JSON）或平台默认应用打开。

## 功能

- [停靠布局与主要面板：对象、检视器、脚本、文件、管线、场景、游戏、2D 布局、项目、控制台、代码、欢迎和统计。](../../help/develop/src/editor/panels/README.md)
- [场景与 2D 视图的选择、变换操纵器、相机导航和预览控制。](preview-runtime.md)
- [管线图编辑器：节点、类型化端口、连接/切断、工具与固定输入菜单、校验提示。](pipeline-image-tools.md)
- [检视器的可折叠属性块、行为脚本列表与资源拖放。](object-property-script-editing.md)
- [Git 检视面板：仓库状态、提交、分支与物品级差异（规划）。](git-review.md)
- [外部包面板：LibraryLoader 复选框、包列表、按包名加入/删除以及受管理的 CMakeLists.txt 输出（规划）。](external-packages.md)
- [项目浏览器：单击检视器预览、双击打开、有预览器的资产内容与元信息，以及 VS Code/默认打开路由（规划）。](project-browser.md)
- [菜单、首选项、快捷键、面板聚焦与布局重置。](preferences-shortcuts.md)
- [启动/关闭流程、界面本地化、中文字体与错误/日志展示。](../../help/develop/src/editor/EditorApp.md)
