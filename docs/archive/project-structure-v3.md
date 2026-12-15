# EngineG 项目结构设计（v3）

> 状态：v3 草案（2026-12-15）。取代 v2（[归档](archive/project-structure-v2.md)）。
> 配套：[编辑器设计](editor-design.md) · [生成代码规范](codegen-spec.md) · [脚本设计](script-design.md)
> 离线约束：不下载依赖；ImGui 手工放入 `external/imgui/`；构建复用 `3rdparty/` 缓存。

## 1. 当前仓库（2026-12-15）

```text
EngineG/
├─ CMakeLists.txt                 # 顶层：依赖、shaders、test、engineg
├─ library-loader.json            # 本机依赖配置（忽略）
├─ scripts/                       # Python 工具（generate_table_scene.py）
├─ assets/                        # 全局模型/着色器/纹理（.spv 为构建产物）
│  ├─ models/table_scene/         # .obj/.mtl/.pbr/.egm + textures
│  └─ shaders/src/                # mesh/flat/oit/rt/ui_rect 等
├─ src/
│  ├─ engine/
│  │  ├─ Engine.hpp/.cpp          # 6321 行；3D+2D 双根、behavior 生命周期、光追/光栅
│  │  └─ objects/
│  │     ├─ BasicObject.hpp/.cpp
│  │     ├─ BasicObject2D.hpp/.cpp
│  │     ├─ MonoBehavior.hpp
│  │     ├─ MonoBehavior2D.hpp
│  │     ├─ Canvas.hpp            # CanvasProp、Canvas2D、Root2D
│  │     ├─ GraphicPipe.hpp
│  │     ├─ Property.hpp          # registerProperty 宏
│  │     ├─ EgmModel.hpp/.cpp
│  │     ├─ ModelLoader.cpp
│  │     └─ properties/           # Transform/Transform2D/Mesh/Camera/Light/Shader/Rect2D/GraphicPipeInput
│  ├─ test/                       # 编辑器前的手写示例
│  │  ├─ main.cpp                 # 3D+2D+pipe、逻辑线程+渲染线程
│  │  ├─ objects/                 # TestRoot/TestCamera/TestLight/TestObject
│  │  └─ scripts/                 # 手写 behavior（CameraOrbit、ToggleRendererBehavior、LogicFpsBehavior、RenderTimeBehavior）
│  ├─ editor/                     # 空占位（Editor.cpp/Editor.hpp/main.cpp）
│  └─ (无 codegen/tests/tools)
├─ external/libraryloader/
├─ tools/                         # egm_pack.py 等
├─ docs/
├─ build/ bin/ 3rdparty/           # 忽略
└─ .gitmodules
```

现状要点：

- `engineg` 是唯一引擎库，源码清单直接写在顶层 CMake；
- `test` 的脚本目录 `src/test/scripts` 通过 `target_include_directories` 加入，源文件逐个列出；
- 没有任何 `projects/` 目录；编辑器阶段工程将在**外部独立文件夹**；
- `scripts/` 只放 Python；C++ behavior 脚本不放这里；
- ImGui 尚未引入，`src/editor/` 仍为空。

## 2. 目标目录

```text
EngineG/
├─ CMakeLists.txt                 # 引擎/test/可选编辑器/codegen/工程清单
├─ cmake/
│  └─ EngineGProject.cmake        # engineg_define_project()
├─ scripts/                       # Python 工具（保持）
├─ src/
│  ├─ engine/                     # 引擎（只加接缝，不拆大文件）
│  ├─ codegen/                    # 新增：engineg_codegen 静态库（无 UI/GPU 依赖）
│  ├─ tools/codegen/main.cpp      # 新增：engineg_codegen CLI
│  ├─ tests/                      # 新增：codegen/序列化/校验测试
│  ├─ editor/                     # 新增：engineg_editor（ImGui，默认不构建）
│  └─ test/                       # 编辑器前示例（保留；scripts/ 继续放 behavior）
├─ templates/
│  ├─ project/CMakeLists.txt      # 新工程模板
│  └─ script/behavior3d.hpp.in    # 3D/2D 脚本模板
│  └─ script/behavior2d.hpp.in
├─ external/imgui/                # 手工放入（不入库）
├─ docs/
├─ projects/                      # 可选：仓库内示例工程；不强制
├─ assets/                        # 全局资产（v3 继续使用）
└─ ...
```

