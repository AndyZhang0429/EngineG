# EngineG 项目结构设计（v2）

> 状态：v2 草案（2026-12-12；脚本部分 2026-12-14 对齐[脚本设计](script-design.md)）。取代 v1；v1 归档于 [`docs/archive/project-structure-v1.md`](archive/project-structure-v1.md)。
> 配套：[编辑器设计](editor-design.md) · [生成代码规范](codegen-spec.md) · [脚本设计](script-design.md)
> **离线约束：不下载依赖。** 只使用 `3rdparty/` 已有缓存与手工放入的 `external/imgui/`。

## 1. 设计原则

1. **单仓多目标，边界即目录**：引擎、代码生成器、编辑器、工程目标各自独立；`engineg` 不引用编辑器或 ImGui。
2. **真源与产物分离**：`project.engineg` / `scene.json` / `scriptDir/` 是源；`generated/` 是可删可重建的产物。
3. **代码生成器无 UI 依赖**：`engineg_codegen` 不链接 ImGui/Vulkan，能单独构建、单独测试，是当前环境（无 ImGui、无网络）下最先能落地的一层。
4. **构建规则集中**：依赖加载、工程目标、着色器、资源拷贝写成 `cmake/` 函数，工程 `CMakeLists.txt` 只有一行。
5. **每一步都可编译可运行**：不先做"大爆炸重构"；`Engine.cpp` 暂不拆分，按接缝逐步推进（见 §3.2）。
6. **不下载**：不执行 `load_package(imgui)`、不 `git submodule add`、不依赖在线字体。缺的源码由使用者手工放入。

## 2. 目录结构

```text
EngineG/
├─ CMakeLists.txt                  # 顶层：依赖、引擎、codegen、工程、可选编辑器
├─ cmake/
│  ├─ EngineGProject.cmake         # engineg_define_project()：工程目标模板
│  └─ Shaders.cmake                # 着色器构建（从顶层抽出）
├─ external/
│  ├─ libraryloader/               # 现有子模块（依赖缓存/IntelliSense）
│  └─ imgui/                       # 手工放入：Dear ImGui 源码 + backends（不入库）
├─ src/
│  ├─ engine/                      # engineg 静态库（现有 + 少量新增）
│  │  ├─ Engine.hpp / Engine.cpp   # 暂不拆分
│  │  └─ objects/
│  │     ├─ BasicObject.hpp        # + behaviors_ / onUpdate / onRender
│  │     ├─ MonoBehavior.hpp       # 新增：脚本基类（非虚继承，每个 behavior 一份副本）
│  │     ├─ archetypes/            # 新增：Group/Mesh/Camera/Light 通用原型
│  │     └─ properties/            # 现有
│  ├─ codegen/                     # 新增：engineg_codegen 静态库（无 UI 依赖）
│  │  ├─ ProjectModel.hpp/.cpp
│  │  ├─ SceneModel.hpp/.cpp
│  │  ├─ NameMangler.hpp/.cpp
│  │  ├─ ScriptLibrary.hpp/.cpp
│  │  ├─ CodeGenerator.hpp/.cpp
│  │  ├─ Validation.hpp/.cpp
│  │  └─ FileSystem.hpp/.cpp       # 原子写、manifest
│  ├─ editor/                      # 新增：engineg_editor（ImGui，默认不构建）
│  │  ├─ main.cpp
│  │  ├─ EditorApp.hpp/.cpp
│  │  ├─ ImGuiLayer.hpp/.cpp
│  │  ├─ EditorContext.hpp
│  │  ├─ ProjectSession.hpp/.cpp   # 打开/保存/生成/构建状态
│  │  ├─ panels/
│  │  │  ├─ Panel.hpp
│  │  │  ├─ MenuBarPanel、HierarchyPanel、InspectorPanel
│  │  │  ├─ ScriptsPanel、ProjectPanel、ConsolePanel
│  │  │  └─ CodePreviewPanel、StatsPanel、WelcomePanel
│  │  ├─ preview/
│  │  │  ├─ PreviewScene.hpp/.cpp
│  │  │  └─ EditorCamera.hpp/.cpp
│  │  ├─ commands/
│  │  │  ├─ CommandStack.hpp/.cpp
│  │  │  └─ Commands.hpp/.cpp
│  │  ├─ build/
│  │  │  ├─ Builder.hpp/.cpp
│  │  │  └─ Process.hpp/.cpp       # CreateProcess + 管道 + 行回调
│  │  └─ resources/fonts/          # 可选：手工字体（不入库，注意许可）
│  ├─ tools/codegen/main.cpp       # engineg_codegen 命令行（无 UI）
│  ├─ tests/                       # engineg_tests（无 UI，自带迷你断言）
│  ├─ test/                        # 编辑器前的手写场景/示例
│  │  ├─ scripts/                  # 手写 behavior 脚本（Spin.hpp/.cpp）
│  │  └─ objects/                  # 手写物体类
├─ templates/
│  ├─ project/CMakeLists.txt       # 新工程模板（@TARGET@ 占位）
│  └─ script/behavior.hpp.in/.cpp.in  # 新建脚本模板（@NAME@ 占位）
├─ projects/
│  └─ demo/
│     ├─ project.engineg
│     ├─ scenes/main.scene.json
│     ├─ scripts/Spin.hpp/.cpp     # 默认 scriptDir；也可指向工程外独立目录
│     ├─ generated/                # 生成物（.gitignore）
│     ├─ CMakeLists.txt            # 新建时生成一次
│     └─ settings/layout.ini       # 运行期生成
├─ assets/                         # 现有全局资产（模型/着色器/纹理）
├─ bin/                            # 可执行文件 + DLL（现有输出目录）
├─ build/                          # 构建树（忽略）
├─ docs/
│  ├─ editor-design.md
│  ├─ codegen-spec.md
│  ├─ script-design.md            # 脚本系统唯一规格
│  ├─ project-structure.md
│  └─ archive/
└─ 3rdparty/                       # LibraryLoader 缓存（忽略）
```

