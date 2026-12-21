cmake_minimum_required(VERSION 3.20)
project(EngineG VERSION 0.0.1 LANGUAGES C CXX)

# Project settings, package loading and target helpers live in cmake/.
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/EngineG.cmake")

engineg_configure_project()
engineg_load_packages()
engineg_add_shaders()

engineg_add_platform()
engineg_add_engine()
engineg_add_editor_data()
engineg_add_sample_targets()
enable_testing()
engineg_add_test_targets()
engineg_add_editor()
