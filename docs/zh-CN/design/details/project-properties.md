# EngineG 项目属性与引擎组成

> 语言：简体中文 · [English (United States)](../../../en-US/design/details/project-properties.md)
> 状态：已实现（2026-12-26 更新）
> 相关文档：[项目结构设计](project-structure.md) · [编辑器设计](editor.md) · [音视频导出设计](audio-video-export.md)

## 概述

项目属性与引擎组成定义项目的引擎默认配置，以及 Engine 图形与音频两部分的结构与接口。

## 设计细节

- 项目标识与引擎默认配置属于项目属性；默认窗口、音频与逻辑帧率设置保存在其中。
- 旧版项目数据在读取时迁移到新的引擎属性分组；版本或字段不合法时拒绝加载。
- 引擎在构造时接收并持有只读项目属性，据此创建窗口和音频系统；运行期修改不写回项目。
- 运行期的引擎分为图形与音频两个部分，共享生命周期和线程边界。
- 生成程序在启动时使用项目属性；运行期状态与编辑器本地状态不属于项目属性。

### 1. 目标与归属

- `data.json` 保存**项目属性**：项目标识（`name` / `target`）和**引擎属性**（`engine`）。
- 引擎属性分为**图像部分（`engine.graphics`）**与**音频部分（`engine.audio`）**，与 `Engine` 的两个运行时部分一一对应。
- 属性归引擎所有：`Engine` 在构造时接收并持有 `EngineProperties`，通过 `engine.properties()` 只读访问；生成程序不再把窗口参数写成散落的构造实参，也不在运行期重新读取 `data.json`。
- 编辑器只负责编辑和校验；生成器把 `data.json.engine` 编成 `Generated/EngineProperties.hpp`，由生成的 `main.cpp` 传给 `Engine`。
- 项目的本地界面状态（最近项目、面板布局、快捷键、编辑器语言）仍放在 `%APPDATA%/EngineG/editor.json`，不属于项目属性，也不进入引擎。

### 2. `data.json` v2（项目属性）

```json
{
  "format": "engineg.data",
  "version": 2,
  "name": "Demo",
  "target": "Demo",
  "engine": {
    "graphics": {
      "window": {
        "x": null,
        "y": null,
        "width": 1600,
        "height": 900,
        "title": "Demo",
        "resizable": true
      }
    },
    "audio": {
      "masterVolume": 0.85,
      "muted": false
    },
    "logic": {
      "frameRate": 60
    }
  }
}
```

#### 2.1 `engine.graphics.window`（默认窗口属性）

| 字段 | 类型 | 默认 | 说明 |
| --- | --- | --- | --- |
| `x` | int 或 null | `null` | 生成程序窗口左上角的桌面坐标（像素）；`null`/缺省表示在主显示器工作区居中 |
| `y` | int 或 null | `null` | 同 `x`；提供坐标时，平台把窗口钳制到可见工作区内，避免完全落在屏幕外 |
| `width` | int | `1600` | 初始窗口宽度，必须大于 0 |
| `height` | int | `900` | 初始窗口高度，必须大于 0 |
| `title` | string | 项目 `name` | 初始窗口标题；空字符串回退为项目名 |
| `resizable` | bool | `true` | 窗口是否允许用户调整大小 |

窗口属性只在图像部分创建窗口时生效；运行期用户调整大小由窗口系统处理，不回写项目属性。

音视频导出的输出宽度和高度同样使用这里定义的默认窗口宽度与高度；见[音视频导出设计](audio-video-export.md)。

#### 2.2 `engine.audio`（默认音频配置）

| 字段 | 类型 | 默认 | 说明 |
| --- | --- | --- | --- |
| `masterVolume` | number [0,1] | `0.85` | 启动时的主输出音量；可被运行期的 `AudioControl::setMasterVolume()` 修改 |
| `muted` | bool | `false` | 启动时是否静音；可被运行期的 `AudioControl::setMuted()` 修改 |

职责边界：

- 全局音频设置（采样率、声部上限、声学质量与 OpenAL 多普勒）与音频节点图（`audioTools` / `audioLinks`）一起保存在 `Objects/engine.json` 的 `audioPipeline` 字段中，随项目保存；不再使用 `Assets/Audio/pipeline.json`；
- `data.json.engine.audio` 只保存启动默认：主输出音量、静音状态；
- 输出总音量由项目属性的 `masterVolume` 初始化，运行期通过 `AudioControl` 修改；
- 声源自身的字段（`audioEmitter` / `audioSource2D` / `recorder` / `acoustic`）仍属于 `Objects/<id>.json`，不属于项目属性。

`engine.graphics` 与 `engine.audio` 是开放分组：后续增加引擎级属性（如显示/质量选项或更多音频默认）时，直接放入对应分组；任何不属于引擎的编辑器本地设置都不写入 `data.json`。

