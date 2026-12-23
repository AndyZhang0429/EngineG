# EngineG 开发计划

> 语言：简体中文 · [English (United States)](../../en-US/design/plan.md)
> 更新：2026-12-23
> 相关文档：[编辑器用户手册](../help/use/editor-manual.md) · [编辑器设计](details/editor-design.md) · [项目结构设计](details/project-structure.md) · [代码生成规范](details/codegen-spec.md) · [脚本设计](details/script-design.md) · [骨骼动画系统设计（引擎侧）](details/skeletal-animation-design.md) · [音频系统设计](details/audio-design.md) · [项目属性与引擎组成](details/project-properties.md) · [音视频导出设计](details/media-export-design.md)

## 当前阶段

编辑器现已支持完整的创作流程：

1. 创建或打开项目。
2. 编辑 3D/2D 物体、属性、行为、脚本和资源。
3. 通过管线图连接相机和画布。
4. 在场景、游戏和 2D 布局中预览。
5. 保存、生成代码、构建，并作为真正的 EngineG 运行时运行项目。

## 具体内容

### 项目生命周期

见 [lifecycle.md](details/lifecycle.md)。

### 首选项与快捷键

见 [preferences-shortcuts.md](details/preferences-shortcuts.md)。

### 物体、属性与脚本编辑

见 [object-property-script-editing.md](details/object-property-script-editing.md)。

### 预览与运行时

见 [preview-runtime.md](details/preview-runtime.md)。

### 管线与图像工具

见 [pipeline-image-tools.md](details/pipeline-image-tools.md)。

### 构建、代码生成与运行时模块

见 [build-codegen-runtime.md](details/build-codegen-runtime.md)。

### 渲染与相机设置

见 [rendering-camera.md](details/rendering-camera.md)。

### 平台与工具

见 [platform-tooling.md](details/platform-tooling.md)。

### 文档

见 [documentation.md](details/documentation.md)。

### 图像图功能对等

见 [image-graph-parity.md](details/image-graph-parity.md)。

### 资源工作流

见 [asset-workflow.md](details/asset-workflow.md)。

### 项目分发

见 [project-distribution.md](details/project-distribution.md)。

### 编辑体验

见 [editing-ergonomics.md](details/editing-ergonomics.md)。

### 渲染与动画后续工作

见 [rendering-animation-follow-up.md](details/rendering-animation-follow-up.md)。

### 音视频导出

见 [audio-video-export.md](details/audio-video-export.md)。

## 后续优先事项

| 优先级 | 工作 | 完成标志 |
| --- | --- | --- |
| P1 | 项目属性与引擎组成（规划）：`data.json` v2 的 `engine.graphics.window` / `engine.audio`、由 `Engine` 持有的 `EngineProperties`、将 `Engine` 拆分为图形与音频两部分，以及生成的 `EngineProperties.hpp` | v1 项目在加载/保存时迁移；生成的程序根据项目属性创建窗口和音频；编辑器可完整往返保存和恢复窗口位置、尺寸、标题、可调整大小状态及音频默认值。 |
| P1 | 图像图功能对等：让逐相机光线追踪和 OIT 通过图像工具 | 图像工具图产生与常规光栅化/光线追踪路径相同的相机输出，并通过校验。 |
| P1 | 项目着色器目录：为编辑器内预览/运行时加载并重新加载 `Assets/Shaders/` | 添加或修改项目着色器配置后，无需独立构建即可在编辑器内的游戏运行时中生效。 |
| P2 | 资源工作流：带筛选的图像/模型选择器、着色器编译/校验界面、工具缩略图 | 用户无需输入路径即可选择资源；工具节点显示预览。 |
| P2 | 项目分发：压缩包导入/导出与 SDK 打包界面 | 项目可导出、导入到新文件夹、重新生成并构建。 |
| P3 | 音视频导出与能力查询：相机/录音机的 Preview (Default) / Export (Default) 两套配置、预览/导出隔离、Engine 硬件光追与 DLSS 可行性查询、相机的 `tryHardwareRayTracing` / `dlssMode`，以及导出任务的采样率、逻辑/渲染帧率、模拟帧数/时间与默认窗口大小输出 | 预览只用预览配置、导出只用导出配置；能力查询驱动 UI 与校验；导出任务按指定参数产出音视频文件且输出大小等于默认窗口大小。 |
| P3 | 动画/编辑器工具：骨骼/动画片段检查、动画时间线、`.egm` 骨骼/动画支持 | 蒙皮模型可在编辑器中检查并进行动画制作。 |
| P3 | 编辑器历史：物体、属性和管线的撤销/重做 | 常见的编辑/删除操作可以安全撤销。 |

## 验证清单

### 项目与编辑

- 在新文件夹中创建项目，确认项目文件和着色器模板已创建。
- 打开已有项目，确认最近的项目和校验结果。
- 保存、关闭并重新打开项目，验证未保存更改提示。
- 添加、重命名、复制、更改父级并删除物体；确认根物体限制。
- 添加/移除每个属性组件，并验证检视器的往返读写。
- 创建、附加、调整顺序并删除脚本；确认物体引用已清理。
- 在首选项中重新绑定面板快捷键；验证“视图”菜单标签和键盘聚焦行为，重启编辑器确认设置持久化，然后恢复默认。
- 使用 `F2` 重命名资源文件/文件夹以及成对的 `.hpp`/`.cpp` 脚本文件；确认项目引用、“行为脚本”和脚本类名已更新；确认对必需项目文件夹的重命名会被拒绝，目标名称冲突也会被拒绝。

### 预览与渲染

- 确认场景相机的导航、选择和操纵器。
- 确认游戏预览使用项目的相机/画布，并验证开始/停止流程能够运行生成的运行时。
- 验证 2D 布局的拖动/缩放、宽高比切换和共享选择。
- 验证光栅化/光线追踪混合相机与逐相机超采样。
- 验证在独立构建中，自定义相机的 `raytracingShader` 配置会替换内置着色器。
- 验证图像工具按图顺序执行，且输出映射到画布。

### 管线与校验

- 将 `image` 连接到 `image`、`int` 连接到 `int`；验证类型不匹配的连接会被拒绝。
- 验证系统会强制检查必需的相机目标尺寸和画布图像输入。
- 验证工具/固定输入的创建、链式连接、参数编辑、工具删除和管线切断。
- 验证环路检测和缺失节点/端口错误会阻止构建/开始。
- 确认缺少 `graphicPipeInput` 的相机会被报告，并可在“管线”面板中修复。

### 构建与运行时

- 构建项目，执行开始和停止，并确认游戏视图回到停止状态的预览。
- 重新构建项目，确认 `Bin/build` 被重新创建且所有输出均编译通过。
- 删除一个物体后点击开始；确认陈旧的生成类被移除，且运行时反映当前物体集合。
- 确认构建/开始失败时会显示构建日志并保留编辑器状态。
- 运行自动化的编辑器数据和动画测试。

## 工作备注

- 构建和运行时产物可随时丢弃：`Generated/` 归代码生成器所有，`Bin/` 归构建过程所有。
- 新的开始/构建周期不应需要手动删除旧的生成类文件；陈旧文件扫描和清单检查属于预期工作流的一部分。
- 保持界面标签和手册说明与实现同步。双语[编辑器用户手册](../help/use/editor-manual.md)是编辑工作流的首要最终用户参考文档。
