cmake_minimum_required(VERSION 3.20)
project(EngineG VERSION 0.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/bin/")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/bin/")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/bin/")

# The editor uses DockSpace, which lives in Dear ImGui's docking branch.
set(IMGUI_DOCKING ON CACHE BOOL "Use the ImGui docking branch" FORCE)
option(ENGINEG_BUILD_EDITOR "Build the EngineG editor (uses the imgui package)" ON)

include("${CMAKE_CURRENT_LIST_DIR}/external/LibraryLoader/cmake/LibraryLoader.cmake")

# Graphics libraries

load_package(vulkan NONE NONE)
load_package(glfw 3.4 NONE)
load_package(glm 1.0 NONE)
load_package(icu 78 NONE)
load_package(cgltf 1.14 NONE)
load_package(ufbx 0.18 NONE)
load_package(assimp 5.4.3 NONE)
load_package(stb NONE NONE)
# Container decompression for the .egm loader (src/engine/objects/EgmModel.cpp).
load_package(zlib NONE NONE)
# JSON reader/writer for the editor project data layer.
load_package(nlohmann_json 3.12.0 NONE)
# Cross-platform native helpers used by the platform layer.
load_package(portable-file-dialogs NONE NONE)
load_package(reproc NONE NONE)
load_package(dylib NONE NONE)
if(WIN32 AND TARGET reproc::reproc)
    # reproc uses Winsock on Windows; its imported target does not declare it.
    set_property(TARGET reproc::reproc APPEND PROPERTY
        INTERFACE_LINK_LIBRARIES ws2_32)
endif()
# Editor UI. The application compiles the GLFW/Vulkan backend sources it uses.
if(ENGINEG_BUILD_EDITOR)
    load_package(imgui NONE NONE)
endif()

# The Assimp package builds zlib internally but does not expose it through its
# imported target, so link the bundled static archive explicitly.
get_property(ASSIMP_PREFIX GLOBAL PROPERTY LOADER_PACKAGE_PREFIX_assimp)

if(ASSIMP_PREFIX)
    find_library(
        ASSIMP_ZLIB_LIBRARY
        NAMES zlibstatic zlib z
        HINTS "${ASSIMP_PREFIX}/lib"
        NO_DEFAULT_PATH
    )

    if(ASSIMP_ZLIB_LIBRARY)
        set(ASSIMP_ZLIB_TARGET "${ASSIMP_ZLIB_LIBRARY}")
    endif()
endif()

# Shader compilation (glslc from the Vulkan SDK selected by LibraryLoader)

# LibraryLoader stores the resolved package root in LOADER_PACKAGE_PREFIX_<name>.
get_property(VULKAN_SDK_ROOT GLOBAL PROPERTY LOADER_PACKAGE_PREFIX_vulkan)

if(NOT VULKAN_SDK_ROOT AND DEFINED ENV{VULKAN_SDK})
    set(VULKAN_SDK_ROOT "$ENV{VULKAN_SDK}")
endif()

find_program(
    GLSLC_EXECUTABLE
    NAMES glslc
    HINTS "${VULKAN_SDK_ROOT}/Bin" "${VULKAN_SDK_ROOT}/bin"
    DOC "glslc from the Vulkan SDK"
)

if(NOT GLSLC_EXECUTABLE)
    message(FATAL_ERROR "glslc was not found in the Vulkan SDK (${VULKAN_SDK_ROOT}) or PATH")
endif()

set(SHADER_SOURCE_DIR "${PROJECT_SOURCE_DIR}/assets/shaders/src")
set(SHADER_OUTPUT_DIR "${PROJECT_SOURCE_DIR}/assets/shaders")
set(SHADER_SOURCES
    mesh.vert
    mesh.frag
    flat.frag
    oit_composite.vert
    oit_composite.frag
    rt.comp
    rt_composite.frag
    skybox.vert
    skybox_composite.frag
    skybox_cubemap.frag
    skybox_solid.frag
    ui_rect.vert
    ui_rect.frag
)

set(SHADER_OUTPUTS "")

