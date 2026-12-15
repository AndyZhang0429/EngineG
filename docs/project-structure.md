# EngineG 项目结构设计（v4）

> 状态：v4 草案（2026-12-15）。取代 v3（[归档](archive/project-structure-v3.md)）。
> 配套：[编辑器设计](editor-design.md) · [生成代码规范](codegen-spec.md) · [脚本设计](script-design.md)
> 本版变化：**没有 scene 概念**；物体与引擎状态存 `Objects/`；`Generated/` 生成代码；`Assets/Scripts` 放脚本；编辑器自带 `engineg.dll` SDK；工程可导出/导入 zip。

## 1. 工程目录

编辑器打开的工程目录固定为：

```text
<Project>/
├─ Assets/
│  ├─ Images/                  # 图片资源（导入/管理）
│  ├─ Scripts/                 # behavior 脚本（.hpp/.cpp，类名=文件名）
│  ├─ Models/                  # 模型（.egm/.obj/.gltf/.fbx…）
│  ├─ Shaders/                 # 着色器配置 *.json 与 *.spv
│  └─ ...                      # 其它资产子目录
├─ Bin/                        # 可执行文件、engineg.dll、运行期 DLL（生成物）
├─ Generated/                  # 生成的 C++（生成物）
│  ├─ Classes/                 # 每个物体一个类
│  ├─ EngineState.hpp/.cpp     # 物体实例、层级、pipe 绑定
│  ├─ main.cpp
│  └─ .manifest.json
├─ Objects/                    # 真源：物体数据 + 引擎状态
│  ├─ engine.json
│  └─ <id>.json                # 每个物体一个文件
├─ data.json                   # 工程属性（name/target/window）
├─ CMakeLists.txt              # 构建入口（不导出，导入/打开时生成）
└─ .gitignore
```

必需项：`Assets/Images`、`Assets/Scripts`、`Bin`、`Generated`、`Objects`、`data.json`、`.gitignore`。
`Assets/Models`、`Assets/Shaders` 是引擎当前需要的资产目录；`CMakeLists.txt` 是编译入口。
**没有 `project.engineg`、没有 `scenes/`、没有 Scene 类。**

编辑器默认**不打开任何工程**；以上目录在新建、打开或导入工程后才存在。未打开工程时只有欢迎界面，工程操作/构建/预览均禁用。

职责划分：

- `data.json`：工程属性（名称、target、窗口）；
- `Objects/engine.json`：引擎状态（3D/2D 根 id、pipes）；
- `Objects/<id>.json`：物体数据（层级、props、behavior 路径、Transform）。

## 2. `Objects/`：物体与引擎状态（真源）

### 2.1 根目录 `data.json`（工程属性）

```json
{
  "format": "engineg.data",
  "version": 1,
  "name": "Demo",
  "target": "Demo",
  "window": { "width": 1600, "height": 900, "title": "Demo" }
}
```

| 字段 | 说明 |
| --- | --- |
| `format` / `version` | `engineg.data` / 1；更高版本拒绝打开 |
| `name` / `target` | 显示名 / CMake 目标名（`[A-Za-z_][A-Za-z0-9_]*`） |
| `window` | 生成工程窗口尺寸与标题 |

### 2.2 `Objects/engine.json`（引擎状态）

```json
{
  "format": "engineg.engine",
  "version": 1,
  "roots": { "world3D": 1, "ui2D": 2 },
  "pipes": [
    { "id": 1, "imageWidth": 1280, "imageHeight": 720 }
  ]
}
```

| 字段 | 说明 |
| --- | --- |
| `format` / `version` | `engineg.engine` / 1；更高版本拒绝打开 |
| `roots` | 3D 根物体 id、2D 根物体 id（各恰好一个） |
| `pipes` | `GraphicPipe` 的定义：id、imageWidth、imageHeight；**没有名字、不存绑定** |

**绑定方向：相机/Canvas 去关联 pipe。** `GraphicPipe` 只描述资源；相机物体用属性 `graphicPipeInput.pipe`、Canvas 物体用属性 `canvas.pipe` 指向 pipe id。每个相机/Canvas 最多一个 pipe；每个 pipe 的输入/输出各只有一个，因此每个 pipe 最多被一个相机和一个 Canvas 引用。

