# EngineG 编辑器用户手册

> 语言：简体中文 · [English (United States)](../../../en-US/help/use/editor-manual.md)
> 更新：2026-12-25
> 适用于 EngineG 编辑器当前开发构建版本。

EngineG 编辑器是 EngineG 项目的创作工具。你可以用 3D 和 2D 物体搭建项目，为物体附加属性和脚本，通过管线图连接相机与画布，预览结果，并将项目代码生成后作为真正的 EngineG 运行时来运行。

典型工作流程：

1. 创建或打开项目。
2. 添加物体并编辑其属性和行为。
3. 在“管线”面板中连接相机、画布和可选的图像工具。
4. 在场景、游戏和 2D 布局中预览。
5. 保存项目。
6. 构建项目，或在“游戏”面板中点击**开始**，由编辑器构建并运行项目。

关于内部架构和文件格式，请参阅[开发者文档](../../README.md#开发者文档)。

本手册中的示例使用 Windows 风格路径，示例项目为 `D:\Projects\MyFirstProject`，目标名为 `MyFirstGame`；请将这些路径和名称替换为你机器上的实际值。需要模型的示例会使用 EngineG 源码树中的示例模型 `assets/models/ninja_head.obj`；新建项目不包含模型文件，因此可以换成 `Assets/Models/` 下的其他模型，或者跳过可选的网格步骤。

如需完整可运行的演练，请从[快速开始：相机到画布的场景](getting-started/quick-start.md)入手。后续章节逐一介绍各个面板，并提供更小的任务型示例。

## 目录

本手册按以下主题分类。选择分类可进入该分类的起始页：

- [入门](getting-started/README.md)：快速开始、项目和编辑器工作区。
- [编辑](editing/README.md)：对象、检视器和文件面板。
- [脚本](scripting/README.md)：脚本面板、脚本编写、预制体和鼠标与键盘输入。
- [渲染与视图](rendering/README.md)：管线、2D 布局、场景视图和游戏视图。
- [构建](building/README.md)：构建、代码生成与校验。
- [参考](reference/README.md)：快捷键、输入、限制和疑难解答。

## 相关文档

- [编辑器设计](../../design/details/editor.md)
- [项目结构设计](../../design/details/project-structure.md)
- [代码生成规范](../../design/details/codegen-spec.md)
- [脚本设计](../../design/details/script.md)
- [脚本编写指南](scripting/scripting.md)
- [骨骼动画系统设计（引擎侧）](../../design/details/skeletal-animation.md)
- [开发计划](../../design/plan.md)