foreach(SHADER IN LISTS SHADER_SOURCES)
    set(SHADER_OUTPUT "${SHADER_OUTPUT_DIR}/${SHADER}.spv")

    add_custom_command(
        OUTPUT "${SHADER_OUTPUT}"
        COMMAND "${GLSLC_EXECUTABLE}" --target-env=vulkan1.0
            "${SHADER_SOURCE_DIR}/${SHADER}"
            -o "${SHADER_OUTPUT}"
        DEPENDS "${SHADER_SOURCE_DIR}/${SHADER}" "${GLSLC_EXECUTABLE}"
        COMMENT "Compiling shader ${SHADER}"
        VERBATIM
    )

    list(APPEND SHADER_OUTPUTS "${SHADER_OUTPUT}")
endforeach()

set(SHADER_RT_HW_OUTPUT "${SHADER_OUTPUT_DIR}/rt_hw.comp.spv")
add_custom_command(
    OUTPUT "${SHADER_RT_HW_OUTPUT}"
    COMMAND "${GLSLC_EXECUTABLE}" --target-env=vulkan1.2
        -DENGINEG_HARDWARE_RAY_TRACING=1
        "${SHADER_SOURCE_DIR}/rt.comp"
        -o "${SHADER_RT_HW_OUTPUT}"
    DEPENDS "${SHADER_SOURCE_DIR}/rt.comp" "${GLSLC_EXECUTABLE}"
    COMMENT "Compiling shader rt.comp (hardware ray tracing variant)"
    VERBATIM
)
list(APPEND SHADER_OUTPUTS "${SHADER_RT_HW_OUTPUT}")

set(SHADER_OIT_OUTPUT "${SHADER_OUTPUT_DIR}/mesh_oit.frag.spv")

add_custom_command(
    OUTPUT "${SHADER_OIT_OUTPUT}"
    COMMAND "${GLSLC_EXECUTABLE}" --target-env=vulkan1.0 -DOIT=1
        "${SHADER_SOURCE_DIR}/mesh.frag"
        -o "${SHADER_OIT_OUTPUT}"
    DEPENDS "${SHADER_SOURCE_DIR}/mesh.frag" "${GLSLC_EXECUTABLE}"
    COMMENT "Compiling shader mesh.frag (OIT variant)"
    VERBATIM
)

list(APPEND SHADER_OUTPUTS "${SHADER_OIT_OUTPUT}")

set(SHADER_SKIN_OUTPUT "${SHADER_OUTPUT_DIR}/mesh_skin.vert.spv")

add_custom_command(
    OUTPUT "${SHADER_SKIN_OUTPUT}"
    COMMAND "${GLSLC_EXECUTABLE}" --target-env=vulkan1.0 -DSKINNING=1
        "${SHADER_SOURCE_DIR}/mesh.vert"
        -o "${SHADER_SKIN_OUTPUT}"
    DEPENDS "${SHADER_SOURCE_DIR}/mesh.vert" "${GLSLC_EXECUTABLE}"
    COMMENT "Compiling shader mesh.vert (skinning variant)"
    VERBATIM
)

list(APPEND SHADER_OUTPUTS "${SHADER_SKIN_OUTPUT}")

add_custom_target(shaders ALL DEPENDS ${SHADER_OUTPUTS})

include_directories("${PROJECT_SOURCE_DIR}/src")

add_library(engineg_platform STATIC)
target_sources(engineg_platform PRIVATE
    platform/PlatformDialogs.cpp
    platform/ProcessRunner.cpp
    platform/RuntimeLibrary.cpp
)
if(WIN32)
    target_sources(engineg_platform PRIVATE
        platform/EngineGPlatformWindows.cpp
    )
else()
    target_sources(engineg_platform PRIVATE
        platform/EngineGPlatformPosix.cpp
    )
    target_link_libraries(engineg_platform PUBLIC ${CMAKE_DL_LIBS})
