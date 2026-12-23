# EngineG 编辑器功能设计

> 语言：简体中文 · [English (United States)](../../../en-US/design/details/editor-function.md)
> 状态：v4 草案（2026-12-23 更新）。v4 取代 v3。
> 代码文档：[src/editor](../../help/develop/src/editor/README.md)
> 相关文档：[编辑器设计](editor-design.md) · [编辑器 UI](editor-ui.md) · [开发计划](../plan.md)

## 概述

编辑器功能围绕代码生成的 3D/2D 项目展开：用户创建或打开项目，编辑物体、属性、行为脚本与管线图，在场景、游戏和 2D 布局视图中预览，然后构建并运行生成的运行时。功能设计覆盖项目生命周期、对象与脚本编辑、管线与图像工具、预览与运行时、构建与分发，以及引擎和 SDK 的接入。

## 设计细节

- 编辑器以对象与引擎状态为项目源数据；代码生成器由源数据与行为源码生成可构建项目。
- 构建与运行在后台执行；开始与停止控制编辑器内生成的运行时。
- 场景视图使用编辑器相机，游戏视图使用项目运行相机，2D 布局使用项目画布与 2D 物体。
- 对象树、检视器与编辑视图共享选择；文件与脚本操作会更新项目中已知引用。
- 管线图连接相机、画布与图像工具；校验阻止无效图进入构建与运行。
- 脚本、骨骼动画、音频、相机与天空盒等系统通过统一属性与生成契约接入编辑器。
- 项目导出/导入压缩包、SDK 打包与游戏运行包属于项目分发流程，分阶段实现。
- 首选项、快捷键和界面语言属于本地编辑器设置。

## 功能

- [项目生命周期：新建、打开、保存、关闭、退出、最近项目与未保存更改提示。](lifecycle.md)
- [物体、属性组件与行为脚本编辑，以及文件面板和重命名引用更新。](object-property-script-editing.md)
- [管线图、图像工具、相机/画布端口和校验。](pipeline-image-tools.md)
- [场景、游戏与 2D 布局预览，以及开始/停止编辑器内运行时。](preview-runtime.md)
- [代码生成、异步构建、重新构建与自动生成同步。](build-codegen-runtime.md)
- [项目压缩包导出/导入与 SDK/游戏运行包（规划）。](project-distribution.md)
- [脚本系统集成。](script-design.md)
- [骨骼动画系统集成。](skeletal-animation-design.md)
- [音频系统集成。](audio-design.md)
- [相机与天空盒系统集成。](skybox-design.md)
- [编辑器首选项与快捷键。](preferences-shortcuts.md)
- [编辑器本地化设置。](editor-localization.md)
