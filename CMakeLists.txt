cmake_minimum_required(VERSION 3.20)
project(EngineG VERSION 0.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/bin/")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/bin/")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/bin/")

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

add_custom_target(shaders ALL DEPENDS ${SHADER_OUTPUTS})

include_directories("${PROJECT_SOURCE_DIR}/src")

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
add_library(engineg SHARED
    src/engine/Engine.cpp
    src/engine/objects/BasicObject.cpp
    src/engine/objects/BasicObject2D.cpp
    src/engine/objects/EgmModel.cpp
    src/engine/objects/ModelLoader.cpp
    src/engine/objects/properties/Mesh.cpp
)
set_target_properties(engineg PROPERTIES PREFIX "")

link_packages(
    engineg PRIVATE
    icu glm glfw vulkan cgltf ufbx assimp stb zlib
)

if(ASSIMP_ZLIB_TARGET)
    target_link_libraries(engineg PRIVATE "${ASSIMP_ZLIB_TARGET}")
endif()
copy_package_dlls(engineg)
apply_warnings(engineg)
install_layout(engineg)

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
