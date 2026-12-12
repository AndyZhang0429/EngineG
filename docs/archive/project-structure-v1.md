# EngineG 项目结构设计

> 状态：设计草案 v1（2026-12）
> 配套文档：[编辑器设计](editor-design.md)
> 适用范围：仓库目录、CMake 目标、依赖策略、磁盘工程格式、迁移步骤

## 1. 设计原则

1. **单仓多目标，边界即目录**：引擎、编辑器、player、示例、测试各自独立目标；`engine` 不引用 `editor`。
2. **源码与产物分离**：源码只在 `src/`、`external/`、`cmake/`；构建产物进 `build/`，可执行文件与运行期资源进 `bin/`，依赖缓存进 `3rdparty/`。
3. **依赖声明式**：能用 LibraryLoader 的一律 `load_package()`（含 ImGui；其 recipe 已支持预编译 + docking）；必须改源码或 loader 没有的（ImGuizmo）用子模块 + 项目内目标。
4. **公共头文件按模块路径组织**：`src` 是 include 根，引用写作 `<engine/scene/Scene.hpp>`、`<editor/EditorApp.hpp>`，杜绝相对路径 `../..` 满天飞。
5. **构建规则集中**：着色器、资源拷贝、安装布局写成 `cmake/` 下的函数，目标里只写一行调用。
6. **每个迁移步骤都可编译、可运行**：不做"大爆炸式"重构（见 §8）。

## 2. 顶层目录

```text
EngineG/
├─ CMakeLists.txt                 # 顶层：工具链、依赖、子目录
├─ CMakePresets.json              # Debug/Release、MinGW/VS 预设
├─ .gitmodules                    # LibraryLoader + ImGuizmo
├─ .gitignore
├─ .clang-format
├─ cmake/
│  ├─ Shaders.cmake               # glslc 构建规则
│  └─ ProjectLayout.cmake         # 资源拷贝 / install_layout 辅助
├─ external/
│  ├─ LibraryLoader/              # 现有子模块（依赖解析，含 imgui recipe）
│  ├─ ImGuizmo/                   # 子模块：变换 Gizmo
│  └─ CMakeLists.txt              # imgui 后端目标 + ImGuizmo 目标
├─ src/
│  ├─ CMakeLists.txt              # add_subdirectory 聚合
│  ├─ engine/                     # engineg（静态库）
│  ├─ editor/                     # engineg_editor（可执行）
│  ├─ runtime/                    # engineg_player（可执行，可选）
│  ├─ samples/                    # sample_*（可执行）
│  └─ tests/                      # engineg_tests（CTest）
├─ assets/                        # 新建项目时复制的模板资产（少量内置图元/字体）
├─ projects/
│  └─ demo/                       # 仓库自带的示例工程
├─ docs/
│  ├─ editor-design.md
│  └─ project-structure.md
├─ build/                         # 生成物（忽略）
├─ bin/                           # 运行目录（忽略）
└─ 3rdparty/                      # LibraryLoader 缓存（忽略）
```

**不要**再引入 `src/main.cpp` 这类根级入口；每个可执行目标在自己的目录里。

## 3. `src/` 结构

### 3.1 引擎 `src/engine`

```text
engine/
├─ CMakeLists.txt
├─ core/
│  ├─ Types.hpp                  # ObjectId/AssetId/glm 别名
│  ├─ Reflect.hpp                # FieldInfo + Reflector 接口
│  ├─ Log.hpp / Log.cpp          # spdlog 封装（头文件不暴露 spdlog）
│  ├─ Json.hpp                   # nlohmann/json 统一包含与别名
│  └─ Paths.hpp / Paths.cpp      # ResourceLocator、路径规范化
├─ scene/
│  ├─ Transform.hpp / Transform.cpp
│  ├─ Property.hpp               # Property 基类 + PropertyKind
│  ├─ MeshProperty.hpp/.cpp
│  ├─ CameraProperty.hpp/.cpp
│  ├─ Object.hpp / Object.cpp
│  ├─ Scene.hpp / Scene.cpp
│  └─ SceneSerializer.hpp/.cpp
├─ gfx/
│  ├─ VulkanContext.hpp/.cpp
│  ├─ Swapchain.hpp/.cpp
│  ├─ RenderTarget.hpp/.cpp
│  ├─ Pipeline.hpp/.cpp
│  ├─ ShaderLibrary.hpp/.cpp
│  ├─ MeshCache.hpp/.cpp
│  └─ DeferredDeleter.hpp/.cpp
├─ render/
│  ├─ Camera.hpp / Camera.cpp
│  ├─ RenderSettings.hpp
│  └─ SceneRenderer.hpp/.cpp
├─ Engine.hpp / Engine.cpp       # 示例门面（无 ImGui）
└─ shaders/
   ├─ mesh.vert / mesh.frag
   ├─ grid.vert / grid.frag
   ├─ picking.vert / picking.frag
   └─ fullscreen.vert / fullscreen.frag
```