## 3. 引擎目录

### 3.1 新增文件

| 文件 | 内容 | 为什么放引擎 |
| --- | --- | --- |
| `objects/MonoBehavior.hpp` | `MonoBehavior`：`owner()`、`engine()`、`onStart/onUpdate/onRender/onDestroy` | 脚本与生成代码都要包含；不含 ImGui/Vulkan |
| `objects/BasicObject.hpp` | `behaviors_`、`onUpdate/onRender` 聚合、`registerBehavior/startBehaviors/destroyBehaviors`、`attachEngine` | 生成类只负责注册；调度统一在基类 |
| `objects/archetypes/GroupObject.hpp` | `class GroupObject : public BasicObject {}` | 编辑器预览需要可实例化的通用物体 |
| `objects/archetypes/MeshObject.hpp` | `BasicObject + MeshProp + ShaderProp` | 同上 |
| `objects/archetypes/CameraObject.hpp` | `BasicObject + CameraProp` | 同上 |
| `objects/archetypes/LightObject.hpp` | `BasicObject + LightProp` | 同上 |
| `objects/properties/Mesh.hpp` | 增加 `std::string sourcePath` | 生成代码记录资产；`loadModel` 自动写入 |

`archetypes` 只是"可实例化的属性组合"，不替代生成类；生成类按物体逐个生成，原型类只服务预览与示例。

### 3.2 `Engine.cpp` 拆不拆？

**v2 不拆。** 5588 行的单文件确实大（含光追），但当前最重要的是把编辑器闭环跑通；拆分会同时引入"搬迁回归"与"新功能回归"两种风险。

只在 `Engine.hpp/.cpp` 加接缝：

