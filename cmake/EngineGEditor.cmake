# Editor application target.

include_guard(GLOBAL)

# Add the EngineG editor when ENGINEG_BUILD_EDITOR is enabled.
function(engineg_add_editor)
    if(NOT ENGINEG_BUILD_EDITOR)
        return()
    endif()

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

    engineg_add_executable(engineg_editor
        SOURCES
            "${PROJECT_SOURCE_DIR}/src/editor/Editor.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/main.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/build/EditorBuild.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/codegen/EditorCodegen.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/panels/GamePanel.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/panels/FileBrowserPanel.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/panels/InspectorPanel.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/panels/Layout2DPanel.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/panels/Modals.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/panels/ObjectsPanel.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/panels/AudioPanel.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/panels/AudioPipelineGraphPanel.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/panels/PipelineGraphPanel.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/panels/PreferencesPanel.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/panels/ProjectPanel.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/panels/ScenePanel.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/panels/ScriptsPanel.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/project/ProjectFileRename.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/preview/EditorPreview.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/preview/GamePreviewWorld.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/preview/PreviewWorld.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/runtime/EditorRuntime.cpp"
            "${PROJECT_SOURCE_DIR}/src/editor/scripts/ScriptCatalog.cpp"
            "${IMGUI_BACKEND_DIR}/imgui_impl_glfw.cpp"
            "${IMGUI_BACKEND_DIR}/imgui_impl_vulkan.cpp"
        INCLUDES
            "${PROJECT_SOURCE_DIR}/src"
            "${PROJECT_SOURCE_DIR}/src/editor"
            "${IMGUI_BACKEND_DIR}"
        DEFINES
            ENGINEG_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
            ENGINEG_CMAKE_EXECUTABLE="${ENGINEG_EDITOR_CMAKE_EXECUTABLE}"
            ENGINEG_TOOLCHAIN_DIR="${ENGINEG_EDITOR_TOOLCHAIN_DIR}"
            ENGINEG_CMAKE_GENERATOR="${CMAKE_GENERATOR}"
        LINK
            engineg_editor_data
            engineg_platform
            engineg
            glm::glm
            imgui::imgui
            glfw::glfw
            vulkan::vulkan
            Threads::Threads
        SHADERS
    )
endfunction()
