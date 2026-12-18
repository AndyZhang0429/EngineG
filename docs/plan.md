# EngineG 开发计划

> 更新时间：2026-12-18
> 配套：[编辑器设计](editor-design.md) · [项目结构](project-structure.md) · [代码生成规范](codegen-spec.md) · [脚本设计](script-design.md)

## 1. 当前阶段

### 已完成

- **真实 Game 运行时**：Game 窗口的 Start/Stop 已接入项目生成的真实 `EngineState`、
  自动生成的物体类和 `Scripts/` 中的脚本；运行时由进程内动态库加载，同一份代码
  也用于独立可执行文件。
- **异步构建与增量生成**：Build/Start 在后台线程执行代码生成与 CMake；编译器输出
  走独立弹窗提示，UI 不阻塞。代码生成保留“未变化文件不重写”和按物体增量生成。
- **Scene / Game / 2D Layout / Pipeline 工作区**：面板都在中央 Dock 区域，可拆分；
  Scene 与 Game 同时可见时用两个相机同时渲染。
- **2D Layout 面板**：默认 1:1（正方形）编辑框，提供非固定比例的编辑框下拉框，
  2D 坐标仍是归一化坐标。
- **属性 / 物品 / 脚本管理**：
  - Inspector 采用 Unity 风格：属性以可折叠组件块展示，字段缩进在组件下；
    `Add Property...` 添加，组件内有 Remove 按钮；Transform 是内置组件，没有删除入口；
  - Inspector 的 Behaviors 可以附加脚本、移除、上移/下移，并可接收从 Files 拖入的 `.hpp`；
  - Scripts 面板可以新建 3D/2D 脚本、列出已有脚本、删除脚本并解除对象引用、
    附加到选中物体（`View → Scripts` / `F5`）；
  - Objects 面板支持右键向当前物品添加可行的子物品（按 3D/2D 世界过滤）、
    拖拽对象到另一个对象上重父级、重命名/复制/删除；顶部添加预设下拉已移除；
  - Camera 预设会同时带 `camera` 与 `graphicPipeInput`；Inspector 的 Camera
    组件可一键补齐缺失的 Graphic Pipe Input，Pipeline 顶部也会提示被隐藏的相机
    并支持一键补齐；
  - Files 面板浏览 `Assets/` 与 `Scripts/`（`View → Files` / `F6`），文件可拖到
    Mesh Source、Shader Config、Pipeline 的 Image Path，或拖到 Behaviors 附加脚本；
  - 脚本目录递归扫描，按 header 的 `MonoBehavior` / `MonoBehavior2D` 分类。
- **平台层**：New Project / Open Project 的 `Browse...` 通过 LibraryLoader 的
  `portable-file-dialogs` 调系统文件夹选择框；构建子进程通过 `reproc` 执行并重定向
  日志；运行时模块通过 `dylib` 加载。平台文件只保留配置路径、文件命名和原子替换。
- **编辑器代码结构**：
  ```text
  src/editor/
  ├─ Editor.cpp / Editor.hpp / EditorShared.hpp   主循环、工程生命周期、共享工具
  ├─ panels/                                      Objects / Inspector / Scripts / Files / Project /
  │                                               Scene / Game / PipelineGraph / 2D Layout / Modals
  ├─ build/                                       BuildJob、EditorBuild（构建与弹窗）
  ├─ runtime/                                     EditorRuntime（运行时模块生命周期）
  ├─ preview/                                     PreviewWorld、GamePreviewWorld、EditorPreview
  ├─ pipeline/                                    PipelineModel（端口、连接、校验与拓扑排序）
  ├─ scripts/                                     ScriptCatalog（脚本目录扫描与分类）
  ├─ project/                                     工程数据、读写、校验
  └─ codegen/                                     CodeGenerator + EditorCodegen
  ```

### 管线图基础（本轮完成）

- **节点与端口**：每个相机（带 `graphicPipeInput`）和 Canvas（带 `canvas`）都是一个节点。
  端口有 `image`、`int` 两种管道类型；端口显示自己的类型。
- **端口布局**：
  - 节点分为两个圆角矩形区域：上方是 **Properties**，下方是 **IO**；
  - 属性只能作为输出，输入都在 IO 区；
  - 输入在左端，输出在右端；属性输出在 Properties 区右端；
  - 相机的大小是 IO 输入：`targetWidth`、`targetHeight`（两个整数）；
  - Canvas 暴露 `actualWidth`、`actualHeight`（两个整数属性输出），以及一个 `image`
    输入；相机暴露一个 `image` 输出。
- **管道**：
  - 管道单向、单输入单输出；同一端口只能接一根管道；
  - 不同种类的管道不能连接（image 不能接 int，反之亦然）；
  - 管道统一用实线、圆形接口和箭头表示；
  - 拖拽输出到同类型输入建立连接；右键管道直接切断；选中管道后 Delete 也可切断。
- **图像管道不固定大小**：已移除 `engine.json` 中每根图像管道的
  `imageWidth/imageHeight`。相机输出图像的大小来自 IO 的两个整数输入；Canvas 按自己
  的实际长宽接收，长宽不符时拉伸。
- **属性管道持久化**：`engine.json` 新增可选的 `propertyPipes` 数组，记录
  `sourceObject/sourcePort` → `targetObject/targetPort`；读取旧工程时兼容缺失该字段，
  旧 `imageWidth/imageHeight` 字段被忽略。
- **校验与拓扑**：
  - 任一必需输入未连接（Canvas 的 image、相机的 targetWidth/targetHeight）报错；
  - 动态（image）连接做拓扑排序，有环报错；int 属性管道是取值连接，不是动态渲染边；
  - 管线错误进入 `ProjectValidation`，因此 Build/Start 会阻止非法工程；
  - 管道类型不匹配、端口重复连接、管道指向不存在的节点/端口都会报错。