| 接缝 | 签名 | 用途 |
| --- | --- | --- |
| 窗口 | `GLFWwindow* window() const` | ImGui GLFW 后端 |
| 渲染上下文 | `const EngineRenderContext& renderContext() const` | ImGui Vulkan 后端 |
| UI 回调 | `setUiOverlay(UiOverlay, void*)` | 在合成 pass 内画 ImGui |
| 场景切换 | `void setSceneRoot(BasicObject*)` | 打开工程/重建预览时重载资源 |
| 脚本生命周期 | 构造末尾 `attachEngine + startBehaviors`；析构内 `destroyBehaviors + detachEngine` | `onStart` 首帧前、`onDestroy` 时 engine 有效；详见[脚本设计](script-design.md) |
| 脚本调度 | `updateObjects(recurse, dt)` / `renderObjects(recurse)` | 驱动 `BasicObject::onUpdate/onRender` |

> 链接可见性：`Engine.hpp` 的 `EngineRenderContext` 暴露 `VkInstance/VkDevice/...`，因此 `engineg` 对 `vulkan`（以及 `glfw`/`glm`）的链接要从 `PRIVATE` 改为 `PUBLIC`，否则工程目标包含 `Engine.hpp` 时找不到 Vulkan 头。`assimp/stb/nlohmann_json` 仍保持 `PRIVATE`。

拆分触发条件（满足任一再做）：

- 单文件超过 6000 行，或一次改动需要同时动 3 个以上不相关子系统；
- 需要第二套渲染目标（离屏视口）且改动无法用局部参数化完成；
- 需要多人并行修改渲染器。

拆分路径已由 v1 设计给出（`gfx/render/scene` 分层），可直接沿用；v2 只是把时间点后移。

## 4. `src/codegen`（核心新增）

### 4.1 职责

```text
读取 project.engineg + scene.json + <scriptDir>/*.hpp
  → 校验（命名/父子/引用）
  → 生成 generated/**（字符串）
  → 原子写 + manifest
  → --check 模式供 CI
```

### 4.2 依赖

- 只依赖标准库与 `nlohmann_json`（本地缓存已存在：`3rdparty/nlohmann_json-mingw`，版本 3.12.0）；
- **不依赖** `engineg`、GLFW、Vulkan、ImGui。原因：生成器要能在无 GPU、无 UI 依赖的机器和 CI 上跑，也方便单测。

### 4.3 公共接口（草案）

```cpp
namespace engineg::codegen {

struct GenerateOptions {
    std::filesystem::path projectDir;
    bool checkOnly = false;     // 只比较，不写盘
    bool verbose = false;
};

struct GenerateResult {
    bool ok = false;
    std::vector<std::string> errors;
    std::vector<std::string> warnings;
    std::vector<std::filesystem::path> written;
};

GenerateResult generate(const GenerateOptions& options);

} // namespace engineg::codegen
```

编辑器只调用这一个入口；错误/警告进入控制台。

## 5. 构建系统

### 5.1 目标依赖图

```text
vulkan glfw glm assimp stb nlohmann_json      (LibraryLoader，已有缓存)
        \   |    |     |     |      /
              engineg (STATIC)
             /        \
   engineg_codegen     engineg_editor (可选，ImGui 手工源码)
        |                    |
  engineg_codegen_cli   （链接 engineg + codegen + imgui）
        |
   engineg_tests

projects/*/CMakeLists.txt → <Project> (EXE) → engineg
```

### 5.2 顶层 CMake 片段（新增部分）