endif()
target_link_libraries(engineg_platform PUBLIC
    portable-file-dialogs::portable-file-dialogs
    reproc::reproc
    reproc::reproc++
    dylib::dylib
)
target_include_directories(engineg_platform PUBLIC "${PROJECT_SOURCE_DIR}")
target_compile_features(engineg_platform PUBLIC cxx_std_17)

add_executable(test
    src/test/main.cpp
    src/test/scripts/CameraOrbit.cpp
    src/test/scripts/CameraInitScript.cpp
    src/test/scripts/PointLightInitScript.cpp
    src/test/scripts/DirectionalLightInitScript.cpp
    src/test/scripts/ModelInitScript.cpp
    src/test/scripts/CanvasInitScript.cpp
    src/test/scripts/PanelInitScript.cpp
    src/test/scripts/RootInitScript.cpp
    src/test/scripts/ToggleRendererBehavior.cpp
    src/test/scripts/LogicFpsBehavior.cpp
    src/test/scripts/RenderTimeBehavior.cpp
)
add_dependencies(test shaders)
target_include_directories(test PRIVATE "${PROJECT_SOURCE_DIR}/src/test/scripts")

add_executable(animation_demo
    src/test/animation_demo.cpp
    src/test/scripts/ArmSwingBehavior.cpp
)
add_dependencies(animation_demo shaders)
target_include_directories(animation_demo PRIVATE "${PROJECT_SOURCE_DIR}/src/test/scripts")
target_link_libraries(
    animation_demo PRIVATE
    engineg
    glm::glm
    Threads::Threads
)
copy_package_dlls(animation_demo)
apply_warnings(animation_demo)
install_layout(animation_demo)

add_executable(animation_tests
    src/test/animation_tests.cpp
)
target_link_libraries(
    animation_tests PRIVATE
    engineg
    glm::glm
    Threads::Threads
)
copy_package_dlls(animation_tests)
apply_warnings(animation_tests)
install_layout(animation_tests)

add_library(engineg SHARED
    src/engine/Engine.cpp
    src/engine/animation/AnimationRuntime.cpp
    src/engine/objects/BasicObject.cpp
    src/engine/objects/BasicObject2D.cpp
    src/engine/objects/EgmModel.cpp
    src/engine/objects/ModelLoader.cpp
    src/engine/objects/properties/AnimatorProp.cpp
    src/engine/objects/properties/Mesh.cpp
)
set_target_properties(engineg PROPERTIES PREFIX "")

# MinGW's GNU ld auto-exports globals from linked static archives. With
# STATIC_RUNTIME=ON this leaks libgcc_eh's unwinder symbols (for example
# _Unwind_Resume) into engineg.dll and libengineg.dll.a, so consumers that also
# link the static unwinder fail with duplicate definitions on newer toolchains.
# CMake's MinGW Makefiles generator wraps engineg's own objects in objects.a;
# --exclude-libs,ALL would exclude those too and hide engineg's API, so exclude
# only the runtime archive that leaks the unwinder symbols.
if(MINGW)
    target_link_options(engineg PRIVATE -Wl,--exclude-libs,libgcc_eh.a)
endif()

link_packages(
    engineg PRIVATE
    icu glm glfw vulkan cgltf ufbx assimp stb zlib nlohmann_json
)
# Engine.hpp exposes EngineRenderContext, whose fields use Vulkan types.
target_link_libraries(engineg PUBLIC vulkan::vulkan)

if(ASSIMP_ZLIB_TARGET)
    target_link_libraries(engineg PRIVATE "${ASSIMP_ZLIB_TARGET}")
endif()
copy_package_dlls(engineg)
apply_warnings(engineg)
install_layout(engineg)