没有场景名、场景列表、场景切换；工程就是"一组物体 + 引擎状态"。

### 2.3 `Objects/<id>.json`

```json
{
  "id": 3,
  "name": "Table",
  "class": "Table",
  "world": "3d",
  "parent": 1,
  "children": [],
  "transform": {
    "translate": [0.0, 0.0, 0.0],
    "rotate": [0.0, 0.0, 0.0, 1.0],
    "scale": [1.0, 1.0, 1.0]
  },
  "props": {
    "mesh": { "source": "table_scene/table_scene.egm", "color": [1.0, 1.0, 1.0] },
    "shader": { "config": "mesh.json" }
  },
  "behavior": ["Assets/Scripts/Spin"]
}
```

```json
{
  "id": 4,
  "name": "MainCamera",
  "class": "MainCamera",
  "world": "3d",
  "parent": 1,
  "children": [],
  "transform": { "translate": [2.4, 2.1, 3.6], "rotate": [0.0, 0.0, 0.0, 1.0], "scale": [1.0, 1.0, 1.0] },
  "props": {
    "camera": { "fov": 1.0471975511965976, "near": 0.1, "far": 1000.0,
                "rayTracing": false, "rayTracingSupersampling": 1 },
    "graphicPipeInput": { "pipe": 1 }
  },
  "behavior": ["Assets/Scripts/CameraOrbit"]
}
```

```json
{
  "id": 12,
  "name": "GameCanvas",
  "class": "GameCanvas",
  "world": "2d",
  "parent": 2,
  "children": [],
  "transform2D": { "position": [0.05, 0.05, 0.0], "width": 0.5, "height": 0.5 },
  "props": {
    "canvas": { "pipe": 1 }
  },
  "behavior": []
}
```

- 文件名 = `<id>.json`；`id` 工程内唯一、不复用；根物体 `parent = 0`，由 `engine.json.roots` 引用；
- `children` 保存兄弟顺序；必须与各子物体 `parent` 一致；
- `world`：`3d` / `2d`，决定物体基类、可用 props 和 behavior 类型；
- **没有 `kind`**：物体能力由 `props` 集合决定，可同时拥有多个 props，例如 `mesh + shader + animator`、`camera + graphicPipeInput`；
- `props` 是对象：键为属性名，值为属性数据；属性名与生成基类对应：

| props 键 | 3D/2D | C++ 属性 | 字段 |
| --- | --- | --- | --- |
| `mesh` | 3D | `MeshProp` | `source`（相对 `Assets/Models/`）、`color` |
| `shader` | 3D | `ShaderProp` | `config`（相对 `Assets/Shaders/`） |
| `camera` | 3D | `CameraProp` | `fov/near/far/rayTracing/rayTracingSupersampling`（超采样为**正整数**：1=关闭，2=2×2） |
| `light` | 3D | `LightProp` | `type/color/intensity/range` |
| `graphicPipeInput` | 3D | `GraphicPipeInputProp` | `pipe`（pipe id） |
| `animator` | 3D | `AnimatorProp` | `clip/speed/loop/autoplay` |
| `rect` | 2D | `Rect2DProp` | `color` |
| `canvas` | 2D | `CanvasProp` | `pipe`（pipe id） |

- `transform`（3D）/`transform2D`（2D）是物体固有字段（对应 `TransformProp`/`Transform2DProp`），不放进 `props`；
- `behavior` 是**脚本路径数组**，按顺序调用；路径是工程相对的头文件词干（不带扩展名或 `.hpp` 均可，编辑器统一存不带扩展名），例如 `Assets/Scripts/CameraOrbit`；生成器要求对应的 `.hpp`/`.cpp` 存在，类名 = 文件名；
- 管道绑定：相机 props 里的 `graphicPipeInput.pipe`、Canvas props 里的 `canvas.pipe` 指向 `engine.json.pipes[].id`；pipe 没有名字，用 id 标识；
- `mesh.source` 相对 `Assets/Models/`，`shader.config` 相对 `Assets/Shaders/`；