约定：

- `scene` 不包含任何 Vulkan/GLFW/ImGui 头文件；
- `gfx` 不包含 `scene` 头文件（通过顶点/索引/矩阵的基础类型交互）；
- `Engine` 只做"窗口 + 上下文 + 交换链 + 全窗口 RT + 合成"的门面，示例程序不直接接触 `gfx`。

### 3.2 编辑器 `src/editor`

```text
editor/
├─ CMakeLists.txt
├─ main.cpp                      # 仅解析参数并调用 EditorApp::run
├─ EditorApp.hpp/.cpp            # 生命周期、主循环、服务装配
├─ core/
│  ├─ EditorContext.hpp          # 面板共享的服务集合
│  ├─ Selection.hpp/.cpp
│  ├─ CommandStack.hpp/.cpp
│  ├─ Commands.hpp/.cpp          # Set/Transform/Create/Destroy/Reparent/Rename
│  └─ Console.hpp/.cpp           # 日志环形缓冲
├─ project/
│  ├─ Project.hpp/.cpp
│  ├─ SceneDocument.hpp/.cpp
│  ├─ AssetDatabase.hpp/.cpp
│  └─ Settings.hpp/.cpp
├─ ui/
│  ├─ ImGuiLayer.hpp/.cpp        # 上下文、后端、NewFrame/Render
│  ├─ DockLayout.hpp/.cpp        # 默认布局与"恢复默认"
│  ├─ Theme.hpp/.cpp
│  ├─ Fonts.hpp/.cpp             # CJK + 图标合并
│  └─ Widgets.hpp/.cpp           # 搜索框、资产拾取器等通用控件
├─ panels/
│  ├─ Panel.hpp                  # 接口
│  ├─ MenuBarPanel.hpp/.cpp
│  ├─ HierarchyPanel.hpp/.cpp
│  ├─ InspectorPanel.hpp/.cpp
│  ├─ AssetsPanel.hpp/.cpp
│  ├─ ConsolePanel.hpp/.cpp
│  ├─ StatsPanel.hpp/.cpp
│  ├─ WelcomePanel.hpp/.cpp
│  └─ ViewportPanel.hpp/.cpp     # 唯一同时依赖 gfx/render 的面板
├─ viewport/
│  ├─ SceneViewport.hpp          # 渲染器看到的视口接口（尺寸/相机/RT）
│  ├─ EditorRenderer.hpp/.cpp    # 帧编排：交换链、各视口 pass、ImGui 合成、present
│  ├─ EditorCamera.hpp/.cpp
│  ├─ ViewportTexture.hpp/.cpp   # RT ↔ ImGui 纹理注册与延迟销毁
│  ├─ GizmoController.hpp/.cpp
│  └─ Picking.hpp/.cpp
└─ resources/
   ├─ fonts/                     # NotoSansSC、Inter、图标字体
   └─ icons/                     # 可选：SVG 源文件（不参与运行时）
```

`ViewportPanel` 之外的面板只依赖 `EditorContext`，不得直接持有 `VulkanContext`/`RenderTarget`。

### 3.3 其它目标

```text
runtime/
├─ CMakeLists.txt
└─ main.cpp                      # 加载 project.engineg/场景 → Engine 主循环

samples/
├─ CMakeLists.txt
├─ hello_cube/main.cpp           # 现 src/test 的迁移目标
└─ materials/main.cpp            # 后续材质示例

tests/
├─ CMakeLists.txt
├─ test_scene.cpp                # 创建/删除/重父级/子树
├─ test_reflect.cpp              # 反射写读对称性
├─ test_serialize.cpp            # 场景 round-trip、坏数据修复
└─ test_commands.cpp             # 撤销/重做（无窗口上下文）
```

## 4. 构建系统

### 4.1 目标依赖图

```text
 vulkan  glfw  glm  nlohmann_json  spdlog        doctest
    \     |    /          |          /              |
     \    |   /           |         /               |
      +---+--+------------+--------+                |
              engineg (STATIC)                       |
        +---------+---------+--------+---------------+
        |         |         |        |
 engineg_editor  engineg_player  sample_hello_cube  engineg_tests
 (+imgui +ImGuizmo)
```

- `engineg` 是唯一的引擎库；所有可执行目标只链接它（编辑器另加 UI 目标）；
- `doctest` 只被 `engineg_tests` 使用；
- `imgui::imgui`、`imgui_backends`、`ImGuizmo` 只被 `engineg_editor` 使用（未来 player 若要叠加 UI 再复用）。

### 4.2 顶层 `CMakeLists.txt`

