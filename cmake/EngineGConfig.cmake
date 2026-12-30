# Development EngineG package for generated editor projects.
#
# This config points at the current repository checkout so Generator ->
# Build works before the distributable SDK packager exists. The public
# interface mirrors the planned installed EngineGConfig.cmake:
#   find_package(EngineG CONFIG REQUIRED)
#   engineg_add_project(Demo)

get_filename_component(_ENGINEG_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

find_package(Threads REQUIRED)

if(DEFINED ENV{VULKAN_SDK} AND EXISTS "$ENV{VULKAN_SDK}/Include/vulkan/vulkan.h")
    set(_ENGINEG_VULKAN_INCLUDE "$ENV{VULKAN_SDK}/Include")
elseif(DEFINED ENV{VULKAN_SDK} AND EXISTS "$ENV{VULKAN_SDK}/include/vulkan/vulkan.h")
    set(_ENGINEG_VULKAN_INCLUDE "$ENV{VULKAN_SDK}/include")
else()
    find_package(Vulkan REQUIRED)
    set(_ENGINEG_VULKAN_INCLUDE "${Vulkan_INCLUDE_DIRS}")
endif()

if(NOT TARGET EngineG::engineg)
    find_library(
        _ENGINEG_LIBRARY
        NAMES engineg
        HINTS "${_ENGINEG_ROOT}/bin"
        NO_DEFAULT_PATH
    )
    if(NOT _ENGINEG_LIBRARY)
        message(FATAL_ERROR
            "EngineG runtime library was not found in ${_ENGINEG_ROOT}/bin")
    endif()
    add_library(EngineG::engineg INTERFACE IMPORTED GLOBAL)
    set_target_properties(EngineG::engineg PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES
            "${_ENGINEG_ROOT}/src;${_ENGINEG_VULKAN_INCLUDE}"
        INTERFACE_LINK_LIBRARIES
            "${_ENGINEG_LIBRARY}"
    )
    if(MINGW)
        # engineg.dll is built with the static MinGW C++ runtime and
        # auto-exports some of its inline/template symbols. Consumers also
        # link that runtime statically, so permit the duplicate definitions.
        set_property(TARGET EngineG::engineg APPEND PROPERTY
            INTERFACE_LINK_OPTIONS "-Wl,--allow-multiple-definition")
    endif()
endif()

function(engineg_copy_runtime target)
    if(WIN32)
        file(GLOB _engineg_runtime_libs "${_ENGINEG_ROOT}/bin/*.dll")
    else()
        file(GLOB _engineg_runtime_libs
            "${_ENGINEG_ROOT}/bin/*${CMAKE_SHARED_LIBRARY_SUFFIX}*")
    endif()
    # Use per-DLL output rules so an unchanged DLL is never touched by a
    # project build. POST_BUILD copy_if_different commands still run for every
    # DLL whenever the executable or preview runtime is linked, which fails on
    # locked files such as a DLL held by a running game even when it did not
    # change.
    set(_engineg_bin_dir "${CMAKE_CURRENT_SOURCE_DIR}/Bin")
    string(SHA1 _engineg_copy_hash "${CMAKE_CURRENT_SOURCE_DIR}")
    set(_engineg_copy_target "engineg_runtime_files_${_engineg_copy_hash}")
    if(NOT TARGET ${_engineg_copy_target})
        set(_engineg_runtime_outputs)
        foreach(_engineg_lib IN LISTS _engineg_runtime_libs)
            get_filename_component(
                _engineg_lib_name
                "${_engineg_lib}"
                NAME
            )
            set(_engineg_runtime_dest
                "${_engineg_bin_dir}/${_engineg_lib_name}"
            )
            add_custom_command(
                OUTPUT "${_engineg_runtime_dest}"
                COMMAND "${CMAKE_COMMAND}" -E make_directory
                    "${_engineg_bin_dir}"
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "${_engineg_lib}" "${_engineg_runtime_dest}"
                DEPENDS "${_engineg_lib}"
                COMMENT "Copying ${_engineg_lib_name} to the project Bin directory"
                VERBATIM
            )
            list(APPEND _engineg_runtime_outputs "${_engineg_runtime_dest}")
        endforeach()
        add_custom_target(
            ${_engineg_copy_target}
            DEPENDS ${_engineg_runtime_outputs}
        )
    endif()
    add_dependencies(${target} ${_engineg_copy_target})
endfunction()

function(engineg_add_project target)
    file(GLOB_RECURSE _engineg_sources CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/Generated/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/Scripts/*.cpp"
    )

    add_executable(${target} ${_engineg_sources})
    target_include_directories(${target} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/Generated"
        "${CMAKE_CURRENT_SOURCE_DIR}/Scripts"
    )
    target_link_libraries(${target} PRIVATE
        EngineG::engineg
        Threads::Threads
    )
    target_compile_features(${target} PRIVATE cxx_std_17)
    set_target_properties(${target} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/Bin"
    )
    engineg_copy_runtime(${target})

    # In-editor Game preview runtime. This module contains the generated
    # classes and scripts (without main.cpp) plus a tiny C ABI bridge, so the
    # editor can create the real EngineState in-process.
    set(_engineg_runtime_sources ${_engineg_sources})
    list(FILTER _engineg_runtime_sources EXCLUDE REGEX
        "/Generated/main\\.cpp$"
    )
    list(APPEND _engineg_runtime_sources
        "${_ENGINEG_ROOT}/cmake/EngineGRuntimeModule.cpp"
    )
    add_library(${target}Runtime SHARED ${_engineg_runtime_sources})
    target_include_directories(${target}Runtime PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/Generated"
        "${CMAKE_CURRENT_SOURCE_DIR}/Scripts"
    )
    target_link_libraries(${target}Runtime PRIVATE
        EngineG::engineg
        Threads::Threads
    )
    target_compile_features(${target}Runtime PRIVATE cxx_std_17)
    set_target_properties(${target}Runtime PROPERTIES
        PREFIX ""
        OUTPUT_NAME "${target}Runtime"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/Bin"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/Bin"
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/Bin"
    )

    foreach(_config Debug Release RelWithDebInfo MinSizeRel)
        set_target_properties(${target} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY_${_config}
                "${CMAKE_CURRENT_SOURCE_DIR}/Bin"
        )
        set_target_properties(${target}Runtime PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY_${_config}
                "${CMAKE_CURRENT_SOURCE_DIR}/Bin"
            LIBRARY_OUTPUT_DIRECTORY_${_config}
                "${CMAKE_CURRENT_SOURCE_DIR}/Bin"
            ARCHIVE_OUTPUT_DIRECTORY_${_config}
                "${CMAKE_CURRENT_SOURCE_DIR}/Bin"
        )
    endforeach()

    if(UNIX)
        if(APPLE)
            set(_engineg_rpath "@loader_path")
        else()
            set(_engineg_rpath "$ORIGIN")
        endif()
        set_target_properties(${target} PROPERTIES
            BUILD_RPATH "${_engineg_rpath}"
            INSTALL_RPATH "${_engineg_rpath}"
        )
        set_target_properties(${target}Runtime PROPERTIES
            BUILD_RPATH "${_engineg_rpath}"
            INSTALL_RPATH "${_engineg_rpath}"
        )
    endif()

    engineg_copy_runtime(${target}Runtime)
endfunction()
