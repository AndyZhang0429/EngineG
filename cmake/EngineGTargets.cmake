# EngineG targets.

include_guard(GLOBAL)

# Platform abstraction layer (dialogs, process runner, dynamic libraries).
function(engineg_add_platform)
    add_library(engineg_platform STATIC
        "${PROJECT_SOURCE_DIR}/platform/PlatformDialogs.cpp"
        "${PROJECT_SOURCE_DIR}/platform/ProcessRunner.cpp"
        "${PROJECT_SOURCE_DIR}/platform/RuntimeLibrary.cpp"
    )
    if(WIN32)
        target_sources(engineg_platform PRIVATE
            "${PROJECT_SOURCE_DIR}/platform/EngineGPlatformWindows.cpp"
        )
    else()
        target_sources(engineg_platform PRIVATE
            "${PROJECT_SOURCE_DIR}/platform/EngineGPlatformPosix.cpp"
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
endfunction()

# Core runtime library.
function(engineg_add_engine)
    add_library(engineg SHARED
        "${PROJECT_SOURCE_DIR}/src/engine/Engine.cpp"
        "${PROJECT_SOURCE_DIR}/src/engine/animation/AnimationRuntime.cpp"
        "${PROJECT_SOURCE_DIR}/src/engine/audio/AudioAcoustics.cpp"
    "${PROJECT_SOURCE_DIR}/src/engine/audio/AudioGraph.cpp"
    "${PROJECT_SOURCE_DIR}/src/engine/audio/AudioGraphMixer.cpp"
        "${PROJECT_SOURCE_DIR}/src/engine/audio/AudioPipeline.cpp"
        "${PROJECT_SOURCE_DIR}/src/engine/audio/AudioSystem.cpp"
        "${PROJECT_SOURCE_DIR}/src/engine/objects/BasicObject.cpp"
        "${PROJECT_SOURCE_DIR}/src/engine/objects/BasicObject2D.cpp"
        "${PROJECT_SOURCE_DIR}/src/engine/objects/EgmModel.cpp"
        "${PROJECT_SOURCE_DIR}/src/engine/objects/ModelLoader.cpp"
        "${PROJECT_SOURCE_DIR}/src/engine/objects/properties/AnimatorProp.cpp"
        "${PROJECT_SOURCE_DIR}/src/engine/objects/properties/AudioEmitterProp.cpp"
        "${PROJECT_SOURCE_DIR}/src/engine/objects/properties/AudioSource2DProp.cpp"
        "${PROJECT_SOURCE_DIR}/src/engine/objects/properties/Mesh.cpp"
        "${PROJECT_SOURCE_DIR}/src/engine/objects/properties/ParticleSystemProp.cpp"
        "${PROJECT_SOURCE_DIR}/src/engine/objects/properties/ParticleSystem2DProp.cpp"
        "${PROJECT_SOURCE_DIR}/src/engine/objects/properties/SvgRasterizer.cpp"
        "${PROJECT_SOURCE_DIR}/src/engine/text/TextSystem.cpp"
        "${PROJECT_SOURCE_DIR}/src/engine/objects/properties/VideoProp.cpp"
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
        icu glm glfw vulkan cgltf ufbx assimp stb zlib nlohmann_json openal miniaudio
        ffmpeg librsvg
    )
    # Engine.hpp exposes EngineRenderContext, whose fields use Vulkan types.
    target_link_libraries(engineg PUBLIC vulkan::vulkan)

    engineg_find_assimp_zlib(_assimp_zlib)
    if(_assimp_zlib)
        target_link_libraries(engineg PRIVATE "${_assimp_zlib}")
    endif()

    engineg_finalize_target(engineg)
endfunction()

# Editor project data layer (no ImGui dependency).
function(engineg_add_editor_data)
    add_library(engineg_editor_data STATIC
        "${PROJECT_SOURCE_DIR}/src/editor/build/GamePackager.cpp"
        "${PROJECT_SOURCE_DIR}/src/editor/codegen/CodeGenerator.cpp"
        "${PROJECT_SOURCE_DIR}/src/editor/pipeline/PipelineModel.cpp"
        "${PROJECT_SOURCE_DIR}/src/editor/project/ProjectData.cpp"
        "${PROJECT_SOURCE_DIR}/src/editor/project/ProjectJson.cpp"
        "${PROJECT_SOURCE_DIR}/src/editor/project/ProjectSession.cpp"
        "${PROJECT_SOURCE_DIR}/src/editor/project/ProjectValidation.cpp"
        "${PROJECT_SOURCE_DIR}/src/editor/Strings.cpp"
        "${PROJECT_SOURCE_DIR}/src/engine/audio/AudioPipeline.cpp"
    )
    target_include_directories(engineg_editor_data PUBLIC "${PROJECT_SOURCE_DIR}/src")
    target_compile_definitions(engineg_editor_data PRIVATE
        ENGINEG_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    )
    target_link_libraries(engineg_editor_data PUBLIC
        nlohmann_json::nlohmann_json
        engineg_platform
    )
    apply_warnings(engineg_editor_data)
endfunction()

# Optional windowed sample/demo executable (off by default).
function(engineg_add_sample_targets)
    if(NOT ENGINEG_BUILD_SAMPLES)
        return()
    endif()

    engineg_add_executable(engineg_samples
        SOURCES
            "${PROJECT_SOURCE_DIR}/src/test/main.cpp"
            "${PROJECT_SOURCE_DIR}/src/test/scripts/ArmSwingBehavior.cpp"
            "${PROJECT_SOURCE_DIR}/src/test/scripts/CameraOrbit.cpp"
            "${PROJECT_SOURCE_DIR}/src/test/scripts/CameraInitScript.cpp"
            "${PROJECT_SOURCE_DIR}/src/test/scripts/PointLightInitScript.cpp"
            "${PROJECT_SOURCE_DIR}/src/test/scripts/DirectionalLightInitScript.cpp"
            "${PROJECT_SOURCE_DIR}/src/test/scripts/ModelInitScript.cpp"
            "${PROJECT_SOURCE_DIR}/src/test/scripts/CanvasInitScript.cpp"
            "${PROJECT_SOURCE_DIR}/src/test/scripts/PanelInitScript.cpp"
            "${PROJECT_SOURCE_DIR}/src/test/scripts/RootInitScript.cpp"
            "${PROJECT_SOURCE_DIR}/src/test/scripts/ToggleRendererBehavior.cpp"
            "${PROJECT_SOURCE_DIR}/src/test/scripts/LogicFpsBehavior.cpp"
            "${PROJECT_SOURCE_DIR}/src/test/scripts/RenderTimeBehavior.cpp"
        INCLUDES "${PROJECT_SOURCE_DIR}/src/test/scripts"
        LINK engineg glm::glm Threads::Threads
        SHADERS
    )
endfunction()

# Headless tests, registered with CTest. They stay separate executables
# because editor_data_tests intentionally links engineg_editor_data without
# pulling in the engine, Vulkan, GLFW, or ImGui dependencies.
function(engineg_add_test_targets)
    if(NOT ENGINEG_BUILD_TESTS)
        return()
    endif()

    engineg_add_executable(animation_tests
        SOURCES "${PROJECT_SOURCE_DIR}/src/test/animation_tests.cpp"
        LINK engineg glm::glm Threads::Threads
    )
    add_test(
        NAME animation_tests
        COMMAND animation_tests
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    )

    engineg_add_executable(audio_tests
        SOURCES "${PROJECT_SOURCE_DIR}/src/test/audio_tests.cpp"
        LINK engineg Threads::Threads
    )
    add_test(
        NAME audio_tests
        COMMAND audio_tests
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    )

    engineg_add_executable(particle_tests
        SOURCES "${PROJECT_SOURCE_DIR}/src/test/particle_tests.cpp"
        LINK engineg
    )
    add_test(
        NAME particle_tests
        COMMAND particle_tests
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    )

    engineg_add_executable(svg_tests
        SOURCES "${PROJECT_SOURCE_DIR}/src/test/svg_tests.cpp"
        LINK engineg
    )
    add_test(
        NAME svg_tests
        COMMAND svg_tests
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    )

    engineg_add_executable(text_tests
        SOURCES "${PROJECT_SOURCE_DIR}/src/test/text_tests.cpp"
        LINK engineg
    )
    add_test(
        NAME text_tests
        COMMAND text_tests
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    )

    engineg_add_executable(editor_data_tests
        SOURCES "${PROJECT_SOURCE_DIR}/src/test/editor_data_tests.cpp"
        LINK engineg_editor_data
        DEFINES ENGINEG_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    )
    add_test(
        NAME editor_data_tests
        COMMAND editor_data_tests
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    )
endfunction()