#### 2.3 `engine.logic`（逻辑帧率）

| 字段 | 类型 | 默认 | 说明 |
| --- | --- | --- | --- |
| `frameRate` | number（double），> 0 | `60` | 游戏运行逻辑帧率（Hz），可为小数，无上限；输入不符合（非正数或非有限值）时回退为 60。每个逻辑步固定推进 `1 / frameRate` 秒 |

生成程序与编辑器内嵌的游戏运行时都按该帧率固定步进逻辑；渲染仍按显示帧率刷新，不随逻辑帧率变化。逻辑帧率越高，行为更新越频繁；越低，单步推进的时间越长。

#### 2.4 版本与迁移

- `format` 仍为 `engineg.data`，`version` 升为 `2`；更高版本拒绝打开。
- 读取 v1 时自动迁移到 v2：
  - 顶层 `window { width, height, title }` → `engine.graphics.window`，补 `x: null`、`y: null`、`resizable: true`；
  - `engine.audio` 与 `engine.logic` 使用上表默认值；
  - 内存中升级为 v2，保存或导出时写 v2；导入包同时接受 v1 与 v2。
- v2 拒绝顶层 `window` 与 `engine.graphics` / `engine.audio` / `engine.logic` 内的未知字段（与现有严格 schema 风格一致）。
- 打开、导入、校验和生成器都以 v2 的规范化结构为准；v1 数据只出现在读取边界。

### 3. EngineProperties 与生成代码

#### 3.1 C++ 属性类型（公开头 `engine/EngineProperties.hpp`）

- 字段名与默认值和 `data.json.engine` 一一对应；
- 属性是值类型，构造 `Engine` 时拷贝进引擎；`Engine` 不依赖编辑器的 JSON 解析器，也不在运行期读取 `data.json`；
- 编辑器数据层复用同一套语义（`ProjectData.engine` 持有对应字段），避免出现两套 schema。

#### 3.2 生成物

生成器新增 `Generated/EngineProperties.hpp`（并加入 `.manifest.json`）：

生成的 `main.cpp`：

- 生成器只读 `data.json.engine`（若为 v1，先按 §2.3 迁移），不修改用户数据；
- `EngineProperties.hpp` 由生成器完全重建，不手改；
- 资产根仍需先于 `EngineState` / `Engine` 设置，保证音频管线路径和模型/着色器查找都能相对 `Assets/` 解析。

#### 3.3 运行期规则

- `engine.properties()` 返回构造时的只读 `EngineProperties`；
- 运行期可变的只有由显式 API 管理的状态：窗口大小/位置由窗口系统改变，音频输出由 `engine.audio().setMasterVolume()` / `setMuted()` 改变；这些运行态变化不会写回项目属性；
- `engine.logic.frameRate` 由生成程序与编辑器游戏运行时读取，分别驱动各自的固定步长逻辑循环；
- 编辑器内嵌的 Scene/静态 Game 预览 `Engine` 使用编辑器自身的预览属性（嵌入编辑器窗口），不播放音频，不套用项目的默认窗口位置/大小；只有通过“开始”运行游戏测试或生成程序（构建后运行，或外部启动）时才使用项目的音频配置；
- 脚本可通过 `engine().properties()` 读取项目属性，并通过 `engine().audio()` / `engine().graphics()` 访问两部分。

### 4. Engine 的组成：图像部分与音频部分

#### 4.1 结构

```mermaid
flowchart TB
    data["data.json.engine<br/>EngineProperties"] --> gen["Generated/EngineProperties.hpp"]
    gen --> engine
    state["EngineState（生成的物体树）"] --> engine
    subgraph engine["Engine（门面：共享场景根、update、行为生命周期）"]
        facade["Engine<br/>properties() / update(dt) / shouldClose()"]
        gfx["图像部分 GraphicsSystem<br/>窗口 / Vulkan / 渲染 / 图形资源"]
        aud["音频部分 AudioSystem<br/>OpenAL Soft / 解码 / 2D 节点图 / 声学"]
        facade --> gfx
        facade --> aud
    end
```

`Engine` 对外仍是一个门面，内部只由两个运行时部分组成：

| 部分 | 职责 |
| --- | --- |
| 图像部分 `GraphicsSystem` | 按 `properties.graphics.window` 创建窗口（位置/大小/标题/可调整大小）；GLFW/Vulkan 上下文、渲染器、图形资源缓存、相机/预览、`render()` 与图形重载 |
| 音频部分 `AudioSystem` | 初始化 OpenAL Soft、应用 2D 音频节点图与全局音频设置、设置初始音量/静音；PCM 解码与缓冲队列、3D/2D 声源、录音器 listener、声学追踪、2D 节点图混音与 3D 空间化（详见[音频系统设计](audio.md)） |