```cmake
cmake_minimum_required(VERSION 3.24)
project(EngineG VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# 产物目录：可执行文件与运行期资源集中在 bin/
if(CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/bin/$<CONFIG>")
else()
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/bin")
endif()
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

include("${CMAKE_CURRENT_SOURCE_DIR}/external/LibraryLoader/cmake/LibraryLoader.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/Shaders.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/ProjectLayout.cmake")

# 图形与运行时
load_package(vulkan NONE NONE)
load_package(glfw 3.4 NONE)
load_package(glm 1.0 NONE)

# 编辑器 UI：docking 分支，由 loader 预编译为 libimgui.a
set(IMGUI_DOCKING ON CACHE BOOL "Build Dear ImGui from the docking branch")
load_package(imgui NONE NONE)

# 数据与基础设施
load_package(nlohmann_json 3.12 NONE)
load_package(spdlog 1.17 NONE)
# 测试
load_package(doctest 2.4 NONE)

enable_testing()

add_subdirectory(external)
add_subdirectory(src)
```

要点：

- **删除** `set(CMAKE_BINARY_DIR ...)`。覆盖 CMake 内部变量会破坏生成器路径推导（当前 `build/` 与 `bin/` 混用就是它的副作用）。
- 不再使用全局 `include_directories()`；由 `engineg` 以 `PUBLIC` 方式导出 `src`。
- `CMAKE_RUNTIME_OUTPUT_DIRECTORY` 在 `add_executable` 之前设置，所有目标统一落到 `bin/`。

### 4.3 引擎目标

```cmake
# src/engine/CMakeLists.txt
add_library(engineg STATIC
    core/Log.cpp
    core/Paths.cpp
    scene/Transform.cpp
    scene/Property.cpp
    scene/MeshProperty.cpp
    scene/CameraProperty.cpp
    scene/Object.cpp
    scene/Scene.cpp
    scene/SceneSerializer.cpp
    gfx/VulkanContext.cpp
    gfx/Swapchain.cpp
    gfx/RenderTarget.cpp
    gfx/Pipeline.cpp
    gfx/ShaderLibrary.cpp
    gfx/MeshCache.cpp
    gfx/DeferredDeleter.cpp
    render/Camera.cpp
    render/SceneRenderer.cpp
    Engine.cpp
)

add_library(EngineG::engineg ALIAS engineg)

target_include_directories(engineg PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_compile_features(engineg PUBLIC cxx_std_20)

link_packages(engineg PUBLIC vulkan glfw glm)
link_packages(engineg PRIVATE nlohmann_json spdlog)   # 公共头文件不暴露 json/spdlog 类型

apply_warnings(engineg)
engineg_add_shaders(engineg
    mesh.vert mesh.frag
    grid.vert grid.frag
    picking.vert picking.frag
    fullscreen.vert fullscreen.frag)
```

> `SceneSerializer.hpp` 只暴露路径与 `Scene&`，json 类型留在 `.cpp` 里，因此 `nlohmann_json` 可以是 `PRIVATE`。若以后需要让调用方直接传 json，再改为 `PUBLIC`。

### 4.4 编辑器目标与 ImGui 集成

```cmake
# src/editor/CMakeLists.txt
set(EDITOR_SOURCES
    main.cpp
    EditorApp.cpp
    core/Selection.cpp
    core/CommandStack.cpp
    core/Commands.cpp
    core/Console.cpp
    project/Project.cpp
    project/SceneDocument.cpp
    project/AssetDatabase.cpp
    project/Settings.cpp
    ui/ImGuiLayer.cpp
    ui/DockLayout.cpp
    ui/Theme.cpp
    ui/Fonts.cpp
    ui/Widgets.cpp
    panels/MenuBarPanel.cpp
    panels/HierarchyPanel.cpp
    panels/InspectorPanel.cpp
    panels/AssetsPanel.cpp
    panels/ConsolePanel.cpp
    panels/StatsPanel.cpp
    panels/WelcomePanel.cpp
    panels/ViewportPanel.cpp
    viewport/EditorRenderer.cpp
    viewport/EditorCamera.cpp
    viewport/ViewportTexture.cpp
    viewport/GizmoController.cpp
    viewport/Picking.cpp
)

# Debug 下保留控制台，便于看日志
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    add_executable(engineg_editor ${EDITOR_SOURCES})
else()
    add_executable(engineg_editor WIN32 ${EDITOR_SOURCES})
endif()

target_link_libraries(engineg_editor PRIVATE
    EngineG::engineg
    imgui::imgui
    imgui_backends
    ImGuizmo
)

target_compile_definitions(engineg_editor PRIVATE
    ENGINE_EDITOR=1
    ENGINE_DEV_RESOURCE_DIR="${PROJECT_SOURCE_DIR}/src/editor/resources")

apply_warnings(engineg_editor)
engineg_stage_resources(engineg_editor)     # 着色器等构建期资源 → exe/resources
engineg_copy_editor_resources(engineg_editor)  # 字体/图标 → exe/resources
copy_package_dlls(engineg_editor)
install_layout(engineg_editor)
```

`external/CMakeLists.txt`：

