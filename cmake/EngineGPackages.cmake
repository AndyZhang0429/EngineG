# Third-party packages loaded through LibraryLoader.

include_guard(GLOBAL)

# Load every package the engine needs and apply package-specific fixes.
function(engineg_load_packages)
    # Graphics libraries.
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
    # Audio backend (OpenAL Soft, built statically) and PCM decoding
    # (miniaudio header-only; the runtime defines MINIAUDIO_IMPLEMENTATION).
    load_package(openal 1.24 NONE)
    load_package(miniaudio NONE NONE)
    # Video decoding (libavformat/libavcodec/libswscale) and SVG rasterization
    # (librsvg + Cairo) are cross-platform through LibraryLoader packages.
    load_package(ffmpeg NONE NONE)
    load_package(librsvg 2.50 NONE)
    # Cross-platform native helpers used by the platform layer.
    load_package(portable-file-dialogs NONE NONE)
    load_package(reproc NONE NONE)
    load_package(dylib NONE NONE)
    # Editor UI. The application compiles the GLFW/Vulkan backend sources it uses.
    if(ENGINEG_BUILD_EDITOR)
        load_package(imgui NONE NONE)
    endif()

    if(WIN32 AND TARGET reproc::reproc)
        # reproc uses Winsock on Windows; its imported target does not declare it.
        set_property(TARGET reproc::reproc APPEND PROPERTY
            INTERFACE_LINK_LIBRARIES ws2_32)
    endif()
endfunction()

# Find the zlib archive bundled by the Assimp package. Assimp builds zlib
# internally but does not expose it through its imported target, so the engine
# links the bundled archive explicitly.
function(engineg_find_assimp_zlib out_var)
    set(_library "")
    get_property(_prefix GLOBAL PROPERTY LOADER_PACKAGE_PREFIX_assimp)
    if(_prefix)
        find_library(
            ASSIMP_ZLIB_LIBRARY
            NAMES zlibstatic zlib z
            HINTS "${_prefix}/lib"
            NO_DEFAULT_PATH
        )
        if(ASSIMP_ZLIB_LIBRARY)
            set(_library "${ASSIMP_ZLIB_LIBRARY}")
        endif()
    endif()
    set(${out_var} "${_library}" PARENT_SCOPE)
endfunction()
