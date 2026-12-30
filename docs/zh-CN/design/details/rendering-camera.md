# EngineG 渲染与相机设置

> 语言：简体中文 · [English (United States)](../../../en-US/design/details/rendering-camera.md)
> 更新：2026-12-30
> 相关文档：[开发计划](../plan.md) · [编辑器设计](editor.md) · [天空盒与相机背景设计](skybox.md) · [骨骼动画系统设计（引擎侧）](skeletal-animation.md)

## 概述

渲染与相机设置描述逐相机的光栅化/光线追踪切换、超采样、光追着色器配置与画布映射。

## 事项

- [x] 光栅化相机使用各网格的 `Shader` 属性。
- [x] 相机可以独立启用光线追踪，并为每个相机设置超采样。超采样通过 push constant 传递给光线追踪着色器。
- [x] 相机可将 `raytracingShader` 指定为 `Assets/Shaders/` 下的 JSON 配置；该 JSON 的 `shader` 项指定一个 SPIR-V 计算着色器。设置为空时选用内置的 `rt.comp`。
- [x] 支持光栅化与光线追踪相机混合；每个相机独立渲染。
- [x] 光栅化与光线追踪视图使用相机的画布映射和逐相机视口。
- [x] 隐藏相机不会回退到默认相机：仍保留相机视图并按 `targetWidth`/`targetHeight` 输出全透明图像（RGBA 均为 0），不绘制天空盒、背景、场景或 3D 粒子；光栅化、光线追踪与图像图路径行为一致。
- [x] 隐藏相机的全透明图像仍作为相机的 `image` 输出进入后处理管线，Canvas 与后续图像工具继续处理该图像。
