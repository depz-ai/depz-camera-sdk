# SPDX-License-Identifier: Apache-2.0
#
# What `cmake --install` writes: the SDK as a program of your own uses it, and the
# tree tools/native/make_dist.py packs into the release archive.
#
#   lib/libdepz.so.1, libdepz_inference.so.1, libdepz_depth.so.1   (Windows: bin/*.dll, lib/*.lib;
#                                                                     macOS: lib/libdepz.1.dylib, ...)
#   <that folder>/depz-engines/   the engine plugins (where libdepz_inference looks)
#   bin/depz                      the command line (`depz engines ...`)
#   include/depz/                 depz.h (its parts in base/), inference.h, depth.h, depz.hpp; slam.h (slam/README.md: its library comes apart)
#   lib/cmake/depz/               find_package(depz): depz::depz, depz::depz_inference, depz::depz_depth
#   lib/pkgconfig/                depz.pc, depz-inference.pc, depz-depth.pc
#   share/doc/depz/               LICENSE, NOTICE, THIRD_PARTY_NOTICES-models.txt, third_party/ (the licences of what is linked in), docs
#   share/depz/examples/          the examples with a CMake project and a pkg-config Makefile
#
# RPATHs (cmake/DepzLibrary.cmake, cmake/Engines.cmake, here): the libraries $ORIGIN, the
# plugins $ORIGIN/.., the command line $ORIGIN/../lib (macOS @loader_path; install names
# @rpath/...): an unpacked archive works wherever it is.
include_guard(GLOBAL)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(FetchContent)

set(DEPZ_INSTALL_CMAKEDIR "${CMAKE_INSTALL_LIBDIR}/cmake/depz")
set(DEPZ_INSTALL_DOCDIR "${CMAKE_INSTALL_DATAROOTDIR}/doc/depz")
set(DEPZ_INSTALL_EXAMPLESDIR "${CMAKE_INSTALL_DATAROOTDIR}/depz/examples")
# The plugins beside libdepz_inference: on Windows the DLLs are in bin/.
if(WIN32)
  set(DEPZ_INSTALL_PLUGINDIR "${CMAKE_INSTALL_BINDIR}/depz-engines")
else()
  set(DEPZ_INSTALL_PLUGINDIR "${CMAKE_INSTALL_LIBDIR}/depz-engines")
endif()

# ---- the libraries, the headers, the package -------------------------------------
set_target_properties(depz_headers PROPERTIES EXPORT_NAME headers)
install(TARGETS depz_headers depz depz_inference depz_depth EXPORT depzTargets
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY include/depz DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES slam/include/depz/slam.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/depz)
install(EXPORT depzTargets NAMESPACE depz:: DESTINATION ${DEPZ_INSTALL_CMAKEDIR} FILE depzTargets.cmake)
configure_package_config_file(cmake/depzConfig.cmake.in "${CMAKE_CURRENT_BINARY_DIR}/depzConfig.cmake"
  INSTALL_DESTINATION ${DEPZ_INSTALL_CMAKEDIR}
  PATH_VARS CMAKE_INSTALL_INCLUDEDIR DEPZ_INSTALL_PLUGINDIR)
# 0.x: SameMajorVersion; the libraries' ABI is their SONAME (DEPZ_API_VERSION).
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/depzConfigVersion.cmake"
  VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/depzConfig.cmake" "${CMAKE_CURRENT_BINARY_DIR}/depzConfigVersion.cmake"
  DESTINATION ${DEPZ_INSTALL_CMAKEDIR})

