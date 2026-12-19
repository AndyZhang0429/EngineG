# Shader compilation with glslc from the Vulkan SDK selected by LibraryLoader.

include_guard(GLOBAL)

# Add one glslc custom command.
#   engineg_add_shader(<glslc> <source> <output>
#       [TARGET_ENV <vulkan1.0|vulkan1.2>]
#       [DEFINES <name[=value]>...]
#       [VARIANT <description>])
function(engineg_add_shader glslc source output)
    cmake_parse_arguments(ARG "" "TARGET_ENV;VARIANT" "DEFINES" ${ARGN})
    if(ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR
            "engineg_add_shader: unknown arguments: ${ARG_UNPARSED_ARGUMENTS}")
    endif()

    set(_flags "")
    if(ARG_TARGET_ENV)
        list(APPEND _flags "--target-env=${ARG_TARGET_ENV}")
    endif()
    foreach(_define IN LISTS ARG_DEFINES)
        list(APPEND _flags "-D${_define}")
    endforeach()

    get_filename_component(_name "${source}" NAME)
    set(_comment "Compiling shader ${_name}")
    if(ARG_VARIANT)
        string(APPEND _comment " (${ARG_VARIANT})")
    endif()

    add_custom_command(
        OUTPUT "${output}"
        COMMAND "${glslc}" ${_flags} "${source}" -o "${output}"
        DEPENDS "${source}" "${glslc}"
        COMMENT "${_comment}"
        VERBATIM
    )
endfunction()

# Compile every runtime shader into assets/shaders and create the shaders target.
function(engineg_add_shaders)
    # LibraryLoader stores the resolved package root in LOADER_PACKAGE_PREFIX_<name>.
    get_property(_vulkan_sdk_root GLOBAL PROPERTY LOADER_PACKAGE_PREFIX_vulkan)
    if(NOT _vulkan_sdk_root AND DEFINED ENV{VULKAN_SDK})
        set(_vulkan_sdk_root "$ENV{VULKAN_SDK}")
    endif()

    find_program(
        GLSLC_EXECUTABLE
        NAMES glslc
        HINTS "${_vulkan_sdk_root}/Bin" "${_vulkan_sdk_root}/bin"
        DOC "glslc from the Vulkan SDK"
    )
    if(NOT GLSLC_EXECUTABLE)
        message(FATAL_ERROR
            "glslc was not found in the Vulkan SDK (${_vulkan_sdk_root}) or PATH")
    endif()

    set(_source_dir "${PROJECT_SOURCE_DIR}/assets/shaders/src")
    set(_output_dir "${PROJECT_SOURCE_DIR}/assets/shaders")

    set(_shader_names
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

    set(_outputs "")
    foreach(_shader IN LISTS _shader_names)
        set(_output "${_output_dir}/${_shader}.spv")
        engineg_add_shader(
            "${GLSLC_EXECUTABLE}" "${_source_dir}/${_shader}" "${_output}"
            TARGET_ENV vulkan1.0
        )
        list(APPEND _outputs "${_output}")
    endforeach()

    set(_rt_hw_output "${_output_dir}/rt_hw.comp.spv")
    engineg_add_shader(
        "${GLSLC_EXECUTABLE}" "${_source_dir}/rt.comp" "${_rt_hw_output}"
        TARGET_ENV vulkan1.2
        DEFINES ENGINEG_HARDWARE_RAY_TRACING=1
        VARIANT "hardware ray tracing variant"
    )
    list(APPEND _outputs "${_rt_hw_output}")

    set(_oit_output "${_output_dir}/mesh_oit.frag.spv")
    engineg_add_shader(
        "${GLSLC_EXECUTABLE}" "${_source_dir}/mesh.frag" "${_oit_output}"
        TARGET_ENV vulkan1.0
        DEFINES OIT=1
        VARIANT "OIT variant"
    )
    list(APPEND _outputs "${_oit_output}")

    set(_skin_output "${_output_dir}/mesh_skin.vert.spv")
    engineg_add_shader(
        "${GLSLC_EXECUTABLE}" "${_source_dir}/mesh.vert" "${_skin_output}"
        TARGET_ENV vulkan1.0
        DEFINES SKINNING=1
        VARIANT "skinning variant"
    )
    list(APPEND _outputs "${_skin_output}")

    add_custom_target(shaders ALL DEPENDS ${_outputs})
endfunction()