### 2.4 写入规则

- 编辑器原子写：先写 `*.tmp`，再替换；删除物体同时删除其 `<id>.json`（子树先删）；
- `Objects/` 是用户工程数据，应纳入版本控制（不要放进 `.gitignore`）；
- 生成器只读 `Objects/`，不写它。

## 3. `Generated/`：生成代码

```text
Generated/
├─ Classes/
│  ├─ Root3D.hpp/.cpp
│  ├─ MainCamera.hpp/.cpp
│  ├─ Sun.hpp/.cpp
│  ├─ Table.hpp/.cpp
│  ├─ UiRoot.hpp/.cpp
│  ├─ GameCanvas.hpp/.cpp
│  └─ Panel.hpp/.cpp
├─ EngineState.hpp/.cpp      # 所有物体实例 + 层级装配 + GraphicPipe 绑定
├─ main.cpp                  # 逻辑线程/渲染线程启动
└─ .manifest.json
```

- **没有 `Scene`、`Scene3D_*`、`Scene2D_*`、`Scene_Main` 类**；原来的"场景装配"改为 `EngineState`；
- `EngineState` 持有所有物体（3D DFS 序 + 2D DFS 序）与 `GraphicPipe` 成员，暴露 `root3D()` / `root2D()`；
- 每个物体一个类（3D：`BasicObject` 派生；2D：`BasicObject2D` 派生；2D 根用 `Root2D`），类名 = 文件名；
- 3D 相机/2D Canvas 若 `props.graphicPipeInput.pipe` / `props.canvas.pipe` 非空，则生成 `GraphicPipeInputProp`/`CanvasProp` 并绑定到对应 pipe；2D Canvas 始终有 `CanvasProp`；
- `Generated/` 完全由生成器重建（`.manifest.json` 记录所有权）；不手改；
- 生成代码不依赖编辑器，只依赖 EngineG SDK 头文件 + `engineg.dll`。

## 4. `Assets/`

| 目录 | 内容 | 说明 |
| --- | --- | --- |
| `Images/` | 图片 | 仅编辑器管理的资源目录；**不设计引擎侧 Image 属性/API** |
| `Scripts/` | behavior `.hpp/.cpp`（可含子目录） | 3D 继承 `MonoBehavior`，2D 继承 `MonoBehavior2D`；类名=文件名；物体 `behavior` 存路径 |
| `Models/` | 模型 | `.egm` 与 **非 egm 格式**（glTF/GLB、FBX、OBJ、PMX/PMD…）；可含骨骼与动画 |
| `Shaders/` | 着色器配置与 spv | 新建工程时从编辑器 SDK 模板复制；可修改 |
| 其它 | 音频、数据… | 用户自定义 |

- 生成类按 behavior 路径 `#include "Assets/Scripts/<Name>.hpp"`，构建时工程根加入 include path，同时保留 `Assets/Scripts` include 根；
- 运行期资产根是 `<Project>/Assets`；模型路径相对 `Models/`，shader 配置相对 `Shaders/`；
- 场景预览使用 SDK 默认 shader；运行预览/生成工程使用 `Assets/Shaders`；修改 shader 源文件时由编辑器调用本机 `glslc` 生成 `.spv`（glslc 不随 SDK 打包）；
- **仓库根 `scripts/` 是 Python 工具**，`src/test/scripts/` 是编辑器前样例脚本，工程内脚本固定为 `Assets/Scripts/`，三者互不冲突。

### 4.1 资产根

引擎新增/使用资产根（`engineg` 提供设置接口，生成 main 在构造物体前设置）：

```cpp
engineg::setAssetRoot(projectRoot / "Assets");
EngineState state;
Engine engine(state.root3D(), state.root2D(), width, height, title);
```

- 模型、shader 配置、纹理查找从资产根开始，不再依赖进程 cwd；
- 没设置时保持旧行为（从 cwd 向上找 `assets/...`），兼容 `src/test`；
- 编辑器预览打开工程时同样切换资产根并重载纹理/网格资源；
- 编辑器**场景预览固定使用 SDK 默认 shader**（不加载工程 `Assets/Shaders` 的自定义修改）；**运行预览**与生成工程正常使用工程 `Assets/Shaders`；