```cmake
# ---- 代码生成器（无 UI 依赖）----
load_package(nlohmann_json 3.12 NONE)

add_library(engineg_codegen STATIC
    src/codegen/ProjectModel.cpp
    src/codegen/SceneModel.cpp
    src/codegen/NameMangler.cpp
    src/codegen/ScriptLibrary.cpp
    src/codegen/CodeGenerator.cpp
    src/codegen/Validation.cpp
    src/codegen/FileSystem.cpp
)
target_include_directories(engineg_codegen PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(engineg_codegen PRIVATE nlohmann_json::nlohmann_json)
target_compile_features(engineg_codegen PUBLIC cxx_std_17)

add_executable(engineg_codegen_cli src/tools/codegen/main.cpp)
set_target_properties(engineg_codegen_cli PROPERTIES OUTPUT_NAME engineg_codegen)
target_link_libraries(engineg_codegen_cli PRIVATE engineg_codegen)

# ---- 工程目标（动态发现 projects/*）----
include("${PROJECT_SOURCE_DIR}/cmake/EngineGProject.cmake")
option(ENGINEG_BUILD_PROJECTS "Build projects/* targets" ON)
if(ENGINEG_BUILD_PROJECTS)
    file(GLOB _project_dirs LIST_DIRECTORIES true "${PROJECT_SOURCE_DIR}/projects/*")
    foreach(_dir IN LISTS _project_dirs)
        if(EXISTS "${_dir}/CMakeLists.txt")
            get_filename_component(_pname "${_dir}" NAME)
            add_subdirectory("${_dir}" "${CMAKE_BINARY_DIR}/projects/${_pname}")
        endif()
    endforeach()
endif()

# ---- 编辑器（默认 OFF；需要手工放入 external/imgui）----
option(ENGINEG_BUILD_EDITOR "Build the ImGui editor" OFF)
set(ENGINEG_IMGUI_DIR "${PROJECT_SOURCE_DIR}/external/imgui" CACHE PATH "Dear ImGui source tree")

if(ENGINEG_BUILD_EDITOR)
    if(NOT EXISTS "${ENGINEG_IMGUI_DIR}/imgui.cpp")
        message(FATAL_ERROR
            "ENGINEG_BUILD_EDITOR=ON but '${ENGINEG_IMGUI_DIR}/imgui.cpp' is missing.\n"
            "Place Dear ImGui sources there manually (offline; no download).")
    endif()

    add_library(engineg_imgui STATIC
        "${ENGINEG_IMGUI_DIR}/imgui.cpp"
        "${ENGINEG_IMGUI_DIR}/imgui_draw.cpp"
        "${ENGINEG_IMGUI_DIR}/imgui_tables.cpp"
        "${ENGINEG_IMGUI_DIR}/imgui_widgets.cpp"
        "${ENGINEG_IMGUI_DIR}/backends/imgui_impl_glfw.cpp"
        "${ENGINEG_IMGUI_DIR}/backends/imgui_impl_vulkan.cpp"
    )
    target_include_directories(engineg_imgui PUBLIC
        "${ENGINEG_IMGUI_DIR}"
        "${ENGINEG_IMGUI_DIR}/backends")
    target_link_libraries(engineg_imgui PUBLIC glfw::glfw vulkan::vulkan)

    add_executable(engineg_editor
        src/editor/main.cpp
        src/editor/EditorApp.cpp
        src/editor/ImGuiLayer.cpp
        src/editor/ProjectSession.cpp
        src/editor/preview/PreviewScene.cpp
        src/editor/preview/EditorCamera.cpp
        src/editor/commands/CommandStack.cpp
        src/editor/commands/Commands.cpp
        src/editor/build/Builder.cpp
        src/editor/build/Process.cpp
        src/editor/panels/HierarchyPanel.cpp
        # ...其余面板
    )
    target_include_directories(engineg_editor PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_link_libraries(engineg_editor PRIVATE engineg engineg_codegen engineg_imgui)
    target_compile_definitions(engineg_editor PRIVATE
        ENGINE_EDITOR=1
        ENGINE_DEV_RESOURCE_DIR="${PROJECT_SOURCE_DIR}")
    copy_package_dlls(engineg_editor)
    apply_warnings(engineg_editor)

    if(EXISTS "${PROJECT_SOURCE_DIR}/src/editor/resources/fonts")
        add_custom_command(TARGET engineg_editor POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_directory
                "${PROJECT_SOURCE_DIR}/src/editor/resources/fonts"
                "$<TARGET_FILE_DIR:engineg_editor>/resources/fonts"
            COMMENT "stage editor fonts")
    endif()
endif()
```

说明：

