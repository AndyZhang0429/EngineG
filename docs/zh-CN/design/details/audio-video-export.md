# EngineG 音视频导出

> 语言：简体中文 · [English (United States)](../../../en-US/design/details/audio-video-export.md)
> 更新：2026-12-23
> 相关文档：[开发计划](../plan.md) · [音视频导出设计](media-export-design.md) · [音频系统设计](audio-design.md) · [编辑器设计](editor-design.md)

## 概述

音视频导出记录导出配置、能力查询与导出任务的规划事项，详细设计见[音视频导出设计](media-export-design.md)。

## 事项

- [ ] 在编辑器中提供音视频导出，并设计导出容器、编码器与导出界面。
- [ ] 为 `CameraProp` 与 `RecorderProp` 提供 Preview (Default) 与 Export (Default) 两套配置，并在属性块右上角提供下拉切换。
- [ ] 为 `Engine` 提供硬件光追与 DLSS 可用性查询，并为相机增加 `tryHardwareRayTracing` 与 `dlssMode` 选项。
- [ ] 实现音视频导出任务，支持指定采样率、逻辑帧率、渲染帧率与模拟帧数/时间，输出大小使用项目默认窗口大小。