### 4.2 模型导入、骨骼与动画

- 模型支持 `.egm` 和**非 egm** 导入：glTF/GLB、FBX、OBJ、PMX/PMD 等（具体覆盖范围由 engine 的 assimp 构建决定）；不需要转换成 `.egm`；
- 导入时编辑器把模型文件及其引用的纹理/依赖复制到 `Assets/Models/<asset>/`（保持相对路径），`Objects/<id>.json` 的 `mesh.source` 相对 `Assets/Models/`；
- 导入的模型可带**骨骼（skeleton）**、**蒙皮权重**与**动画片段**；动画片段先按"模型内嵌"设计（clip 名称来自模型）；
- 带 `mesh` prop 的物体可在 `props` 里加 `animator`：

```json
"props": {
  "mesh": { "source": "character/character.glb", "color": [1.0, 1.0, 1.0] },
  "shader": { "config": "mesh.json" },
  "animator": { "clip": "Walk", "speed": 1.0, "loop": true, "autoplay": true }
},
"behavior": ["Assets/Scripts/Spin"]
```

- 生成类在存在 `props.animator` 时增加 `AnimatorProp`；没有则只生成静态网格；
- 编辑器导入时读取模型的骨骼/动画列表，供 Inspector 选 clip；运行时由 engine 自己从模型加载，不依赖编辑器；
- 引擎侧设计（待实现）：
  - `Mesh` 扩展：骨骼、逆绑定矩阵、每顶点骨骼索引/权重、动画片段；
  - `AnimatorProp`：clip/speed/loop/autoplay/运行时间；`Engine::update` 在 behavior `onUpdate` 之后推进动画、计算骨骼矩阵；
  - 渲染：蒙皮管线变体 + 骨骼矩阵缓冲；默认 shader 提供蒙皮支持，自定义 shader 需声明支持；
  - 场景预览用 SDK 默认 shader（含蒙皮）显示动画；运行预览/生成工程使用工程 shader；
- `AnimatorProp` 是引擎属性，不是脚本；脚本可以 `dynamic_cast<AnimatorProp*>(owner())` 控制播放；
- 不在本设计范围：动画状态机/混合树、重定向、IK、变形目标（morph）、外部动画文件。

## 5. 编辑器发行版与 SDK（engineg.dll）

编辑器必须能独立编译工程，发行版自带编译好的引擎库与头文件；工程构建不依赖 EngineG 源码树。**SDK 只打包 `engineg.dll`，不打包导入库**（MinGW 可直接把 DLL 作为链接输入）：

```text
EngineGEditor/                      # 编辑器安装目录（示意）
├─ engineg_editor.exe
├─ engineg.dll                      # 编辑器自身运行
├─ libstdc++-6.dll / libgcc_s_seh-1.dll / libwinpthread-1.dll / vulkan-1.dll ...
├─ sdk/
│  ├─ include/engine/...            # 引擎公共头（含模板）
│  ├─ bin/engineg.dll + 运行期依赖  # 只打包 DLL，不打包导入库
│  ├─ share/EngineG/EngineGConfig.cmake
│  ├─ assets/                       # 默认模板资产（Shaders 等）
│  └─ templates/project/            # CMakeLists、.gitignore、Assets 骨架
└─ tools/                           # 暂不打包 CMake/gcc/glslc；使用系统安装/设置路径
```

SDK **不打包 CMake、MinGW(gcc)、glslc**；它们由本机安装并在编辑器设置中指定。发布阶段是否自动下载这些工具以后再定；当前版本不尝试下载。

### 5.1 引擎库改共享库

