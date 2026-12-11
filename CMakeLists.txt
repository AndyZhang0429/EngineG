cmake_minimum_required(VERSION 3.20)
project(EngineG VERSION 0.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_BINARY_DIR "${CMAKE_CURRENT_LIST_DIR}/bin/")

include("${CMAKE_CURRENT_LIST_DIR}/external/LibraryLoader/cmake/LibraryLoader.cmake")
  
# Graphics libraries

load_package(vulkan NONE NONE)
load_package(glfw 3.4 NONE)
load_package(glm 1.0 NONE)
load_package(icu 78 NONE)

add_executable(main src/main.cpp)
add_library(engineg src/engine/Engine.cpp)

link_packages(
    engineg PRIVATE
    icu glm glfw vulkan
)
copy_package_dlls(engineg)
apply_warnings(engineg)
install_layout(engineg)

target_link_libraries(
    main PRIVATE
    engineg
)
copy_package_dlls(main)
apply_warnings(main)
install_layout(main)