- **映射逻辑图**：
  - 新增 `engine/PipelineMappingGraph.hpp` 与 `Engine::setPipelineMappingGraph`；
  - 编辑器把“通过校验的节点 + 类型化连接”整张图传给渲染器；
  - Game 预览使用预览对象的映射图；生成的 `EngineState` 也生成同一张图，独立 exe 与
    编辑器内运行时模块都会把它交给 Engine；
  - 渲染器用整数管道设置相机的目标画面比例，用图像管道把相机画面映射到 Canvas；
    画面比例不一致时拉伸到 Canvas；
  - 图形节点只引用已有对象，不动态创建 Camera。
- **交互与菜单**：
  - Pipeline 是中央标签页，`View → Pipeline` / `F4` 聚焦；
  - 节点可拖动、画布可平移/缩放/适应窗口，`Auto Layout` 可重新排布；
  - 新增空白处右键菜单：`Add tool`（Invert / Blend / Split / Copy）、`Add fixed input`
    （Color / Value / Image）、`Auto Layout`、`Fit`、`Cut selected pipe`；
  - 顶部菜单栏的 `Tools` 已移除（Scene 工具栏仍保留 View/Move/Rotate/Scale）。
  - 右键菜单可以实际创建工具/固定输入节点，节点可连线、编辑参数、删除；
  - `Invert`、`Blend`（A/B + factor）、`Split`（R/G/B 三路图像）、`Copy`（一图两份）、
    `Color`、`Value`、`Image` 节点已接入管线图和映射图；
  - Engine 已接入离屏图像渲染图：相机输出写入纹理，工具按拓扑顺序用全屏 shader
    执行，最后把结果拉伸绘制到 Canvas；
  - 编辑器中若有 validation error，Project 面板的 `Build`、`Project → Build Project`、
    `Ctrl+B` 和 Game `Start` 都会被禁用/拒绝；
  - 相机/Canvas 通过工具节点连接时，不再产生“pipe is empty (unbound)”警告。

## 2. 图像工具与固定输入源（本轮完成）

### 目标

右键菜单中的 `Invert`、`Blend`、`Split`、`Copy` 和 `Color`、`Value`、`Image`
已经成为真正的管线节点：

```text
固定输入源 ──▶ 图像工具（可多级） ──▶ 2D Canvas
                         ▲
                         相机 / Canvas 属性
```

### 设计约束

- 工具和输入源都是**管线节点**，不是动态创建的 Camera；
- 每个端口仍必须有唯一管道类型，管道仍沿单一方向连接；
- 输入源固定输出确定的类型（Color/Image 输出 image；Value 输出 int）；
- 图像工具在图像管道上工作，固定输入源可接入工具的对应输入；
- 工具节点需持久化到工程，重新打开后位置/连线/参数保持一致；
- 映射逻辑图需要携带工具操作和输入源值，渲染器按拓扑顺序执行。

### 当前实现

- 工具节点保存在 `Objects/engine.json` 的 `pipelineTools`，连线保存在 `pipelineLinks`；
  负的节点 id 表示工具，正的对象 id 表示相机/Canvas。
- 端口：Invert 1 进 1 出；Blend 2 进 1 出并带 factor；Split 1 进 3 出（R/G/B，
  灰度通道图）；Copy 1 进 2 出；Color/Image 输出 image，Value 输出 int。
- 图像输出由离屏纹理承载，工具 shader 统一为全屏三角形 shader，按拓扑顺序执行。
- Canvas 图像输入、Camera 图像输出可以走通用图像管道；相机 `targetWidth/targetHeight`
  也可以由 `Value` 固定输入代替 Canvas 宽高。
- 相机离屏渲染仍使用现有光栅场景管线；图像工具的绘制结果在 Canvas 上按目标矩形拉伸。

### 仍待补齐

- 透明物体/OIT：图像工具路径目前只渲染不透明物体，尚未接入逐相机 OIT；
- 逐相机光线追踪已支持（每个相机独立的光追/超采样，可选相机 `raytracingShader` 配置）；但图像工具节点路径仍是光栅离屏，尚未让光追结果进入图像工具图；
- 固定输入源的更完整资产选择界面（当前 `Image` 为手动输入 `Assets/Images` 相对路径）；
- 工具节点尚未做缩略图预览。

## 3. 最终需要测试的内容

- 打开工程后 Pipeline 图与 Objects 数据一致，没有 `imageWidth/imageHeight` 字段；
- 拖拽连接 image→image、actualWidth→targetWidth、actualHeight→targetHeight；
- 拖拽 image 到 int 输入或 int 输出到 image 输入被拒绝，并显示类型不匹配；
- 删除任一整数管道后 Build/Start 报未连接错误；重新连接后恢复；
- 右键管道直接切断；选中管道后 Delete / Disconnect 可用；
- 右键空白处出现菜单，顶部菜单不再有 Tools；
- 断开宽度管道时相机画面比例使用剩余尺寸回退，重新连接后恢复；
- 保存、关闭、重新打开后 `propertyPipes` 和节点连接保持一致；
- 生成工程可以 Build，独立 exe 与编辑器内 Game Start 都可运行；
- 相机大小与 Canvas 实际大小不一致时，Canvas 拉伸显示。

## 4. 后续候选项

- 动画片段/骨骼/clip 的 Inspector 与时间轴编辑；
- 更完整的多视图渲染（包括光追和透明物体的多相机视图）；
- 资产导入、导出包与 SDK 发布流程补齐。