- `engineg` 由 STATIC 改为 SHARED；新增导出宏 `ENGINEG_API`（`__declspec(dllexport/dllimport)`），公共类/自由函数全部导出：`Engine`、`BasicObject`/`BasicObject2D`、`MonoBehavior`/`MonoBehavior2D`、属性类型、`Canvas`/`GraphicPipe`/`Root2D`、`setAssetRoot` 等；
- 生成类通过 DLL 继承引擎类并做 `dynamic_cast`/RTTI，因此**编译器和运行库必须与 engineg.dll 一致**；SDK 记录 `toolchain.json`（MinGW-w64 版本、C++17、运行库策略），编辑器校验/选择同一工具链；不一致时拒绝构建并提示；
- 运行库统一（动态 libstdc++/libgcc，DLL 随 SDK 分发，或全部静态且由同一工具链构建）；不允许引擎 DLL 与工程混用不同运行库；
- SDK 的 `EngineGConfig.cmake` 提供 `EngineG::engineg` 与辅助函数 `engineg_add_project(target)`；`EngineG::engineg` 是带 include 路径的接口目标，**直接把 `sdk/bin/engineg.dll` 作为 MinGW 链接输入**（不依赖导入库）；该 profile 固定为 MinGW，若未来支持 MSVC 再单独提供 `.lib` 导入库；
- 编辑器自身也用同一 `engineg.dll`；`src/test` 等仓库目标改为链接共享库。

### 5.2 SDK 的 CMake 包

```cmake
find_package(EngineG CONFIG REQUIRED)   # 编辑器传入 -DEngineG_DIR=<sdk>/share/EngineG
engineg_add_project(Demo)
```

`engineg_add_project(target)` 等价于：

```cmake
set(_sources)
file(GLOB_RECURSE _sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Generated/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Scripts/*.cpp")
add_executable(${target} ${_sources})
target_include_directories(${target} PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"              # behavior 路径 #include "Assets/Scripts/X.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Generated"
    "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Scripts")
target_link_libraries(${target} PRIVATE EngineG::engineg Threads::Threads)
target_compile_features(${target} PRIVATE cxx_std_17)
set_target_properties(${target} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/Bin")
engineg_copy_runtime(${target})   # 把 engineg.dll 及运行期依赖复制到 Bin/
```

工程根的 `CMakeLists.txt`（新建工程/导入工程时生成；可提交；不进入导出包）：

```cmake
cmake_minimum_required(VERSION 3.20)
project(Demo LANGUAGES CXX)
find_package(EngineG CONFIG REQUIRED)
engineg_add_project(Demo)
```

### 5.3 编译器与 CMake

- 编辑器发行版带 SDK（engineg.dll、头文件、CMake config、默认资产；不含导入库）；**CMake、MinGW(gcc)、glslc 不打包**，使用系统安装并在设置中指定路径（自动获取/打包留到发布阶段再定，当前不下载）；
- 构建命令由编辑器执行：`cmake -S <Project> -B <Project>/Bin/build -G "MinGW Makefiles" -DEngineG_DIR=<sdk>/share/EngineG` → `cmake --build <Project>/Bin/build`；
- 构建中间文件放 `Bin/build/`，最终 exe 与 DLL 在 `Bin/`；`Bin/` 整体忽略；
- 若编译器/CMake 缺失或与 SDK 工具链不一致，编辑器在 Build 前报错；**当前版本不自动下载**。

### 5.4 发布阶段：工具自动获取（以后实现）

发布版可在本机缺少 CMake、MinGW(gcc)、glslc 时自动获取；当前开发版不做。来源选择按地区回退：

```text
本地区镜像  →  fastgit.cc 类代理  →  GitHub 官方
```

- 每个工具维护一份版本清单（版本号、校验和/签名、支持的区域与候选 URL）；
- 按系统语言/地区选择首选镜像；镜像失败依次回退到代理、GitHub；
- 下载到编辑器工具缓存（如 `%APPDATA%/EngineG/tools/<component>/<version>/`），校验通过后启用；
- 版本必须与 SDK `engineg.dll` 的 toolchain 记录一致；获取失败给出可手动指定路径的回退；
- 不改变 §5.3 的开发期行为：不联网、不下载。

## 6. `.gitignore`

```gitignore
/Bin/
/Generated/
*.tmp
```

- `Assets/`、`Objects/`、`data.json`、`CMakeLists.txt`、`.gitignore` 入库；
- `Generated/` 可重建；`Bin/` 是机器相关产物；导出包只带 `Assets/`、`Objects/`、`data.json`（见 §7）。