- 不调用 `load_package(imgui)`：该路径会尝试下载，与离线约束冲突；
- 如以后恢复网络并希望统一依赖管理，可把 `external/imgui` 换成 loader 的 `imgui` recipe，编辑器代码不变（目标名相同即可）；
- 后端与核心库放在同一个 `engineg_imgui` 静态库里，避免额外 target；编辑器只需要一个链接项；
- `ENGINEG_IMGUI_DIR` 允许把 ImGui 放在仓库外，便于复用本机已有副本。

### 5.3 工程目标模板

`cmake/EngineGProject.cmake`：

```cmake
function(engineg_define_project target)
    # 第二个参数可选：脚本目录（默认 <project>/scripts，可指向工程外）
    if(ARGC GREATER 1)
        set(_script_dir "${ARGV1}")
    else()
        set(_script_dir "${CMAKE_CURRENT_SOURCE_DIR}/scripts")
    endif()

    file(GLOB_RECURSE _sources CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/generated/*.cpp"
        "${_script_dir}/*.cpp")

    if(NOT _sources)
        message(STATUS "engineg_define_project(${target}): no sources yet; target skipped")
        return()
    endif()

    add_executable(${target} ${_sources})
    target_include_directories(${target} PRIVATE
        "${_script_dir}"                 # 生成代码写 #include "Spin.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/generated")
    target_link_libraries(${target} PRIVATE engineg)

    if(TARGET shaders)
        add_dependencies(${target} shaders)
    endif()

    copy_package_dlls(${target})
    apply_warnings(${target})
endfunction()
```

`projects/demo/CMakeLists.txt`（新建工程时写入一次，之后不覆盖；脚本目录可指向工程外）：

```cmake
set(DEMO_SCRIPT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/scripts")
# 共享脚本示例：set(DEMO_SCRIPT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../SharedScripts")
engineg_define_project(Demo "${DEMO_SCRIPT_DIR}")
```

- `CONFIGURE_DEPENDS` 让新增/删除生成文件在构建时被感知（MinGW Makefiles 也支持）；
- 没有生成物时跳过目标，避免首次 configure 因空源列表失败；
- 目标名必须与 `project.engineg` 的 `target` 一致，编辑器按它构建；
- `scriptDir` 可由 `project.engineg` 指定，编辑器生成/更新工程 CMakeLists 时写入解析后的绝对或相对路径；
- 输出目录沿用顶层 `CMAKE_RUNTIME_OUTPUT_DIRECTORY`（`bin/`），所以所有工程 exe 都在 `bin/`。

### 5.4 着色器构建

保持现有 `CMakeLists.txt` 的方式（`glslc` + `assets/shaders/src` → `assets/shaders/*.spv`），仅把规则挪到 `cmake/Shaders.cmake` 以便工程目标复用。新增着色器（grid/picking）时只加文件列表。

### 5.5 输出目录

建议（可选，需要一次干净 reconfigure）：

```cmake
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
```

现状把 `libengineg.a` 放进 `bin/`，不利于区分"运行目录"与"构建产物"；改动不影响运行期查找。

## 6. 依赖清单（离线）

| 依赖 | 版本 | 来源 | 使用者 | 状态 |
| --- | --- | --- | --- | --- |
| Vulkan SDK | 1.4.350 | 本地 `library-loader.json` | engineg | 已就绪 |
| GLFW | 3.4 | `3rdparty/glfw-mingw` | engineg | 已就绪 |
| GLM | 1.0 | `3rdparty/glm-mingw` | engineg | 已就绪 |
| assimp | 5.4.3 | `3rdparty/assimp-mingw` | engineg | 已就绪（含 zlib 处理） |
| stb | 2.34 | `3rdparty/stb-mingw` | engineg | 已就绪 |
| nlohmann_json | 3.12.0 | `3rdparty/nlohmann_json-mingw` | codegen | 已就绪 |
| Dear ImGui | 使用者放置 | `external/imgui/`（手工） | editor | **缺**；默认不构建编辑器 |
| ImGuizmo | — | 暂不引入 | — | v2 不需要 |
| ICU / cgltf / ufbx | — | `3rdparty/` | 无源码引用 | 可移除（见下） |
| doctest / spdlog | — | 未缓存 | — | 不使用，避免下载 |