```cmake
# ImGui 核心库由 LibraryLoader 预编译（imgui::imgui）。这里只编译编辑器用到的两个
# 后端，并为 ImGuizmo 建立本地目标。

get_property(ENGINEG_IMGUI_BACKENDS GLOBAL PROPERTY LOADER_PACKAGE_SOURCE_DIR_imgui)
if(NOT ENGINEG_IMGUI_BACKENDS)
    message(FATAL_ERROR
        "imgui backends not found; delete 3rdparty/imgui-<toolchain> and reconfigure")
endif()

add_library(imgui_backends STATIC
    "${ENGINEG_IMGUI_BACKENDS}/imgui_impl_glfw.cpp"
    "${ENGINEG_IMGUI_BACKENDS}/imgui_impl_vulkan.cpp")
target_include_directories(imgui_backends PUBLIC "${ENGINEG_IMGUI_BACKENDS}")
target_compile_definitions(imgui_backends PUBLIC IMGUI_DEFINE_MATH_OPERATORS)
target_link_libraries(imgui_backends PUBLIC imgui::imgui glfw::glfw Vulkan::Vulkan)

add_library(ImGuizmo STATIC ImGuizmo/ImGuizmo.cpp)
target_compile_definitions(ImGuizmo PUBLIC IMGUI_DEFINE_MATH_OPERATORS)
target_link_libraries(ImGuizmo PUBLIC imgui::imgui)
```

说明：

- `LOADER_PACKAGE_SOURCE_DIR_imgui` 是 loader 的 `pkg_imgui_declare()` 设置的全局属性，指向 `<包缓存>/imgui/backends`；取不到通常说明包缓存还是旧版（headers-only 时期）——删除 `3rdparty/imgui-<toolchain>` 后重新 configure；
- 不编译 `imgui_demo.cpp`（发布不需要），需要时在 Debug 单独加；
- `IMGUI_DEFINE_MATH_OPERATORS` 以 `PUBLIC` 定义，保证 ImGuizmo 与编辑器代码看到一致的 `ImVec2` 运算符；
- `CMAKE_BUILD_TYPE` 只对单配置生成器有效；VS 多配置下该分支为空，改用选项 `ENGINEG_EDITOR_CONSOLE`（默认 `ON` 保留控制台，`OFF` 时加 `WIN32`）。

### 4.5 着色器构建

```cmake
# cmake/Shaders.cmake
function(engineg_add_shaders target)
    find_program(ENGINEG_GLSLC NAMES glslc
        HINTS ENV VULKAN_SDK PATH_SUFFIXES Bin)
    if(NOT ENGINEG_GLSLC)
        message(FATAL_ERROR "glslc not found. Install the Vulkan SDK or set VULKAN_SDK.")
    endif()

    set(_src "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    set(_out "${CMAKE_BINARY_DIR}/resources/shaders")
    file(MAKE_DIRECTORY "${_out}")

    foreach(_shader IN LISTS ARGN)
        add_custom_command(
            OUTPUT  "${_out}/${_shader}.spv"
            COMMAND "${ENGINEG_GLSLC}" --target-env=vulkan1.3 -O
                    "${_src}/${_shader}" -o "${_out}/${_shader}.spv"
            DEPENDS "${_src}/${_shader}"
            COMMENT "glslc ${_shader}")
        list(APPEND _outputs "${_out}/${_shader}.spv")
    endforeach()

    add_custom_target(${target}_shaders DEPENDS ${_outputs})
    add_dependencies(${target} ${target}_shaders)
endfunction()
```

- 运行期路径：`<exe 目录>/resources/shaders/<name>.spv`；
- 与当前"提交 `_spv.hpp`"相比：源码干净、可热重载、支持 Debug 下 `-g` 生成调试信息（RenderDoc 可看源码）；
- 若坚持零外部文件，可加一个可选的"嵌入模式"用 `xxd`/CMake 脚本生成头文件，v1 不做。

### 4.6 资源与安装

```cmake
# cmake/ProjectLayout.cmake

# 构建期资源（shaders 等）→ 可执行文件同级的 resources/
function(engineg_stage_resources target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
                "${CMAKE_BINARY_DIR}/resources"
                "$<TARGET_FILE_DIR:${target}>/resources"
        COMMENT "stage runtime resources")
endfunction()

# 编辑器自带资源（字体、图标）→ 同一个 resources/ 目录（合并）
function(engineg_copy_editor_resources target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
                "${PROJECT_SOURCE_DIR}/src/editor/resources"
                "$<TARGET_FILE_DIR:${target}>/resources"
        COMMENT "copy editor resources")
endfunction()
```

> 注意：`engineg_add_shaders(engineg ...)` 只负责编译，因为 `engineg` 是静态库，`$<TARGET_FILE_DIR:engineg>` 指向 `build/lib`，不是运行目录；资源拷贝必须挂在**可执行目标**上（编辑器、示例、player 各自调用 `engineg_stage_resources`）。