add_library(engineg_editor_data STATIC
    src/editor/build/GamePackager.cpp
    src/editor/codegen/CodeGenerator.cpp
    src/editor/pipeline/PipelineModel.cpp
    src/editor/project/ProjectData.cpp
    src/editor/project/ProjectJson.cpp
    src/editor/project/ProjectSession.cpp
    src/editor/project/ProjectValidation.cpp
)
target_include_directories(engineg_editor_data PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(
    engineg_editor_data PUBLIC
    nlohmann_json::nlohmann_json
    engineg_platform
)
apply_warnings(engineg_editor_data)

find_package(Threads REQUIRED)

target_link_libraries(
    test PRIVATE
    engineg
    glm::glm
    Threads::Threads
)
copy_package_dlls(test)
apply_warnings(test)
install_layout(test)

add_executable(editor_data_tests
    src/test/editor_data_tests.cpp
)
target_link_libraries(
    editor_data_tests PRIVATE
    engineg_editor_data
)
target_compile_definitions(
    editor_data_tests PRIVATE
    ENGINEG_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)
copy_package_dlls(editor_data_tests)
apply_warnings(editor_data_tests)
install_layout(editor_data_tests)

if(ENGINEG_BUILD_EDITOR)
    get_property(IMGUI_BACKEND_DIR GLOBAL PROPERTY LOADER_PACKAGE_SOURCE_DIR_imgui)
    if(NOT IMGUI_BACKEND_DIR OR NOT IS_DIRECTORY "${IMGUI_BACKEND_DIR}")
        message(FATAL_ERROR
            "engineg_editor: the imgui package did not provide its backend sources")
    endif()

    find_program(ENGINEG_EDITOR_CMAKE_EXECUTABLE NAMES cmake)
    if(NOT ENGINEG_EDITOR_CMAKE_EXECUTABLE)
        set(ENGINEG_EDITOR_CMAKE_EXECUTABLE "cmake")
    endif()
    get_filename_component(
        ENGINEG_EDITOR_TOOLCHAIN_DIR
        "${CMAKE_CXX_COMPILER}"
        DIRECTORY
    )

    add_executable(engineg_editor
        src/editor/Editor.cpp
        src/editor/main.cpp
        src/editor/build/EditorBuild.cpp
        src/editor/codegen/EditorCodegen.cpp
        src/editor/panels/GamePanel.cpp
        src/editor/panels/FileBrowserPanel.cpp
        src/editor/panels/InspectorPanel.cpp
        src/editor/panels/Layout2DPanel.cpp
        src/editor/panels/Modals.cpp
        src/editor/panels/ObjectsPanel.cpp
        src/editor/panels/PipelineGraphPanel.cpp
        src/editor/panels/PreferencesPanel.cpp
        src/editor/panels/ProjectPanel.cpp
        src/editor/panels/ScenePanel.cpp
        src/editor/panels/ScriptsPanel.cpp
        src/editor/project/ProjectFileRename.cpp
        src/editor/preview/EditorPreview.cpp
        src/editor/preview/GamePreviewWorld.cpp
        src/editor/preview/PreviewWorld.cpp
        src/editor/runtime/EditorRuntime.cpp
        src/editor/scripts/ScriptCatalog.cpp
        "${IMGUI_BACKEND_DIR}/imgui_impl_glfw.cpp"
        "${IMGUI_BACKEND_DIR}/imgui_impl_vulkan.cpp"
    )
    add_dependencies(engineg_editor shaders)
    target_include_directories(
        engineg_editor PRIVATE
        "${PROJECT_SOURCE_DIR}/src"
        "${PROJECT_SOURCE_DIR}/src/editor"
        "${IMGUI_BACKEND_DIR}"
    )
    target_compile_definitions(
        engineg_editor PRIVATE
        ENGINEG_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
        ENGINEG_CMAKE_EXECUTABLE="${ENGINEG_EDITOR_CMAKE_EXECUTABLE}"
        ENGINEG_TOOLCHAIN_DIR="${ENGINEG_EDITOR_TOOLCHAIN_DIR}"
        ENGINEG_CMAKE_GENERATOR="${CMAKE_GENERATOR}"
    )
    target_link_libraries(
        engineg_editor PRIVATE
        engineg_editor_data
        engineg_platform
        engineg
        glm::glm
        imgui::imgui
        glfw::glfw
        vulkan::vulkan
        Threads::Threads
    )
    copy_package_dlls(engineg_editor)
    apply_warnings(engineg_editor)
    install_layout(engineg_editor)
endif()