清理建议：

- `CMakeLists.txt` 里的 `load_package(icu 78 NONE)`、`cgltf`、`ufbx` 与源码无引用（模型加载走 assimp）；可在下一次 reconfigure 时移除，减少 IntelliSense 噪音。`library-loader.json` 里的本地 ICU 路径可以保留，不影响。
- 单测不引入 doctest：`src/tests` 用一个 40 行的 `TestHarness.hpp`（`CHECK`/`REQUIRE` 宏 + main 汇总），零依赖、离线可用。

## 7. 工程磁盘格式

### 7.1 目录

```text
projects/Demo/
├─ project.engineg              # 含 "scriptDir": "scripts" 或 "../SharedScripts"
├─ CMakeLists.txt              # 一次性生成（写入解析后的 scriptDir）
├─ scenes/main.scene.json
├─ scripts/Spin.hpp/.cpp       # 默认 scriptDir；也可放在工程外
├─ generated/                  # 生成物，.gitignore
├─ settings/layout.ini         # 运行期生成
└─ logs/                       # 运行期生成（可选）
```

### 7.2 规则

- 路径一律相对工程根、`/` 分隔；`scriptDir` 允许 `../SharedScripts` 这类工程外相对路径（绝对路径也可，但只写进工程 CMake，不写进生成代码）；
- 生成器只写 `generated/`；编辑器只写 `project.engineg`、`scenes/`、`settings/`；
- 脚本由用户编辑，编辑器只新建不覆盖；
- 工程目标名与工程名解耦（`target` 字段），避免中文/空格进入 CMake 目标名；
- `target` 不得与现有目标重名：`engineg`、`engineg_codegen`、`engineg_codegen_cli`、`engineg_editor`、`test`、`shaders`；编辑器创建工程时校验。
- 资产仍走全局 `assets/`（模型、着色器），工程不复制资产；后续需要工程私有资产时再加 `assets/` 覆盖层。

### 7.3 `.gitignore` 建议

```gitignore
projects/*/generated/
projects/*/build/
projects/*/settings/layout.ini
projects/*/logs/
```

## 8. 构建与运行流程

### 8.1 编辑器内

```text
Save（写 JSON）
 → Generate（校验 + 写 generated/ + manifest）
 → Configure（cmake -S <repo> -B <build>，新工程首次必须）
 → Build（cmake --build <build> --target <target> --parallel）
 → Run（bin/<target>.exe，cwd = 仓库根）
```

- 工作目录选仓库根：`Engine` 的着色器/模型查找是"从 cwd 向上找 6 层"，从 `bin/` 或仓库根都能命中 `assets/`；
- 运行子进程用 Windows Job Object，关闭编辑器时可一并结束；
- 构建输出按行投递到控制台，UI 不阻塞；
- 构建失败不删除生成文件，方便对着错误行修改脚本/属性。

### 8.2 命令行（无编辑器）

```bat
engineg_codegen --project projects\demo            :: 生成
engineg_codegen --project projects\demo --check    :: CI 校验
cmake --build build --target Demo
build\..\bin\Demo.exe
```

### 8.3 运行期资源

- 着色器：`assets/shaders/*.spv`（构建期由 glslc 生成）；
- 模型：`assets/models/<mesh.source>`；
- 纹理：模型材质内的相对路径；
- 字体：仅编辑器需要，`src/editor/resources/fonts/` 或系统字体回退。

## 9. 迁移步骤（每步可编译可运行）