约定：

- 工程在仓库外时，只通过编辑器写入的 `build/projects.cmake` 接入单构建树；
- `scripts/` 仓库根 = Python；`src/test/scripts/` = 编辑器前 3D/2D behavior；工程 `scriptDir` = 编辑器阶段 behavior；三者互不冲突。

## 3. 引擎新增文件（接缝）

| 文件 | 内容 |
| --- | --- |
| `src/engine/Engine.hpp/.cpp` | `window()`、`EngineRenderContext`+`renderContext()`、`setUiOverlay()`、`root2D()`、`reloadSceneAssets()` |
| 其余 | 不改对象模型；behavior、2D、pipe 已实现 |

- 不要求拆 `Engine.cpp`；编辑器前提只需要接缝；
- 3D/2D 通用预览原型放在编辑器目录，不进引擎库（避免引擎依赖编辑器语义）。

## 4. `src/codegen`（新增）

```text
src/codegen/
├─ ProjectModel.hpp/.cpp     # project.engineg（version 2）
├─ SceneModel.hpp/.cpp       # world3D / ui2D / pipes
├─ NameMangler.hpp/.cpp      # 3D/2D/脚本统一命名与唯一性
├─ ScriptLibrary.hpp/.cpp    # 扫 scriptDir，按 MonoBehavior/MonoBehavior2D 分类
├─ CodeGenerator.hpp/.cpp    # 类/场景/pipes/main 生成
├─ Validation.hpp/.cpp       # 场景/管道/脚本校验
└─ FileSystem.hpp/.cpp       # 原子写、manifest、--check
```

- 依赖标准库与 `nlohmann_json`（缓存已存在：`3rdparty/nlohmann_json-mingw`）；
- 不依赖 `engineg`、Vulkan、ImGui；
- 公共入口：`engineg::codegen::generate(GenerateOptions)`；
- CLI：`engineg_codegen --project <dir> [--check]`，可无 GPU/无 ImGui 运行。

## 5. `src/editor`（新增）

```text
src/editor/
├─ main.cpp                  # 参数解析 → EditorApp
├─ EditorApp.hpp/.cpp        # 单线程主循环、Engine 预览宿主
├─ ImGuiLayer.hpp/.cpp       # 上下文、Vulkan/GLFW 后端、字体、覆盖层
├─ ProjectSession.hpp/.cpp   # 打开/保存/生成/构建/运行状态
├─ panels/
│  ├─ HierarchyPanel、InspectorPanel、PipesPanel、ScriptsPanel
│  ├─ ProjectPanel、ConsolePanel、CodePanel、WelcomePanel、StatsPanel
├─ preview/
│  ├─ PreviewWorld.hpp/.cpp  # 稳定双根 + 通用原型 + 编辑器相机 + 预览 pipes
│  └─ EditorCamera.hpp/.cpp
├─ commands/CommandStack、Commands
├─ build/Builder.hpp/.cpp、Process.hpp/.cpp
└─ resources/fonts/          # 可选手工字体
```

- 依赖：`engineg`、`engineg_codegen`、`engineg_imgui`（本地 ImGui 目标）、GLFW/Vulkan；
- 编辑器不直接调用 `vkCmd*`（ImGui 后端源码除外）；
- 预览通用原型定义在 `preview/PreviewWorld`，不放进 `engineg`。

## 6. 编辑器前阶段：`src/test`

保留现有布局并作为生成代码的对照实现：

```text
src/test/
├─ main.cpp            # 逻辑线程 + 渲染线程；3D+2D+pipe 示例
├─ objects/            # 手写类（TestCamera 带 GraphicPipeInputProp+CameraOrbit）
└─ scripts/            # CameraOrbit、ToggleRendererBehavior、LogicFpsBehavior、RenderTimeBehavior（继承 MonoBehavior）
```

