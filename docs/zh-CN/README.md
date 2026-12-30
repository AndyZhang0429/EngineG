# EngineG 文档

简体中文文档与 [English (United States) documentation](../en-US/README.md) 保持同步。两套文档使用相同的目录结构、文件名与章节结构。

## 设计文档

- [开发计划](design/plan.md)
- [项目结构设计](design/details/project-structure.md)
- [项目属性与引擎组成](design/details/project-properties.md)
- [属性与物品](design/details/properties.md)
- [编辑器设计](design/details/editor.md)
- [编辑器功能设计](design/details/editor-function.md)
- [编辑器 UI](design/details/editor-ui.md)
- [编辑器本地化（Strings）](design/details/editor-localization.md)
- [Git 检视面板](design/details/git-review.md)
- [游戏项目外部包](design/details/external-packages.md)
- [项目浏览器预览与打开](design/details/project-browser.md)
- [代码生成规范](design/details/codegen-spec.md)
- [脚本设计](design/details/script.md)
- [骨骼动画系统设计（引擎侧）](design/details/skeletal-animation.md)
- [音频系统设计](design/details/audio.md)
- [音视频导出设计](design/details/audio-video-export.md)
- [天空盒与相机背景设计](design/details/skybox.md)

计划中各项功能的详细说明位于 `design/details/`，可从[开发计划](design/plan.md)进入。

## 使用文档

- [编辑器用户手册](help/use/editor-manual.md)
- [脚本编写指南](help/use/scripting/scripting.md)
- [预制体与 dynamic_children](help/use/scripting/prefab.md)
- [鼠标与键盘输入](help/use/scripting/input.md)

## 开发者文档

- [开发者文档](help/develop/README.md)
- [Engine 代码文档](help/develop/src/engine/README.md)
- [编辑器代码文档](help/develop/src/editor/README.md)

## 目录约定

- 设计文档位于 `design/` 与 `design/details/`，保留概述、设计细节和功能；程序实现代码见源码文件。
- `## 功能` 的每个条目必须是指向外部文档的链接；无法外链的功能写入 `## 事项`，设计细节写入 `## 设计细节`，仅摘要内容写入 `## 概述`。
- `## 设计细节` 可包含设计说明、Mermaid 图、表格、JSON/数据结构和算法概述；源码文件是实现代码的真源。
- `## 事项` 使用正向、可执行的表述描述待办，不写“尚未完成”“仍需……”；未完成的事项也写成要做的动作。
- 使用文档位于 `help/use/`；编辑器用户手册的章节页按主题放在 `help/use/` 下的一层分类文件夹中，每个分类通过其 `README.md` 起始页进入，脚本编写指南位于脚本分类文件夹中，入口页 `help/use/editor-manual.md` 提供分类目录。开发者文档位于 `help/develop/`，覆盖 `src/editor` 与 `src/engine`，按源码目录、文件对和头文件类型组织。
- 开发者文档包含目录/文件/类概述、源码注释与用例；概述使用当前语言，源码注释与用例保留原文。
- 每篇文档都有简体中文与英文两个版本，基础文件名相同，语言由 `en-US/` 或 `zh-CN/` 目录标识。
- 文档内链接指向同一语言的文档；每篇文档的头部都提供语言切换链接。
- 文件名按文档主题命名，不使用提示未完成或已完成状态的词汇，也不包含 `design`。
- 所有文件均为 UTF-8（无 BOM）编码的 Markdown。
