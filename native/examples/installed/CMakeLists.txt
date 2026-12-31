# SPDX-License-Identifier: Apache-2.0
#
# The examples as a program of your own builds them: against an installed SDK
# (an unpacked release archive), through its CMake package.
#
#   cmake -S <sdk>/share/depz/examples -B build -DCMAKE_PREFIX_PATH=<sdk>
#   cmake --build build
#
# The same with pkg-config instead of CMake: Makefile beside this file.
cmake_minimum_required(VERSION 3.16)
project(depz_examples LANGUAGES C CXX)
set(CMAKE_C_STANDARD 99)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(depz REQUIRED CONFIG)
message(STATUS "DEPZ SDK ${depz_VERSION}: ${depz_DIR}")

# The sources: beside this file in an installed SDK (share/depz/examples), one folder
# up in the SDK's source tree (examples/installed).
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/list_cameras.c")
  set(src "${CMAKE_CURRENT_SOURCE_DIR}")
else()
  set(src "${CMAKE_CURRENT_SOURCE_DIR}/..")
endif()

add_executable(list_cameras "${src}/list_cameras.c")
target_link_libraries(list_cameras PRIVATE depz::depz)
add_executable(list_cameras_cpp "${src}/list_cameras.cpp")
target_link_libraries(list_cameras_cpp PRIVATE depz::depz)
add_executable(depth_to_disk "${src}/depth_to_disk.c")
target_link_libraries(depth_to_disk PRIVATE depz::depz_depth)
add_executable(depth_to_disk_cpp "${src}/depth_to_disk.cpp")
target_link_libraries(depth_to_disk_cpp PRIVATE depz::depz_depth)
add_executable(custom_stage_c "${src}/custom_stage.c")
target_link_libraries(custom_stage_c PRIVATE depz::depz)
add_executable(custom_stage "${src}/custom_stage.cpp")
target_link_libraries(custom_stage PRIVATE depz::depz)

# Windows has no RPATH: the SDK's DLLs beside the programs, and with them the engine plugins'
# folder: the SDK looks for its plugins in depz-engines\ beside depz_inference.dll, so a copied
# DLL without that folder has no neural engine ("the onnx engine plugin is not part of this SDK
# build"). Or leave both where they are and put the SDK's bin\ on PATH.
# The copy is done once, by one target the programs depend on: the programs share one output
# folder, and a copy per program would run in parallel (Ninja) and race on the same files.
if(WIN32)
  get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
  if(multi_config)
    set(out "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>")  # where the programs go: <build>/<config>
  else()
    set(out "${CMAKE_CURRENT_BINARY_DIR}")
  endif()
  set(copy_engines "")
  if(EXISTS "${depz_ENGINE_PLUGIN_DIR}")  # an SDK built without engines has no such folder
    set(copy_engines COMMAND ${CMAKE_COMMAND} -E copy_directory "${depz_ENGINE_PLUGIN_DIR}" "${out}/depz-engines")
  endif()
  add_custom_target(depz_examples_runtime ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${out}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      $<TARGET_FILE:depz::depz> $<TARGET_FILE:depz::depz_inference> $<TARGET_FILE:depz::depz_depth> "${out}"
    ${copy_engines}
    COMMENT "The SDK's DLLs and depz-engines beside the examples"
    VERBATIM)
  foreach(t list_cameras list_cameras_cpp depth_to_disk depth_to_disk_cpp custom_stage_c custom_stage)
    add_dependencies(${t} depz_examples_runtime)
  endforeach()
endif()