CMake 现有关键点：

```cmake
add_executable(test
    src/test/main.cpp
    src/test/scripts/CameraOrbit.cpp
    src/test/scripts/ToggleRendererBehavior.cpp
    src/test/scripts/LogicFpsBehavior.cpp
    src/test/scripts/RenderTimeBehavior.cpp)
target_include_directories(test PRIVATE "${PROJECT_SOURCE_DIR}/src/test/scripts")
target_link_libraries(test PRIVATE engineg glm::glm Threads::Threads)
```

编辑器阶段的生成工程沿用同样约定：**脚本目录加入 include path，脚本 `.cpp` 加入目标**。

## 7. 外部工程布局

```text
D:/Games/Demo/                # 可在仓库外
├─ project.engineg
├─ scenes/main.scene.json      # world3D + ui2D + pipes
├─ scripts/                    # 或外部共享目录
│  ├─ CameraOrbit.hpp/.cpp
│  └─ UiHover.hpp/.cpp
├─ generated/
│  ├─ objects3d/<Class>.hpp/.cpp
│  ├─ objects2d/<Class>.hpp/.cpp
│  ├─ Scene3D_<Name>.hpp/.cpp
│  ├─ Scene2D_<Name>.hpp/.cpp
│  ├─ Scene_Main.hpp/.cpp
│  ├─ main.cpp
│  └─ .manifest.json
├─ CMakeLists.txt              # 新建时生成一次
└─ settings/layout.ini
```