# pkg-config: relocatable (prefix from the .pc file's own folder).
foreach(pc depz depz-inference depz-depth)
  configure_file("cmake/${pc}.pc.in" "${CMAKE_CURRENT_BINARY_DIR}/pkgconfig/${pc}.pc" @ONLY)
  install(FILES "${CMAKE_CURRENT_BINARY_DIR}/pkgconfig/${pc}.pc" DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
endforeach()

# ---- the command line and the engine plugins ---------------------------------------
if(APPLE)
  set_target_properties(depz_cli PROPERTIES INSTALL_RPATH "@loader_path/../${CMAKE_INSTALL_LIBDIR}")
  set_target_properties(depz_camera_cli PROPERTIES INSTALL_RPATH
    "@loader_path/../${CMAKE_INSTALL_LIBDIR};@loader_path;@loader_path/../depz_camera_sdk")
elseif(UNIX)
  set_target_properties(depz_cli PROPERTIES INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
  # depz-camera is the same file in every package: beside bin/ here, beside the libraries in npm and
  # NuGet, beside libdepz_inference with libdepz in the base package's folder in the Python wheel
  set_target_properties(depz_camera_cli PROPERTIES INSTALL_RPATH
    "$ORIGIN/../${CMAKE_INSTALL_LIBDIR};$ORIGIN;$ORIGIN/../depz_camera_sdk")
endif()
install(TARGETS depz_cli depz_camera_cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
# every plugin target, with the separate builds of a kind (engines.json plugin_build: tensorrt11,
# JetPack 7.2.2's TensorRT 11): make_dist leaves out those no pack of the platform loads
foreach(kind onnx tensorrt tensorrt11 openvino rknn litert mnn)
  if(TARGET depz_engine_${kind})
    install(TARGETS depz_engine_${kind}
      LIBRARY DESTINATION ${DEPZ_INSTALL_PLUGINDIR}
      RUNTIME DESTINATION ${DEPZ_INSTALL_PLUGINDIR})
  endif()
endforeach()
if(TARGET depz_engine_build)  # the program that builds a TensorRT plan, beside the plugins
  install(TARGETS depz_engine_build RUNTIME DESTINATION ${DEPZ_INSTALL_PLUGINDIR})
endif()

# ---- licences and notices ----------------------------------------------------------
install(FILES LICENSE NOTICE DESTINATION ${DEPZ_INSTALL_DOCDIR})
# The notices of the models the SDK downloads and runs (generated from contracts/models/notices.json
# by tools/notices/make_model_notices.py).
install(FILES THIRD_PARTY_NOTICES-models.txt DESTINATION ${DEPZ_INSTALL_DOCDIR})
# The C and C++ docs (intro, guide, the generated API reference, the camera-family pages).
install(DIRECTORY docs/c docs/cpp DESTINATION ${DEPZ_INSTALL_DOCDIR})
# The licences of the third-party code linked into the libraries (NOTICE lists them).
set(_depz_tp "${DEPZ_INSTALL_DOCDIR}/third_party")
function(_depz_install_licence name)  # name file... (the first that exists of each)
  set(found FALSE)
  foreach(f IN LISTS ARGN)
    if(EXISTS "${f}")
      install(FILES "${f}" DESTINATION "${_depz_tp}/${name}")
      set(found TRUE)
    endif()
  endforeach()
  if(NOT found)
    message(WARNING "install: no licence file of ${name} (${ARGN}); tools/native/make_dist.py refuses the archive")
  endif()
endfunction()
# OpenCV 4.14.0 (Apache-2.0, the text of LICENSE) and the code it carries: libjpeg-turbo,
# zlib, SoftFloat, the KAZE / AKAZE code, ... - its install's licence folder.
get_filename_component(_depz_ocv_root "${OpenCV_DIR}" ABSOLUTE)
set(_depz_ocv_lic "")
foreach(up 1 2 3 4 5)
  foreach(sub share/licenses/opencv4 etc/licenses)
    if(NOT _depz_ocv_lic AND IS_DIRECTORY "${_depz_ocv_root}/${sub}")
      set(_depz_ocv_lic "${_depz_ocv_root}/${sub}")
    endif()
  endforeach()
  get_filename_component(_depz_ocv_root "${_depz_ocv_root}" DIRECTORY)
endforeach()
if(_depz_ocv_lic)
  install(DIRECTORY "${_depz_ocv_lic}/" DESTINATION "${_depz_tp}/opencv")
else()
  message(WARNING "install: OpenCV's licence folder not found above ${OpenCV_DIR}")
endif()
FetchContent_GetProperties(nlohmann_json SOURCE_DIR _depz_json_src)
_depz_install_licence(nlohmann_json "${_depz_json_src}/LICENSE.MIT")
FetchContent_GetProperties(miniz SOURCE_DIR _depz_miniz_src)
_depz_install_licence(miniz "${_depz_miniz_src}/LICENSE")
if(ANDROID)
  # libcurl 8.23.0 (the curl licence) and mbedTLS 3.6.8 (Apache-2.0), linked in on Android only
  # (cmake/AndroidCurl.cmake). Unmodified.
  FetchContent_GetProperties(depz_curl SOURCE_DIR _depz_curl_src)
  _depz_install_licence(curl "${_depz_curl_src}/COPYING")
  FetchContent_GetProperties(depz_mbedtls SOURCE_DIR _depz_mbedtls_src)
  _depz_install_licence(mbedtls "${_depz_mbedtls_src}/LICENSE")
endif()
if(DEPZ_WITH_PRIVATE)
  # Eigen 3.4.0 (MPL-2.0, header only; the closed recalibration). Unmodified; its source:
  # https://gitlab.com/libeigen/eigen/-/archive/3.4.0/eigen-3.4.0.tar.gz (NOTICE).
  FetchContent_GetProperties(depz_eigen_src SOURCE_DIR _depz_eigen_src)
  if(NOT _depz_eigen_src AND EIGEN3_INCLUDE_DIR)
    set(_depz_eigen_src "${EIGEN3_INCLUDE_DIR}")
  endif()
  _depz_install_licence(eigen "${_depz_eigen_src}/COPYING.MPL2" "${_depz_eigen_src}/COPYING.README")
endif()

# ---- the examples, as a program of your own builds them ------------------------------
install(FILES
  examples/list_cameras.c examples/list_cameras.cpp
  examples/depth_to_disk.c examples/depth_to_disk.cpp
  examples/custom_stage.c examples/custom_stage.cpp
  examples/synthetic_source.h
  examples/installed/CMakeLists.txt examples/installed/Makefile
  DESTINATION ${DEPZ_INSTALL_EXAMPLESDIR})
# The check of an installed SDK (tests/check_installed.cmake): cmake -DPREFIX=<sdk> -DWORK=<dir>
# -P <sdk>/share/depz/examples/check/check_installed.cmake
install(FILES tests/check_installed.cmake examples/check_depth_to_disk.cmake
  DESTINATION ${DEPZ_INSTALL_EXAMPLESDIR}/check)
