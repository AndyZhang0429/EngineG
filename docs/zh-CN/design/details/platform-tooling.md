# EngineG 平台与工具

> 语言：简体中文 · [English (United States)](../../../en-US/design/details/platform-tooling.md)
> 更新：2026-12-23
> 相关文档：[开发计划](../plan.md) · [编辑器设计](editor-design.md) · [项目结构设计](project-structure.md)

## 概述

平台与工具描述编辑器使用的文件夹选择、子进程执行、运行时加载和跨平台辅助能力。

## 事项

- [x] 文件夹选择使用 portable-file-dialogs。
- [x] 子进程执行与日志记录使用 reproc。
- [x] 运行时模块的加载/卸载使用 dylib。
- [x] 平台相关代码仅限于配置路径、文件命名和原子替换辅助函数。
- [x] 编辑器布局、模型、代码生成和项目数据测试通过现有测试目标自动运行。
