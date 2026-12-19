# Entry point for EngineG's internal CMake modules.
#
# Usage from the top-level CMakeLists.txt:
#   include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/EngineG.cmake")

include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/EngineGCommon.cmake")

# LibraryLoader provides load_package(), link_packages(), copy_package_dlls(),
# apply_warnings() and install_layout().
include("${CMAKE_CURRENT_LIST_DIR}/../external/libraryloader/cmake/LibraryLoader.cmake")

include("${CMAKE_CURRENT_LIST_DIR}/EngineGPackages.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/EngineGShaders.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/EngineGTargets.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/EngineGEditor.cmake")
