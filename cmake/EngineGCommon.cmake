# Project-wide default settings and shared target helpers.

include_guard(GLOBAL)

# The editor uses DockSpace, which lives in Dear ImGui's docking branch.
set(IMGUI_DOCKING ON CACHE BOOL "Use the ImGui docking branch" FORCE)
option(ENGINEG_BUILD_EDITOR "Build the EngineG editor (uses the imgui package)" ON)
option(ENGINEG_BUILD_SAMPLES "Build EngineG sample/demo executables" OFF)
option(ENGINEG_BUILD_TESTS "Build EngineG test executables and register them with CTest" OFF)

# Apply the project-wide compiler and output-directory settings.
# Call once, after project().
function(engineg_configure_project)
    set(CMAKE_CXX_STANDARD 17 PARENT_SCOPE)
    set(CMAKE_CXX_STANDARD_REQUIRED ON PARENT_SCOPE)
    set(CMAKE_CXX_EXTENSIONS OFF PARENT_SCOPE)

    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/bin/" PARENT_SCOPE)
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/bin/" PARENT_SCOPE)
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/bin/" PARENT_SCOPE)

    include_directories("${PROJECT_SOURCE_DIR}/src")
    find_package(Threads REQUIRED)
endfunction()

# Common runtime packaging steps for a target.
#   engineg_finalize_target(<target> [SHADERS])
function(engineg_finalize_target target)
    cmake_parse_arguments(ARG "SHADERS" "" "" ${ARGN})
    if(NOT TARGET "${target}")
        message(FATAL_ERROR "engineg_finalize_target(${target}): target does not exist")
    endif()

    if(ARG_SHADERS)
        add_dependencies("${target}" shaders)
    endif()
    copy_package_dlls("${target}")
    apply_warnings("${target}")
    install_layout("${target}")
endfunction()

# Add an EngineG executable with the standard runtime packaging.
#   engineg_add_executable(<target>
#       SOURCES <sources...>
#       [INCLUDES <dirs...>]
#       [DEFINES <defs...>]
#       [LINK <targets...>]
#       [SHADERS])
function(engineg_add_executable target)
    cmake_parse_arguments(ARG "SHADERS" "" "SOURCES;INCLUDES;DEFINES;LINK" ${ARGN})
    if(ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR
            "engineg_add_executable(${target}): unknown arguments: ${ARG_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT ARG_SOURCES)
        message(FATAL_ERROR "engineg_add_executable(${target}): SOURCES is required")
    endif()

    add_executable("${target}" ${ARG_SOURCES})
    if(ARG_INCLUDES)
        target_include_directories("${target}" PRIVATE ${ARG_INCLUDES})
    endif()
    if(ARG_DEFINES)
        target_compile_definitions("${target}" PRIVATE ${ARG_DEFINES})
    endif()
    if(ARG_LINK)
        target_link_libraries("${target}" PRIVATE ${ARG_LINK})
    endif()

    if(ARG_SHADERS)
        engineg_finalize_target("${target}" SHADERS)
    else()
        engineg_finalize_target("${target}")
    endif()
endfunction()