共享的场景根、`EngineState` 物体树、行为生命周期、`update(dt)` 调度和线程同步仍由 `Engine` 门面负责；它们不是第三个“部分”，只负责协调图像与音频。

#### 4.2 接口规划

旧构造重载 `Engine(root3D, root2D, width, height, title)` 在过渡期保留给 `src/test` 样例和编辑器预览，内部用这组参数构造默认的 `EngineProperties`；生成程序与新代码只使用带 `EngineProperties` 的构造。

#### 4.3 生命周期与线程

1. `Engine` 保存 `properties`；先执行行为的 `attach` / `init`（`onInit`，早于窗口/Vulkan；行为脚本可设置声源属性）。
2. 构造**图像部分**：按 `properties.graphics.window` 创建窗口与 Vulkan 资源；窗口居中与位置钳制由该部分完成；初始化失败则抛异常（与当前行为一致）。
3. 启动行为的 `onStart`。
4. 构造并启动**音频部分**：初始化 OpenAL Soft（无设备或缺库时降级为禁用音频并告警，不阻止图像部分启动）、应用 `masterVolume` 与 `muted`、应用 `EngineState::audioGraph()` / `audioPipeline()`，并发布初始的 `AudioSceneSnapshot`。
5. 运行期：逻辑线程调用 `engine.update(dt)`（行为、动画与音频快照）；渲染线程调用 `engine.render()`（转发到图像部分）；音频部分由 OpenAL Soft 混音线程和引擎音频服务线程独立运行。
6. 析构：先触发行为的 `onDestroy`/`detach`，再停止并销毁**音频部分**（音频服务线程、声学 worker、OpenAL 上下文），最后销毁**图像部分**（Vulkan/GLFW/窗口）。`EngineState` 必须比 `Engine` 活得久（在生成的 `main.cpp` 中先声明 `EngineState`）。

编辑器预览的 `Engine` 由 `EditorApp` 持有，仍使用同样的两部件结构，但属性来自编辑器自身（预览窗口嵌入主窗口，Scene 预览静音；运行游戏测试时才会启用音频）。只有生成程序或游戏测试才使用项目的音频配置。

### 5. 编辑器与校验影响

- **新建项目对话框**：新增 `Window default X`、`Window default Y`（可选，留空表示居中）、`Resizable` 和逻辑帧率；窗口默认标题、窗口默认宽度与窗口默认高度沿用现有字段；音频的全局管线使用 `engine.json` 中的 `audioPipeline` 默认值、`masterVolume=0.85`、`muted=false`。
- **“项目”面板与项目属性编辑**：显示并可编辑 `data.json.engine.graphics.window` 的全部字段、`engine.audio`（masterVolume、muted）与 `engine.logic.frameRate`；提交走 `SetProjectCommand`，保存时写 v2。
- **校验**：
  - `window.width/height > 0`，`x`/`y` 为 null 或整数，`title` 为字符串，`resizable` 为布尔；
  - `audioPipeline` 与音频节点图按音频设计校验；旧版 `data.json.engine.audio.pipeline` 路径字段不再使用；
  - `masterVolume ∈ [0,1]`，`muted` 为布尔；
  - `logic.frameRate` 为大于 0 的有限浮点数（double），可为小数，无上限；
  - v1 自动迁移，v2 拒绝顶层 `window` 和 `engine` 内的未知字段。
- **生成器**：读取并规范化 v2，生成 `Generated/EngineProperties.hpp`；`main.cpp` 用它构造 `Engine`；`--check` 比较该文件。
- **测试**（后续实现时）：`data.json` v1→v2 迁移、默认值、非法窗口/音频属性校验、生成头文件内容、`Engine` 按属性创建窗口和音频默认、`engine.properties()` 只读性、编辑器面板往返。

### 6. 待确认

1. `x`/`y` 为 `null` 时是否一律在主显示器居中，还是在多显示器环境下采用平台默认位置？
2. 编辑器内的游戏测试如何应用项目的 `engine.audio` 启动音量与静音默认？
3. `data.json` v1 写回 v2 的时机：仅在用户保存时升级，还是打开旧项目时立即迁移？（倾向：打开时在内存中规范化，首次保存写 v2。）

## 事项

- [x] 在 `data.json` v2 中实现项目标识与引擎属性（默认窗口属性、默认音频配置）。
- [x] 实现 `data.json` 版本升级、自动迁移与严格字段校验。
- [x] 让引擎持有只读的项目属性，并据此初始化窗口与音频。
- [x] 实现图像部分与音频部分的组成、接口、生命周期与线程边界。
- [x] 实现编辑器对项目属性的编辑、往返保存与校验。
- [x] 让生成程序按项目属性运行，不依赖运行期读取配置。