- 开发期：`ENGINE_DEV_RESOURCE_DIR` 作为兜底路径，`ResourceLocator` 先找 exe 同级 `resources/`；
- 安装期：`install(DIRECTORY ...)` 或 `install_layout()` 的参数扩展，把 `resources/` 一起装到 `bin/`；
- 字体、图标不嵌入二进制，方便替换与本地化。

### 4.7 CMakePresets

```json
{
  "version": 6,
  "configurePresets": [
    {
      "name": "mingw-debug",
      "generator": "MinGW Makefiles",
      "binaryDir": "${sourceDir}/build/mingw-debug",
      "cacheVariables": {
        "CMAKE_BUILD_TYPE": "Debug"
      }
    },
    {
      "name": "mingw-release",
      "inherits": "mingw-debug",
      "binaryDir": "${sourceDir}/build/mingw-release",
      "cacheVariables": { "CMAKE_BUILD_TYPE": "Release" }
    }
  ],
  "buildPresets": [
    { "name": "mingw-debug", "configurePreset": "mingw-debug" },
    { "name": "mingw-release", "configurePreset": "mingw-release" }
  ],
  "testPresets": [
    { "name": "mingw-debug", "configurePreset": "mingw-debug", "output": { "outputOnFailure": true } }
  ]
}
```

- 编译器由 PATH 决定（当前 `d:/MinGW/bin`），不在 preset 里写死绝对路径，便于换机器；
- 若安装了 Ninja，建议新增 `ninja-debug`（更快的增量构建）；
- 不建议继续使用单目录 `build/`：多配置混用会留下 `.vcxproj` 与 `Makefile` 共存的现状。

### 4.8 依赖清单

| 依赖 | 版本 | 提供方式 | 目标 | 使用者 | 备注 |
| --- | --- | --- | --- | --- | --- |
| Vulkan SDK | 1.4.350 | 本地（`library-loader.json`） | `Vulkan::Vulkan` | engineg | 需要 `glslc` |
| GLFW | 3.4 | LibraryLoader | `glfw::glfw` | engineg | 窗口/输入 |
| GLM | 1.0.1 | LibraryLoader | `glm::glm` | engineg | 数学 |
| nlohmann_json | 3.12.0 | LibraryLoader | `nlohmann_json::nlohmann_json` | engineg | 场景/项目格式 |
| spdlog | 1.17.0 | LibraryLoader | `spdlog::spdlog` | engineg | 日志 |
| doctest | 2.4.11 | LibraryLoader | `doctest::doctest` | tests | 单测 |
| Dear ImGui | docking 分支（版本随分支） | LibraryLoader（预编译） | `imgui::imgui` + `imgui_backends` | editor | `IMGUI_DOCKING=ON`；后端由项目编译 |
| ImGuizmo | 固定 commit | 子模块 | `ImGuizmo` | editor | 变换 Gizmo |
| stb（可选） | — | LibraryLoader | `stb::stb` | engineg/editor | 纹理加载，v1 可后置 |
| ICU | 78 | 本地 | `icu::uc` | — | **当前源码未引用**，建议暂时从 CMake 移除 |

> 现状核对：`Engine.cpp` 中没有任何 ICU 符号；CMake 却 `load_package(icu 78 NONE)` 并设置全局 include。建议 v1 删除该依赖，等真正需要文本整形/本地化时再加回（本地路径仍在 `library-loader.json` 中）。

### 4.9 ImGui 的引入方式（2026-12 更新）

LibraryLoader 在 2026-12-12 的 `e014f1a` 中把 `imgui` recipe 从 `headers` 方法改成了 `PKG_CMAKE_TEMPLATE` 源码构建（本仓库的 `external/libraryloader` 已更新到该提交）：

- 下载 ImGui 官方归档：默认 release tag，`-DIMGUI_DOCKING=ON` 时改用 `docking` 分支；
- 在包缓存里编译 `imgui.cpp`、`imgui_draw.cpp`、`imgui_tables.cpp`、`imgui_widgets.cpp` 为 `libimgui.a`；
- 安装 `include/imgui*.h`、`lib/libimgui.a`、`imgui/backends/*.h|*.cpp`；
- 声明 `imgui::imgui`（STATIC IMPORTED），并通过全局属性 `LOADER_PACKAGE_SOURCE_DIR_imgui` 暴露 backends 目录。

因此工程里只需要：

```cmake
set(IMGUI_DOCKING ON CACHE BOOL "Build Dear ImGui from the docking branch")
load_package(imgui NONE NONE)
```

- **不再需要** `external/imgui` 子模块；
- 后端由项目自己编译（`imgui_impl_glfw.cpp` / `imgui_impl_vulkan.cpp`，见 §4.4）：后端依赖 GLFW/Vulkan，无法打进通用静态库；
- `imgui_demo.cpp` 不编译（发布不需要）。

注意事项：