- `project.engineg` / 场景格式见[编辑器设计 §4](editor-design.md#4-工程模型真源)；
- `generated/` 不入库；脚本由用户维护，编辑器不覆盖；
- 工程不复制引擎资产；v3 使用 EngineG 全局 `assets/`。

## 8. 构建系统

### 8.1 目标图

```text
vulkan glfw glm assimp stb zlib nlohmann_json   (LibraryLoader 缓存)
                    engineg (STATIC)
                 /     |          \
   engineg_codegen  engineg_editor(可选)  <Project> (EXE)
        |                |
  engineg_codegen_cli  ...
        |
   engineg_tests
```

### 8.2 新增依赖与目标（顶层 CMake 片段）

```cmake
load_package(nlohmann_json 3.12 NONE)

add_library(engineg_codegen STATIC
    src/codegen/ProjectModel.cpp
    src/codegen/SceneModel.cpp
    src/codegen/NameMangler.cpp
    src/codegen/ScriptLibrary.cpp
    src/codegen/CodeGenerator.cpp
    src/codegen/Validation.cpp
    src/codegen/FileSystem.cpp)
target_include_directories(engineg_codegen PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(engineg_codegen PRIVATE nlohmann_json::nlohmann_json)
target_compile_features(engineg_codegen PUBLIC cxx_std_17)

add_executable(engineg_codegen_cli src/tools/codegen/main.cpp)
set_target_properties(engineg_codegen_cli PROPERTIES OUTPUT_NAME engineg_codegen)
target_link_libraries(engineg_codegen_cli PRIVATE engineg_codegen)
```

### 8.3 工程注册（外部目录）

编辑器维护 `<engineRoot>/build/projects.cmake`：

```cmake
add_subdirectory("D:/Games/Demo" "${CMAKE_BINARY_DIR}/projects/Demo")
```

顶层在 `engineg` 目标之后：

```cmake
find_package(Threads REQUIRED)
include("${CMAKE_BINARY_DIR}/projects.cmake" OPTIONAL)
```

- 该文件是机器本地产物（`build/` 忽略），不提交；
- 新增/移除/改路径工程后由编辑器重写并触发 configure；
- 工程 `CMakeLists.txt` 可移植，`projects.cmake` 里的绝对路径只在本机生效。

### 8.4 `cmake/EngineGProject.cmake`

```cmake
function(engineg_define_project target)
    if(ARGC GREATER 1)
        set(_script_dir "${ARGV1}")
    else()
        set(_script_dir "${CMAKE_CURRENT_SOURCE_DIR}/scripts")
    endif()

    file(GLOB_RECURSE _sources CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/generated/*.cpp"
        "${_script_dir}/*.cpp")

    if(NOT _sources)
        message(STATUS "engineg_define_project(${target}): no sources yet; skipped")
        return()
    endif()

    add_executable(${target} ${_sources})
    target_include_directories(${target} PRIVATE
        "${_script_dir}"
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/generated")
    target_link_libraries(${target} PRIVATE engineg Threads::Threads)
    target_compile_features(${target} PRIVATE cxx_std_17)

    if(TARGET shaders)
        add_dependencies(${target} shaders)
    endif()

    copy_package_dlls(${target})
    apply_warnings(${target})
endfunction()
```

工程 `CMakeLists.txt`：

```cmake
set(DEMO_SCRIPT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/scripts")
# 共享脚本示例：set(DEMO_SCRIPT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../SharedScripts")
engineg_define_project(Demo "${DEMO_SCRIPT_DIR}")
```

- 生成代码的 include 根顺序：`scriptDir`（`#include "Spin.hpp"`）、`generated`（`#include "objects3d/..."`）；
- 输出可执行文件沿用顶层 `CMAKE_RUNTIME_OUTPUT_DIRECTORY`（EngineG `bin/`）；
- 生成 main 使用 `std::thread`，因此链接 `Threads::Threads`。

### 8.5 编辑器目标（ImGui 离线）

```cmake
option(ENGINEG_BUILD_EDITOR "Build the ImGui editor" OFF)
set(ENGINEG_IMGUI_DIR "${PROJECT_SOURCE_DIR}/external/imgui" CACHE PATH "")

if(ENGINEG_BUILD_EDITOR)
    if(NOT EXISTS "${ENGINEG_IMGUI_DIR}/imgui.cpp")
        message(FATAL_ERROR "Place Dear ImGui sources in ${ENGINEG_IMGUI_DIR} (offline; no download).")
    endif()

    add_library(engineg_imgui STATIC
        "${ENGINEG_IMGUI_DIR}/imgui.cpp"
        "${ENGINEG_IMGUI_DIR}/imgui_draw.cpp"
        "${ENGINEG_IMGUI_DIR}/imgui_tables.cpp"
        "${ENGINEG_IMGUI_DIR}/imgui_widgets.cpp"
        "${ENGINEG_IMGUI_DIR}/backends/imgui_impl_glfw.cpp"
        "${ENGINEG_IMGUI_DIR}/backends/imgui_impl_vulkan.cpp")
    target_include_directories(engineg_imgui PUBLIC
        "${ENGINEG_IMGUI_DIR}" "${ENGINEG_IMGUI_DIR}/backends")
    target_link_libraries(engineg_imgui PUBLIC glfw::glfw vulkan::vulkan)

    add_executable(engineg_editor
        src/editor/main.cpp
        src/editor/EditorApp.cpp
        src/editor/ImGuiLayer.cpp
        src/editor/ProjectSession.cpp
        src/editor/preview/PreviewWorld.cpp
        src/editor/preview/EditorCamera.cpp
        src/editor/commands/CommandStack.cpp
        src/editor/commands/Commands.cpp
        src/editor/build/Builder.cpp
        src/editor/build/Process.cpp
        # ...panels
    )
    target_include_directories(engineg_editor PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_link_libraries(engineg_editor PRIVATE engineg engineg_codegen engineg_imgui Threads::Threads)
    target_compile_definitions(engineg_editor PRIVATE ENGINE_EDITOR=1)
    copy_package_dlls(engineg_editor)
    apply_warnings(engineg_editor)
endif()
```

- 不调用 `load_package(imgui)`（会尝试下载）；
- ImGui 核心/后端不引入 docking 选项时依赖源码本身；版本记录在 `external/imgui/imgui.h` 的 `IMGUI_VERSION`；
- 字体不下载：优先 `src/editor/resources/fonts/`，否则回退系统 `msyh.ttc`。

### 8.6 输出目录

当前 `bin/` 同时放可执行文件与 `libengineg.a`。建议后续把静态库移到 `build/lib`，但不阻塞编辑器；本设计不强制。

## 9. 依赖清单（离线）

| 依赖 | 版本 | 来源 | 使用者 |
| --- | --- | --- | --- |
| Vulkan SDK | 1.4.350 | 本地 | engineg/editor |
| GLFW | 3.4 | `3rdparty/glfw-mingw` | engineg/editor |
| GLM | 1.0 | `3rdparty/glm-mingw` | engineg |
| assimp | 5.4.3 | `3rdparty/assimp-mingw` | engineg |
| stb | 2.34 | `3rdparty/stb-mingw` | engineg（纹理） |
| zlib | — | `3rdparty/zlib-mingw` | engineg（.egm 解压，新增） |
| nlohmann_json | 3.12.0 | `3rdparty/nlohmann_json-mingw` | codegen |
| Dear ImGui | 手工 | `external/imgui/` | editor（默认 OFF） |
| ICU/cgltf/ufbx | — | 已加载但源码未直接引用 | 可清理（不阻塞） |
| doctest/spdlog | — | 未缓存 | 不使用，避免下载 |

## 10. 脚本目录约定

| 阶段 | 位置 | 说明 |
| --- | --- | --- |
| 编辑器前（当前） | `src/test/scripts/` | 手写 3D/2D behavior；`test` 目标加入 include/sources |
| 编辑器阶段 | `<Project>/scripts/`（默认） | `project.engineg.scriptDir` 可指向工程外共享目录 |
| Python 工具 | 仓库根 `scripts/` | 不参与 C++ include；与 behavior 无关 |

- 3D 脚本继承 `MonoBehavior`，2D 脚本继承 `MonoBehavior2D`；生成器按基类分类；
- 类名 = 文件名词干；规则详见[脚本设计](script-design.md)。

## 11. 阶段计划与验收

| 步骤 | 动作 | 验收 |
| --- | --- | --- |
| S0 | 归档 v2 文档、tag | 可回退 |
| S1 | 引擎接缝：window/renderContext/UiOverlay/root2D/reloadSceneAssets | 现有 `test` 行为/画面不变 |
| S2 | codegen v3 + CLI + 模板 + 示例外部工程 | 生成工程编译、运行，3D+2D+Canvas 正确 |
| S3 | 手工放 ImGui + 编辑器空壳 | 编辑器窗口、字体、停靠、预览根 |
| S4 | 预览 Scene/Game + 通用原型 + reload | 打开示例工程可切换两种预览 |
| S5 | 面板/编辑/管道/脚本/撤销/保存 | 从空工程搭建双根场景并重开 |
| S6 | 外部工程构建/运行/停止 + 控制台 | 编辑器内一键构建并运行 |
| S7 | 校验清单、代码预览、后续 2D 手柄/Gizmo | 验收见编辑器设计 |

S1/S2 不依赖 ImGui，可先落地。

## 12. 测试与 CI

- 无 UI、无 GPU：codegen 命名/校验/JSON round-trip/`--check` golden；
- 有 GPU 本地冒烟：`test`（3D+2D+pipe+脚本）、生成工程（双线程 main）；
- 编辑器冒烟：打开工程 → 切 Scene/Game → 改属性 → 保存 → Generate/Build/Run；
- CI：仅构建引擎、codegen、测试和生成工程；编辑器目标保持 OFF（不提供 ImGui 源码）；
- 缓存 `3rdparty/` 与 `build/`。

## 13. 待确认

1. **工程默认位置**：v3 支持仓库外；是否同时在仓库内保留 `projects/demo` 作为回归样例？
2. **生成 main 的线程模型**：默认双线程（对齐 `src/test`）；是否需要单线程工程选项？
3. **工程内资产**：v3 继续全局 `assets/`，是否近期需要工程私有 `assets/` 与资产根接缝？
4. **`engineg` 源码拆分**：接缝后是否维持单文件，还是等编辑器稳定后再拆？
5. **ImGui 版本来源**：手工放置的版本是否固定（把 `IMGUI_VERSION` 记录进 docs）？