## 7. 导出 / 导入压缩包

### 7.1 导出

- 菜单 `File → Export Project…`，生成 `<ProjectName>.engineg.zip`；
- 导出前只需保存 `Objects/`、`data.json`、`Assets/`（不导出生成物）；
- 压缩包内容（工程目录相对路径）：
  ```text
  Assets/**
  Objects/**
  data.json
  ```
- **不包含**：`Bin/`、`Generated/`、`CMakeLists.txt`、`.gitignore`、SDK；接收方需要编辑器重新生成代码和构建入口；
- 使用标准 ZIP（deflate，zlib 已是本地依赖，不需要下载第三方库）；
- 先写临时包，成功后原子替换目标文件；失败不留下半截包。

### 7.2 导入

1. 选择 zip → 解压到临时目录；
2. 校验：无绝对路径/`..`/符号链接；条目大小与数量上限；必须存在 `data.json`（`format=engineg.data`、`version <= 1`）、`Objects/engine.json`（`format=engineg.engine`、`version <= 1`）；
3. **导入 = 新建工程**：选择一个**新的空文件夹**作为目标；不覆盖、不合并已有工程；编辑器在该文件夹创建项目并迁移内容；
4. 原子移入目标目录；
5. 打开工程：加载 `data.json`、`Objects/`，校验物体/管道；重新生成 `Generated/`、`CMakeLists.txt`、`.gitignore`；
6. 用户可再点击 Build/Run；导入本身不执行任何脚本或可执行文件。

导出/导入不包含 SDK；接收方需要同版本编辑器或对应 SDK 才能编译。

## 8. 当前仓库与迁移

- 引擎库：`add_library(engineg SHARED ...)`；新增 `ENGINEG_API`；`CMakeLists.txt` 增加 install/export 与 SDK 打包；
- 引擎新增 `setAssetRoot`；编辑器接入时再加 `window()/renderContext()/setUiOverlay/root2D()/reloadSceneAssets()`；
- 新增 `src/codegen`（读 `Objects/`，写 `Generated/`）和 `src/editor`；
- `src/test` 继续作为编辑器前样例，脚本位置不变（`src/test/scripts`）；
- 仓库根 `scripts/` 继续放 Python 工具；
- 旧的 `build/projects.cmake`、顶层 `add_subdirectory(工程)` 方案取消：工程独立 `find_package(EngineG)` 构建。

## 9. 依赖与离线

- 构建引擎/编辑器仍需现有 LibraryLoader 缓存（Vulkan、GLFW、GLM、assimp、stb、zlib 等）；
- ZIP 导出/导入使用 zlib，不引入新依赖；
- 编辑器发行版打包需要带齐运行期 DLL（engineg.dll、标准运行库、Vulkan loader 等）；不下载；
- 发布阶段的 CMake/MinGW/glslc 自动获取见 §5.4（当前开发版不实现、不联网下载）；
- ImGui 源码手工放 `external/imgui/`，编辑器目标默认 OFF。

## 10. 待确认

已定：`Objects/` 是数据目录，每物体一个 `<id>.json`（`props` + `behavior` 路径，无 `kind`；管道无名字、由相机/Canvas 的 props 关联 pipe）；SDK 只打包 engineg.dll（不打包 CMake/gcc/glslc，发布阶段按地区镜像/代理/GitHub 自动获取）；默认 shaders 复制进工程；场景预览用默认 shader、运行预览正常；导出只含 `Assets/`、`Objects/`、`data.json`，扩展名 `.engineg.zip`；导入新建工程并选择新文件夹；每工程固定一个 3D 根、一个 2D 根；`Assets/Images` 仅编辑器管理，不设计引擎侧 Image 属性。

仍待确认：

1. 骨骼/动画的 v4 实现范围：内嵌动画 clip + AnimatorProp 先做；混合树/IK/变形目标等后续；
2. 非 egm 导入的格式覆盖清单与纹理依赖复制规则（是否保留原目录结构/是否统一进 Models）；
3. 发布阶段工具清单的版本与校验来源细节。