| 步骤 | 动作 | 判据 |
| --- | --- | --- |
| S0 | 打 tag `pre-editor-v2`，建分支 | 可回退 |
| S1 | 引擎小改：`MonoBehavior`、`BasicObject` 的 behavior 聚合、`update(dt)`、`Mesh::sourcePath`、原型类 | 现有 `test` 画面不变；脚本可被调度 |
| S2 | 新增 `src/codegen` + CLI + 测试；写 `templates/` | `engineg_codegen --check` 通过；单测通过 |
| S3 | 建 `projects/demo`（JSON + 脚本），生成并编译 | `bin/Demo.exe` 启动，`Spin` 生效 |
| S4 | 顶层 CMake 接入工程目标；`engineg_define_project` | 顶层构建包含 `Demo`；`test` 不受影响 |
| S5 | 手工放入 `external/imgui`；`ENGINEG_BUILD_EDITOR=ON` 构建编辑器空壳 | 编辑器启动、停靠布局、字体正常 |
| S6 | 编辑器面板 + 预览 + 生成/构建/运行 | 从空工程搭出场景并运行 |
| S7 | 撤销、脚本挂载 UI、代码预览、（可选）Gizmo/拾取 | 见编辑器设计里程碑 |

S1–S4 不需要 ImGui，是当前环境下可以立即验证的部分；S5 起才需要手工补齐 ImGui 源码。

## 10. 代码规范

| 项 | 约定 |
| --- | --- |
| 命名空间 | 引擎暂保持全局（与现有一致）；`engineg::codegen` 用命名空间 |
| 类型/函数 | `PascalCase` / `camelCase`；私有成员 `camelCase_` |
| 常量 | `kPascalCase` |
| 文件 | `PascalCase.hpp/.cpp`；生成文件同规则 |
| 头文件 | 现有 include guard；新增可用 `#pragma once`（生成文件统一 `#pragma once`） |
| 注释 | 代码英文；文档中文；生成文件注释 ASCII |
| 异常 | 启动/加载抛异常；帧循环内记日志 |
| 格式化 | 4 空格、120 列、`{` 不换行；只对新增/改动文件执行 clang-format |
| 生成代码 | 由生成器统一格式，禁止手改（文件头声明） |

## 11. 测试与 CI（离线）

### 11.1 单元测试（无 GPU、无 UI）

`engineg_tests`：

| 用例 | 断言 |
| --- | --- |
| 命名 sanitize | 中文/空格/关键字/数字开头 → 合法且唯一 |
| 场景校验 | 多根、环、悬空 parent、重复 id/class 均报错 |
| behavior 生命周期 | `onStart` 首帧前、`onDestroy` 在 Engine 析构内；顺序、`owner()`、`engine()` 正确 |
| 脚本校验 | 文件名/类名不匹配、重复大小写、保留名均报错 |
| 生成 golden | `projects/demo` 生成结果与 `tests/golden/` 一致 |
| `--check` | 磁盘最新 → 0；改动后 → 1 |
| 模型 round-trip | `project.engineg`/`scene.json` 读写字段一致 |

### 11.2 构建冒烟

```bat
cmake -S . -B build
cmake --build build --target engineg_codegen_cli engineg_tests
build\bin\engineg_tests.exe
engineg_codegen --project projects\demo --check
cmake --build build --target Demo
```

（`engineg_codegen` 的实际输出路径随 `CMAKE_RUNTIME_OUTPUT_DIRECTORY`，当前为 `bin/`。）

### 11.3 CI 建议

- 只跑 codegen/tests/工程构建，不跑图形；
- 缓存 `3rdparty/` 与 `build/`；
- `ENGINEG_BUILD_EDITOR=OFF`（CI 不提供 ImGui 源码）；编辑器由本地验证。

## 12. 待确认（建议值）

1. **`generated/` 是否入库**：建议不入库；CI 用 `--check` 保证可复现。
2. **工程是否都在 `projects/` 下**：建议是；外部工程需要额外的资源根与构建树配置。
3. **是否移除 ICU/cgltf/ufbx**：建议移除未引用依赖；保留 `library-loader.json` 中的本地路径不碍事。
4. **是否把引擎拆成 `src/engine/CMakeLists.txt`**：目前不建议；工程目标直接链接顶层 `engineg` 即可。等需要独立安装/导出引擎时再拆。
5. **ImGui 来源**：手工放 `external/imgui`（离线）；若以后恢复网络，可切回 LibraryLoader 的 `imgui` recipe，改动只在 CMake。
6. **C++ 标准**：保持 C++17；生成代码、codegen、编辑器都不需要 C++20。