- docking 分支是移动目标，`PKG_VERSION` 为空；需要可复现构建时，固定包缓存，或在项目自己的 recipe 里锁到具体 commit/tag；
- 包缓存不感知 `IMGUI_DOCKING` / `IMGUI_SOURCE_VERSION` 的变化——切换开关后必须删除 `3rdparty/imgui-<toolchain>` 再 configure；
- 升级流程：改开关/版本 → 重建 imgui 包 → 跑编辑器冒烟（布局、字体、视口、拾取）。

ImGuizmo 不在 LibraryLoader 的 recipe 列表里，仍以子模块引入：

```bash
git submodule add https://github.com/CedricGuillemet/ImGuizmo.git external/ImGuizmo
git -C external/ImGuizmo checkout <commit>
```

## 5. 代码规范

| 项 | 约定 | 现状 |
| --- | --- | --- |
| 命名空间 | `engineg`、`engineg::scene`、`engineg::gfx`、`engineg::render`、`engineg::editor` | 目前全在全局 |
| 类型 | `PascalCase` | 一致 |
| 函数/变量 | `camelCase` | 一致 |
| 私有成员 | `camelCase_` | 一致 |
| 常量 | `kPascalCase` | 部分 |
| 文件 | `PascalCase.hpp/.cpp`；shader 用 `snake_case` | 基本一致 |
| 头文件保护 | `#pragma once` | 目前是 include guard |
| 注释 | 代码注释英文，文档中文 | 代码英文 |
| 所有权 | `unique_ptr` 拥有；`T*`/`T&` 借用 | 借用为主 |
| 异常 | 启动/加载阶段抛异常；帧循环内只记日志 | 启动阶段抛异常 |
| 格式化 | `.clang-format`：4 空格、120 列、`{` 不换行 | 4 空格，风格接近 |

`clang-format` 只对新增/修改的文件执行，避免整仓格式化产生巨大 diff。

## 6. 工程（Project）磁盘格式

编辑器以"工程"为单位组织内容，一个工程对应磁盘上一个目录（可独立压缩/分享）。

### 6.1 目录结构

```text
MyProject/
├─ project.engineg               # 工程清单（JSON）
├─ scenes/
│  └─ main.scene.json
├─ assets/
│  ├─ meshes/
│  ├─ textures/
│  ├─ materials/
│  └─ imported/                  # 外部导入的原始文件（保留原件）
├─ settings/
│  ├─ editor.json                # 工程级编辑器设置
│  └─ layout.ini                 # ImGui 停靠布局
└─ logs/                         # 运行期生成，不入库
```

约定：

- 资产路径一律相对工程根、使用 `/` 分隔；
- `assets/imported/` 存原始文件，导入产物（如法线、缩略图缓存）放 `.engineg/cache/`（v1 可先不建）；
- `logs/`、`settings/layout.ini`、`.engineg/` 建议加入工程自己的 `.gitignore` 模板。

### 6.2 `project.engineg`

```json
{
  "format": "engineg.project",
  "version": 1,
  "name": "Demo",
  "engineVersion": "0.1.0",
  "startScene": "scenes/main.scene.json",
  "assetRoots": ["assets"],
  "renderer": {
    "apiVersion": "1.3",
    "msaa": 4,
    "vsync": true
  }
}
```

- `startScene` 是 Play/player 的入口场景；
- `engineVersion` 只用于提示（不阻断打开），跨版本迁移按 `version` 字段处理；
- `renderer` 是工程级渲染偏好，编辑器设置可临时覆盖。

### 6.3 场景 `*.scene.json`

```json
{
  "format": "engineg.scene",
  "version": 1,
  "objects": [
    {
      "id": 1,
      "name": "Scene",
      "parent": 0,
      "transform": {
        "translate": [0.0, 0.0, 0.0],
        "rotate": [0.0, 0.0, 0.0, 1.0],
        "scale": [1.0, 1.0, 1.0]
      },
      "visible": true,
      "properties": []
    },
    {
      "id": 2,
      "name": "Camera",
      "parent": 1,
      "transform": {
        "translate": [0.0, 1.0, 5.0],
        "rotate": [0.0, 0.0, 0.0, 1.0],
        "scale": [1.0, 1.0, 1.0]
      },
      "visible": true,
      "properties": [
        { "type": "Camera", "fov": 1.0471976, "near": 0.1, "far": 1000.0,
          "screenPosition": [0.0, 0.0], "primary": true }
      ]
    },
    {
      "id": 3,
      "name": "Cube",
      "parent": 1,
      "transform": {
        "translate": [0.0, 0.0, 0.0],
        "rotate": [0.0, 0.0, 0.0, 1.0],
        "scale": [1.0, 1.0, 1.0]
      },
      "visible": true,
      "properties": [
        { "type": "Mesh", "primitive": "cube", "color": [0.85, 0.52, 0.28] }
      ]
    }
  ]
}
```

规则：

- `objects` 按**深度优先先序**写出，子对象顺序即数组顺序；`parent` 用 `0` 表示"无父"（根）；
- `rotate` 固定 `[x, y, z, w]`；
- `properties` 按 `PropertyKind` 顺序写；未知 `type` 跳过并记警告（向前兼容）；
- `Camera` 的 `screenPosition` 是视图在屏幕上的原点；视图矩形的宽高规则见[编辑器设计 §13](editor-design.md#13-开放问题需要项目所有者确认)；
- 资产引用写成 `"asset": "<guid>"`，手写场景可额外给 `"assetPath": "meshes/chair.obj"`，加载时解析成 GUID（并回写）；
- 加载后 `nextObjectId = max(id) + 1`，删除不回收 ID。

### 6.4 资产 `.meta`

```json
{
  "guid": "b1f0c2d4e5a6478b9c0d1e2f3a4b5c6d",
  "importer": "obj",
  "importerVersion": 1,
  "settings": {
    "scale": 1.0,
    "generateNormals": true,
    "flipWinding": false
  }
}
```

- 文件名：`<asset>.meta.json`，与资产同目录；
- GUID 首次扫描时生成（32 位十六进制，随机），存入 `.meta`；
- 资产重命名/移动只改路径，GUID 不变，场景引用不失效；
- `.meta` 丢失：按路径重新生成 GUID，并在日志中警告"引用可能失效"；
- 导入设置（缩放、法线、环绕方向）存在这里，重新导入时可复现。

### 6.5 编辑器设置

工程级 `settings/editor.json`：

```json
{
  "theme": "dark",
  "fontScale": 1.0,
  "uiLanguage": "zh-CN",
  "autosaveMinutes": 5,
  "gizmoSize": 1.0,
  "cameraMoveSpeed": 4.0,
  "showGrid": true
}
```

全局 `%APPDATA%/EngineG/editor.json` 只保存：最近工程列表、窗口位置/大小、上次打开的场景。

### 6.6 保存与恢复

| 场景 | 行为 |
| --- | --- |
| 手动保存 | 写 `<file>.tmp` → 重命名覆盖；旧文件保留为 `<file>.bak` |
| 自动保存 | 每 `autosaveMinutes` 分钟写 `settings/autosave/<scene>.json` |
| 崩溃恢复 | 启动时若发现 autosave 比场景新，提示恢复/丢弃 |
| 版本迁移 | `version` 小于当前时按迁移函数链升级；大于当前则拒绝打开并提示升级编辑器 |
| 未知字段 | 忽略（下次保存会丢失）；确实需要前向保留时，在对象上额外存 `extra` 原始 JSON，v1 不做 |

## 7. 运行期资源与产物布局

### 7.1 `bin/`（开发与安装一致）

```text
bin/
├─ engineg_editor.exe
├─ engineg_player.exe            # 可选
├─ sample_hello_cube.exe
├─ glfw3.dll / libstdc++-6.dll / ...   # copy_package_dlls 的结果
├─ resources/
│  ├─ shaders/*.spv
│  ├─ fonts/*.ttf
│  └─ icons/*
└─ logs/                          # 运行期创建
```

### 7.2 资源定位

```cpp
class ResourceLocator {
public:
    explicit ResourceLocator(std::filesystem::path executableDir);

    // 依次尝试：<exe>/resources、ENGINE_DEV_RESOURCE_DIR
    std::filesystem::path resolve(std::string_view relative) const;
};
```

- 开发期不依赖当前工作目录（双击 exe 也能找到资源）；
- 工程资产不走 `ResourceLocator`，由 `AssetDatabase` 以工程根解析；
- 安装包只需要 `bin/` 整目录复制。

### 7.3 示例工程

- 仓库内 `projects/demo/` 提供最小可用工程（相机 + 立方体 + 网格地面）；
- 编辑器官网/发布包附带 `templates/empty-project/`，新建工程时复制；
- 示例工程也用于冒烟测试：启动编辑器 → 打开 `projects/demo` → 保存 → 关闭。

## 8. 从现状迁移

### 8.1 迁移步骤（每一步都必须可编译、可运行）

| 步骤 | 动作 | 完成判据 |
| --- | --- | --- |
| S0 | 打 tag `pre-editor`，新建分支 | 现状可回退 |
| S1 | CMake 重排：去全局 include、去 `CMAKE_BINARY_DIR` 覆盖、输出目录、拆 target | `test` 行为与画面不变 |
| S2 | C++20 + glm 类型统一（删除 `Utils.hpp`），`Transform` 用 `glm::quat` | 示例画面不变 |
| S3 | 拆 `gfx`/`render`；`Engine` 门面走"全窗口 RT + blit" | 示例画面不变，验证层干净 |
| S4 | 引入 `scene`（Object/Property/Scene/Serializer），示例改 `Scene` | 示例可由代码建场景；单测 round-trip 通过 |
| S5 | 接入 ImGui 包（`load_package(imgui)`）与编辑器空壳（窗口 + Dockspace + 菜单） | `engineg_editor` 启动 |
| S6 | 按里程碑 M2–M6 实现面板、命令、资产、Play | 见编辑器设计 §11 |

S1–S3 是纯重构，**不改行为**；S4 是模型切换，影响 `src/test`（迁移到 `src/samples/hello_cube`）。

### 8.2 文件映射

| 现状 | 目标 |
| --- | --- |
| `src/engine/Engine.cpp`（1865 行） | `gfx/*.cpp` + `render/SceneRenderer.cpp` + `Engine.cpp` |
| `src/engine/Engine.hpp` | `Engine.hpp`（门面，API 调整） |
| `src/engine/objects/BasicObject.hpp` | `scene/Object.hpp` |
| `src/engine/objects/properties/Transform.hpp` | `scene/Transform.hpp` |
| `src/engine/objects/properties/Mesh.hpp` | `scene/MeshProperty.hpp`（资产引用 + 图元） |
| `src/engine/objects/properties/Camera.hpp` | `scene/CameraProperty.hpp` + `render/Camera.hpp` |
| `src/engine/objects/Utils.hpp` | 删除（统一 glm） |
| `src/engine/shaders/*_spv.hpp` | 删除；构建期生成 `.spv` |
| `src/test/main.cpp` + `objects/` | `src/samples/hello_cube/main.cpp` |
| `src/editor/*`（空文件） | 按 §3.2 实现 |
| `CMakeLists.txt` 中的 `test` 目标 | `sample_hello_cube`，另加 `engineg_tests` |

### 8.3 需要删除/重命名的具体内容

- 删除 `registerProperty` 宏与虚继承属性（`BasicObject.hpp`）；
- 删除 `Vec2/Vec3/Vec4` 自定义类型；
- 删除 `_spv.hpp` 生成文件与手工嵌入逻辑；
- `src/test` 重命名为 `src/samples`（内容变为 `hello_cube` 示例）；新增 `src/tests` 放单元测试。

## 9. 测试与 CI

### 9.1 单元测试（无 GPU）

`engineg_tests` 使用 doctest，覆盖：

| 用例 | 断言 |
| --- | --- |
| `Scene` 创建/删除/重父级 | 父子双向一致、子树顺序、ID 不复用 |
| 世界矩阵 | 父子链、旋转缩放组合 |
| 反射 round-trip | `write(json)` → `read` → 字段一致 |
| 场景序列化 | 保存→加载→再保存，JSON 等价（忽略浮点格式） |
| 坏数据修复 | 悬空 parent、缺失资产、未知组件不崩溃 |
| 命令撤销 | 每种命令 `redo → undo` 状态还原；保存点判定 |

> `Command` 的签名只接收 `SceneDocument&`（见编辑器设计 §8.6），不接触窗口/Vulkan，因此命令测试可以在没有 GPU 的情况下构造 `SceneDocument` 直接跑。

### 9.2 冒烟测试（有 GPU，手动/本地）

1. 启动编辑器 → 打开 `projects/demo`；
2. 视口可见网格与立方体，无验证层错误；
3. 移动 Gizmo → `Ctrl+Z` → 位置还原；
4. 保存 → 关闭 → 重新打开 → 内容一致；
5. 缩放窗口/拖动面板分割条 → 画面正确、无崩溃；
6. Play → Stop → 场景恢复。

### 9.3 CI 建议

```yaml
# 概念流程
- uses: actions/checkout@v4
  with: { submodules: recursive }
- name: Cache packages
  uses: actions/cache@v4
  with: { path: 3rdparty, key: deps-${{ hashFiles('external/libraryloader/cmake/packages/**', 'CMakePresets.json') }} }
- name: Install Vulkan SDK       # 提供 glslc 与 headers
- run: cmake --preset mingw-debug -DPACKAGE_PROMPT=OFF
- run: cmake --build --preset mingw-debug
- run: ctest --preset mingw-debug
```

- CI 只跑单元测试与构建，不跑图形冒烟（需要 GPU/Runner 支持）；
- `library-loader.json` 含本机路径且被 `.gitignore` 忽略，CI 上不存在；CI 通过 `-DPACKAGE_PROMPT=OFF` 让缺失依赖走下载，或预装 glfw/glm 到系统目录；
- 可选：`clang-format --dry-run --Werror` 只检查改动文件。

## 10. 开放问题

1. **工程是否入仓**：`projects/demo` 放仓库内作为示例，还是只保留 `templates/`？建议前者（示例即回归素材）。
2. **ImGuizmo 引入方式**：用子模块（本文推荐）还是复制源码进 `external/`？取决于团队网络与"可离线构建"要求；ImGui 已由 LibraryLoader 提供，不在此列。
3. **`src` 是否作为 include 根**：本文采用 `<engine/...>` + `<editor/...>`；若希望安装后只暴露引擎头文件，需要在 `install` 阶段裁剪 `src/editor`。
4. **player 是否 v1 交付**：目录与目标已预留，是否实现取决于产品需求。
5. **C++20 与 Vulkan 1.3**：见[编辑器设计 · 开放问题](editor-design.md#13-开放问题需要项目所有者确认)。
