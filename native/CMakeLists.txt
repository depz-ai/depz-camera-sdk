# SPDX-License-Identifier: Apache-2.0
#
# The DEPZ camera SDK, native: three shared libraries with a C ABI, one per
# module - libdepz (base), libdepz_inference, libdepz_depth - and the header-only
# C++ wrapper depz/depz.hpp. See README.md (build, run) and CONTRIBUTING.md.
#
# This tree builds alone. When the closed part (depz-camera-sdk-native-private,
# static libraries) is present, it is linked INTO the three libraries; without
# it the closed entry points return DEPZ_E_UNAVAILABLE.
cmake_minimum_required(VERSION 3.28)

# RelWithDebInfo unless asked otherwise; before project(), where CMake would set MSVC's
# default (Debug: the debug runtime /MDd, which the Release OpenCV of cmake/OpenCV.cmake
# cannot link with). The multi-config generators ignore it.
if(NOT DEFINED CMAKE_BUILD_TYPE OR CMAKE_BUILD_TYPE STREQUAL "")
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

# The SDK's version: depz_version(), the plugins' SDK version, the libraries' file
# version and the package config. A release build passes the release's version
# (tools/native/make_dist.py: X.Y.Z or a pre-release X.Y.ZrcN); a developer build is 0.0.0.
set(DEPZ_VERSION "0.0.0" CACHE STRING "The SDK version (PEP 440: X.Y.Z, X.Y.ZrcN, X.Y.Z.devN, + a dev wheel's local segment)")
# contracts/sdk/c_api.md section 3, the version pattern, exactly (CMake's regex has no \d: [0-9];
# the reference's test_c_api_contract.py checks that this is that pattern)
set(DEPZ_VERSION_PATTERN "^([0-9]+\\.[0-9]+\\.[0-9]+)((a|b|rc)[0-9]+)?(\\.dev[0-9]+)?(\\+[a-z0-9]+(\\.[a-z0-9]+)*)?$")
if(NOT DEPZ_VERSION MATCHES "${DEPZ_VERSION_PATTERN}")
  message(FATAL_ERROR "DEPZ_VERSION=${DEPZ_VERSION}: not the version pattern of contracts/sdk/c_api.md (PEP 440 X.Y.Z[{a,b,rc}N][.devN][+local])")
endif()
set(_depz_numeric_version "${CMAKE_MATCH_1}")

project(depz_camera_sdk_native
  VERSION ${_depz_numeric_version}
  DESCRIPTION "DEPZ camera SDK, native (C ABI, C++20)"
  LANGUAGES C CXX)

include(cmake/NeutralPaths.cmake)  # before any target
# Windows: our own sources and the build folder. Elsewhere whoever releases passes the same as compiler flags
# (tools/native/make_dist.py, the wheels' builds). An assert of OpenCV in one of our files names that file.
if(MSVC AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
  get_filename_component(_depz_packages "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
  depz_neutral_paths("${_depz_packages}" depz)
  depz_neutral_paths("${CMAKE_CURRENT_BINARY_DIR}" build)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
# Only the C ABI leaves the libraries (cmake/depz_exports.map on GNU ld too); the exception
# types that cross images are visible (src/common/visibility.hpp).
# Floating point as the reference computes it: every operation rounded on its own. GCC
# (C++: -ffp-contract=fast) and Clang (on) fuse a * b + c into one FMA wherever the target
# has it (Apple silicon, x86-64 built for v3), which rounds once: _snap_to_grid's
# lo + n * step gave 0.30000000000000004 for Python's 0.3 (parity.filters on macOS and on
# the hosted Linux job, 2026-12-04). MSVC does not contract without /fp:contract.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX,OBJC,OBJCXX>:-ffp-contract=off>")
endif()

# MSVC: std::mutex built by the runtime (_Mtx_init_in_situ), not constexpr. MSVC 17.10's STL made
# its constructor constexpr, which needs the runtime 14.40 or newer; a host process that loads an
# older msvcp140 first (Oracle JDK 22 ships 14.36 in its bin/) then fails every lock - in a static
# initialiser that is LoadLibrary's error 1114, ERROR_DLL_INIT_FAILED. Microsoft's documented
# workaround. Directory scope, here before any target: every DLL of this tree inherits it - the
# three libraries, the engine plugins (cmake/Engines.cmake), the closed part (add_subdirectory),
# the tests and examples; the static OpenCV gets it too (cmake/OpenCV.cmake).
if(MSVC)
  add_compile_definitions(_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)
endif()

# x86-64: the libraries run on any x86-64 CPU (no AVX, AVX2, FMA outside the vendor
# libraries' own run-time dispatch), or a release would stop with SIGILL on an older CPU.
# A compiler whose default target is above the baseline gets -march=x86-64 -mtune=generic;
# C/C++ flags that ask for more are an error unless DEPZ_ALLOW_ABOVE_X86_64_BASELINE (a
# build for this machine, a test of FMA rounding). The configure log says which.
option(DEPZ_ALLOW_ABOVE_X86_64_BASELINE "x86-64: allow C/C++ flags that enable AVX, AVX2, FMA or AVX-512" OFF)
function(depz_x86_64_isa out)  # the ISA extensions above the baseline the compiler enables with ARGN
  file(WRITE "${CMAKE_BINARY_DIR}/depz_isa_probe.cpp" "")
  execute_process(COMMAND ${CMAKE_CXX_COMPILER} ${ARGN} -dM -E -x c++ "${CMAKE_BINARY_DIR}/depz_isa_probe.cpp"
                  OUTPUT_VARIABLE defines ERROR_QUIET)
  set(isa "")
  foreach(m AVX AVX2 FMA F16C AVX512F)
    if(defines MATCHES "#define __${m}__ 1")
      list(APPEND isa ${m})
    endif()
  endforeach()
  list(JOIN isa " " isa)
  set(${out} "${isa}" PARENT_SCOPE)
endfunction()
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$" AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"
   AND NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  depz_x86_64_isa(_depz_default_isa)
  set(_depz_pin "")
  if(_depz_default_isa)
    set(_depz_pin -march=x86-64 -mtune=generic)
    message(STATUS "DEPZ native: the compiler's default target enables ${_depz_default_isa}: pinned to -march=x86-64")
    add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:-march=x86-64>" "$<$<COMPILE_LANGUAGE:C,CXX>:-mtune=generic>")
  endif()
  separate_arguments(_depz_cxx_flags UNIX_COMMAND "${CMAKE_CXX_FLAGS}")
  separate_arguments(_depz_c_flags UNIX_COMMAND "${CMAKE_C_FLAGS}")
  depz_x86_64_isa(_depz_isa ${_depz_pin} ${_depz_cxx_flags})
  if(NOT _depz_isa)
    depz_x86_64_isa(_depz_isa ${_depz_pin} ${_depz_c_flags})
  endif()
  if(_depz_isa AND DEPZ_ALLOW_ABOVE_X86_64_BASELINE)
    message(WARNING "DEPZ native: the C/C++ flags (\"${CMAKE_C_FLAGS}\", \"${CMAKE_CXX_FLAGS}\") enable ${_depz_isa}: this build runs only on such CPUs")
  elseif(_depz_isa)
    message(FATAL_ERROR "DEPZ native: the C/C++ flags (\"${CMAKE_C_FLAGS}\", \"${CMAKE_CXX_FLAGS}\") enable ${_depz_isa}, above the x86-64 "
                        "baseline the SDK ships for (DEPZ_ALLOW_ABOVE_X86_64_BASELINE=ON to build anyway)")
  else()
    message(STATUS "DEPZ native: x86-64 baseline (no AVX, AVX2, FMA)")
  endif()
endif()
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

if(APPLE)
  enable_language(OBJCXX)
  set(CMAKE_OBJCXX_STANDARD 20)
  set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
  set(CMAKE_OBJCXX_EXTENSIONS OFF)
  set(CMAKE_OBJCXX_VISIBILITY_PRESET hidden)
endif()

# ---- options -----------------------------------------------------------------
# The closed part: on when its folder is there (next to this one, or DEPZ_PRIVATE_DIR).
set(DEPZ_PRIVATE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../depz-camera-sdk-native-private"
    CACHE PATH "The closed part of the native SDK (depz-camera-sdk-native-private)")
if(EXISTS "${DEPZ_PRIVATE_DIR}/CMakeLists.txt")
  set(_depz_private_default ON)
else()
  set(_depz_private_default OFF)
endif()
option(DEPZ_WITH_PRIVATE "Link the closed part into the libraries" ${_depz_private_default})
option(DEPZ_BUILD_TESTS "Build the tests (doctest, nlohmann/json: FetchContent)" ${PROJECT_IS_TOP_LEVEL})
option(DEPZ_BUILD_EXAMPLES "Build the examples" ${PROJECT_IS_TOP_LEVEL})
option(DEPZ_WARNINGS_AS_ERRORS "Warnings are errors" OFF)
# The contracts the parity harness runs (the monorepo's contracts/); none: no parity tests.
set(DEPZ_CONTRACTS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../contracts"
    CACHE PATH "contracts/ of the reference (vectors for the parity harness)")

if(DEPZ_WITH_PRIVATE AND NOT EXISTS "${DEPZ_PRIVATE_DIR}/CMakeLists.txt")
  message(FATAL_ERROR "DEPZ_WITH_PRIVATE=ON but ${DEPZ_PRIVATE_DIR} has no CMakeLists.txt")
endif()
message(STATUS "DEPZ native ${DEPZ_VERSION}: closed part ${DEPZ_WITH_PRIVATE}")

# ---- warnings ----------------------------------------------------------------
add_library(depz_warnings INTERFACE)
if(MSVC)
  # C4324 ("structure was padded due to alignment specifier") is information, not a fault: on
  # ARM64 Eigen's fixed-size members are 16-byte aligned and every class holding one is padded
  # (the windows-arm64 cross build; x64 does not show it).
  target_compile_options(depz_warnings INTERFACE /W4 /wd4324 $<$<BOOL:${DEPZ_WARNINGS_AS_ERRORS}>:/WX>)
  # The standard C functions (fopen, getenv, strcpy) stay: their _s variants are not portable (C4996).
  target_compile_definitions(depz_warnings INTERFACE _CRT_SECURE_NO_WARNINGS)
else()
  # -Wno-overlength-strings: the generated tables (*.inc) are raw string literals beyond
  # the 65536 characters the standard asks a compiler to take; GCC and Clang take them
  # (Clang's -Wpedantic warns; MSVC's limit is met by the generators' chunks).
  target_compile_options(depz_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion
    -Wno-sign-conversion -Wno-overlength-strings $<$<BOOL:${DEPZ_WARNINGS_AS_ERRORS}>:-Werror>)
endif()

# <windows.h> without its min / max macros (std::min, std::numeric_limits<T>::max) and
# without the rarely used APIs.
if(WIN32)
  target_compile_definitions(depz_warnings INTERFACE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

# ---- the public headers and the internal ones ----------------------------------
add_library(depz_headers INTERFACE)
add_library(depz::headers ALIAS depz_headers)
target_include_directories(depz_headers INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>)

# nlohmann/json (pinned: cmake/Json.cmake), header only: the one JSON library of
# the SDK, open and closed part (error details, the calibration JSON, the tests).
include(cmake/Json.cmake)
# MNN, the mnn plugin's runtime, built where alibaba ships none (DEPZ_WITH_MNN: AUTO, on where
# an MNN is already built or given).
include(cmake/MNN.cmake)

# What the closed part may use of the open one: the internal headers (src/common).
add_library(depz_internal INTERFACE)
add_library(depz::internal ALIAS depz_internal)
target_include_directories(depz_internal INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(depz_internal INTERFACE depz_headers depz_json)
target_compile_definitions(depz_internal INTERFACE
  DEPZ_VERSION_STRING="${DEPZ_VERSION}"
  DEPZ_WITH_PRIVATE=$<BOOL:${DEPZ_WITH_PRIVATE}>
  # the base's test seams (base/objects.hpp: depz_pipeline::after_adoption): in a build of the
  # tests only; a release build (DEPZ_BUILD_TESTS off: make_dist.py, the wheels) has none. On
  # the interface: the library and the tests that read objects.hpp see one layout.
  DEPZ_BASE_TEST_SEAMS=$<BOOL:${DEPZ_BUILD_TESTS}>)

# The engines: the plugin loader, the fetcher, the HTTP stack (cmake/Engines.cmake);
# before the closed part, whose engine plugins it builds (depz_add_engine_plugin).
include(cmake/Engines.cmake)
# Android: libcurl + mbedTLS linked into the HTTP stack (no libcurl on a device; A3)
if(ANDROID)
  include(cmake/AndroidCurl.cmake)
endif()

if(DEPZ_WITH_PRIVATE)
  add_subdirectory("${DEPZ_PRIVATE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/private")
endif()

include(cmake/DepzLibrary.cmake)

# ---- timing and geometry: internal C++, linked into libdepz (and the parity harness) ----
# The open frame timing (clock sync, UVC metadata, the frame timer, the camera
# families' exposure model), the lens models' maths, depth from disparity and
# the point cloud, the frame-info ring, the catalog's camera models, the DEPZ
# name rule and the camera specifications as data, and the
# table of the closed geometry (geometry/hooks.hpp), which the closed part's
# depz_private_geometry fills.
add_library(depz_timing STATIC
  src/cameras/boards.cpp
  src/cameras/camera_models.cpp
  src/cameras/camera_specs.cpp
  src/cameras/frame_block.cpp
  src/cameras/frame_info.cpp
  src/cameras/name_rule.cpp
  src/cameras/resolve.cpp
  src/geometry/depth.cpp
  src/geometry/hooks.cpp
  src/geometry/lens.cpp
  src/geometry/view.cpp
  src/timing/clock_sync.cpp
  src/timing/exposure_model.cpp
  src/timing/frame_timer.cpp
  src/timing/host_clock.cpp
  src/timing/point_time.cpp
  src/timing/uvc_meta.cpp)
target_link_libraries(depz_timing PUBLIC depz_internal PRIVATE depz_warnings)
# No floating-point contraction: the sums and products are the reference's
# (NumPy and OpenCV do not fuse), bit for bit.
target_compile_options(depz_timing PRIVATE
  $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-ffp-contract=off> $<$<CXX_COMPILER_ID:MSVC>:/fp:precise>)
if(DEPZ_WITH_PRIVATE)
  target_link_libraries(depz_timing PUBLIC depz_private_geometry)
endif()

# ---- capture: internal C++, linked into libdepz (and the parity harness) ----------
# Recordings (the MKV format of schema 6: reader, writer, replay), decoding (OpenCV:
# cv::imdecode with its libjpeg-turbo, cvtColor), the Linux V4L2 backend, the camera's
# control handle (platform/camera_controls: V4L2 on Linux).
include(cmake/Json.cmake)
include(cmake/OpenCV.cmake)
add_library(depz_capture STATIC
  src/recording/mkv.cpp
  src/recording/recorder.cpp
  src/recording/replay.cpp
  src/recording/schema.cpp
  src/platform/camera_controls.cpp
  src/platform/camera_link.cpp
  src/platform/capture_stream.cpp
  src/platform/avf_rules.cpp
  src/platform/app_devices.cpp
  src/platform/camera_listing.cpp
  src/platform/camera_lock.cpp
  src/platform/stand_in_camera.cpp
  src/platform/dshow_controls.cpp
  src/platform/uvc_controls.cpp
  src/platform/darwin_controls.cpp
  src/sources/camera_capture.cpp
  src/sources/camera_scope.cpp
  src/sources/decode.cpp
  src/sources/picture_mark.cpp
  src/sources/frame_pictures.cpp
  src/sources/start_pictures.cpp
  src/sources/right_eye_check.cpp
  src/sources/strip_reader.cpp
  src/sources/stream_thread.cpp
  src/sources/frame_records.cpp
  src/sources/remap_bgr.cpp
  src/sources/view_thumbnail.cpp
  src/platform/windows_enum.cpp
  src/platform/windows_mf.cpp
  src/platform/windows_media_source.cpp
  src/platform/windows_controls.cpp)
# Android (the NDK) is a Linux kernel: the same V4L2 / sysfs backend, compiled and linked (the code
# tests __linux__, which the NDK defines); an app without access to /dev/video* lists no camera.
if(CMAKE_SYSTEM_NAME MATCHES "^(Linux|Android)$")
  target_sources(depz_capture PRIVATE src/platform/linux_controls.cpp src/platform/linux_enum.cpp
                 src/platform/linux_v4l2.cpp src/platform/uvc_usb.cpp src/platform/usbfs.cpp)
  # the usbfs backend's test seam (usbfs.hpp, usbfs::testing; AppDevices::clear): in a build of the tests
  # alone, as the recalibration's (make_dist.py verify refuses its mark in a shipped library)
  set_property(SOURCE src/platform/usbfs.cpp src/platform/app_devices.cpp APPEND PROPERTY COMPILE_DEFINITIONS
               DEPZ_USBFS_TEST_SEAM=$<BOOL:${DEPZ_BUILD_TESTS}>)
elseif(APPLE)
  # macOS and iPadOS capture: AVFoundation (Objective-C++ with ARC), as FFmpeg's avfoundation demuxer.
  target_sources(depz_capture PRIVATE src/platform/avf_stream.mm)
  set_source_files_properties(src/platform/avf_stream.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(depz_capture PUBLIC "-framework AVFoundation" "-framework CoreMedia"
                        "-framework CoreVideo" "-framework Foundation" "-framework CoreFoundation")
  if(NOT IOS)  # the camera's USB device beside the stream: iOS gives an app none
    target_sources(depz_capture PRIVATE src/platform/darwin_registry.cpp src/platform/darwin_usb.mm)
    set_source_files_properties(src/platform/darwin_usb.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(depz_capture PUBLIC "-framework IOKit" "-framework IOUSBHost")
  endif()
endif()
if(WIN32)
  # DirectShow's device enumerator (ole32, oleaut32, strmiids), CfgMgr32's device list,
  # Media Foundation's capture (mf, mfplat, mfreadwrite, mfuuid)
  target_link_libraries(depz_capture PRIVATE ole32 oleaut32 strmiids cfgmgr32 mf mfplat mfreadwrite mfuuid)
endif()
target_link_libraries(depz_capture PUBLIC depz_timing depz_json depz_opencv PRIVATE depz_warnings)
find_package(Threads REQUIRED)
target_link_libraries(depz_capture PUBLIC Threads::Threads)

# ---- controls: internal C++, linked into every library that owns controls ----------
# A control's declaration and the coercion of a value to it (the reference's Control and
# ControlOwner._coerce): the one copy, for the pipeline's own controls, a stage's, a model's
# and a filter's. Parity: contracts/controls.json "coercion" (family controls).
add_library(depz_controls STATIC src/common/controls.cpp)
target_link_libraries(depz_controls PUBLIC depz_internal PRIVATE depz_warnings)

# The matchers' controls alone (no OpenCV): libdepz_inference declares an inference's
# controls with them (depz_inference_controls_*).
add_library(depz_classical_controls STATIC src/inference/classical_controls.cpp)
target_link_libraries(depz_classical_controls PUBLIC depz_internal depz_controls PRIVATE depz_warnings)

# ---- classical depth: internal C++, linked into libdepz (and the tests) -------------
# The classical matchers (cv::StereoSGBM / cv::StereoBM with the reference's wrapper:
# controls, parameters, gray, the int16 / 16 and the valid region) and the depth stage's
# disparity rules (the offset added back, the left-right check). libdepz_inference reaches
# them, and cv::resize, through depz_internal_image_ops (src/common/image_ops.h; porting.md,
# question 8): OpenCV is in libdepz alone.
add_library(depz_classical STATIC
  src/depth/disparity_rules.cpp
  src/inference/classical_stereo.cpp)
target_link_libraries(depz_classical PUBLIC depz_internal depz_controls depz_classical_controls depz_opencv
                      PRIVATE depz_warnings)
target_compile_options(depz_classical PRIVATE
  $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-ffp-contract=off> $<$<CXX_COMPILER_ID:MSVC>:/fp:precise>)

# ---- the three libraries -------------------------------------------------------
# libdepz's own sources (also the test build's abi_recalibration_hooks, which links them itself)
set(DEPZ_BASE_SOURCES
    src/base/calibration.cpp
    src/base/camera_info.cpp
    src/base/camera_models.cpp
    src/base/cameras.cpp
    src/base/canvas.cpp
    src/base/context.cpp
    src/base/control_scopes.cpp
    src/base/controls.cpp
    src/base/errors.cpp
    src/base/frames.cpp
    src/base/image_ops.cpp
    src/base/pipeline.cpp
    src/base/pipeline_recording.cpp
    src/base/progress_print.cpp
    src/base/recalibration.cpp
    src/base/sources.cpp
    src/base/stages.cpp
    src/base/thread_pools.cpp
    src/base/view.cpp)
depz_add_module(depz
  BUILDING DEPZ_BUILDING_DEPZ
  PRIVATE_PART depz_private_base
  INTERNAL depz_capture depz_timing depz_classical depz_controls
  SOURCES ${DEPZ_BASE_SOURCES})
# Android: libdepz in the loader's global group (DF_1_GLOBAL). Each library is its own local
# group there, searched itself first, so libdepz_inference and libdepz_depth (which hold
# depz_controls too) bound the exported typeinfos to their own copies and a NOT_FOUND they
# threw missed libdepz's catch (cmake/depz_exports_android.map); a global library is searched
# before every local group: one typeinfo for every image.
if(ANDROID)
  target_link_options(depz PRIVATE "LINKER:-z,global")
endif()

depz_add_module(depz_inference
  BUILDING DEPZ_BUILDING_INFERENCE
  PRIVATE_PART depz_private_inference
  DEPENDS depz
  INTERNAL depz_engines_core depz_controls depz_classical_controls
  SOURCES
    src/engines/fetch_api.cpp
    src/inference/engines.cpp
    src/inference/inference.cpp
    src/inference/models.cpp
    src/inference/settings.cpp
    src/models/catalog.cpp
    src/setup/check.cpp
    src/setup/check_cameras.cpp
    src/setup/prepare.cpp
    src/cameras/camera_models.cpp   # the name rule (check_cameras.cpp); libdepz does not export it
    src/cameras/name_rule.cpp)

depz_add_module(depz_depth
  BUILDING DEPZ_BUILDING_DEPTH
  PRIVATE_PART depz_private_depth
  DEPENDS depz_inference depz
  INTERNAL depz_controls depz_classical
  SOURCES
    src/models/catalog.cpp   # the window limits (depth_stage.cpp); symbols of depz_inference are not exported
    src/depth/depth_closed.cpp
    src/depth/depth_stage.cpp
    src/filters/filters.cpp
    src/filters/filters_api.cpp)
# The filters compute what numpy computes, product by product: no fused multiply-add.
set_source_files_properties(src/filters/filters.cpp PROPERTIES COMPILE_OPTIONS
  "$<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-ffp-contract=off>;$<$<CXX_COMPILER_ID:MSVC>:/fp:precise>")

# ---- the command line: `depz engines list | install | verify | prune | pack | install --from` ----
# On the public C API only (depz_engines_*), as any program; nlohmann/json reads the list.
if(NOT IOS)  # (iOS starts no program but an app)
add_executable(depz_cli tools/depz/main.cpp)
# PDB_NAME: the program is depz.exe beside depz.dll; with the default PDB name both links would write
# depz.pdb in the same folder (a race at -j, and the symbols of one of them lost).
set_target_properties(depz_cli PROPERTIES OUTPUT_NAME depz PDB_NAME depz_cli)
target_link_libraries(depz_cli PRIVATE depz_inference depz_json depz_warnings)
# `depz-camera prepare | check`, for people: in every package (the wheel, npm, NuGet, the archive)
add_executable(depz_camera_cli tools/depz-camera/main.cpp)
set_target_properties(depz_camera_cli PROPERTIES OUTPUT_NAME depz-camera PDB_NAME depz_camera_cli)
target_link_libraries(depz_camera_cli PRIVATE depz_inference depz depz_json depz_warnings)
target_compile_definitions(depz_camera_cli PRIVATE DEPZ_VERSION_STRING="${DEPZ_VERSION}")
# Windows: the program carries its own C++ runtime. In a wheel the libraries' MSVCP140.dll has a name of
# its own (delvewheel), and a computer without the Visual C++ package has none for a program.
set_property(TARGET depz_camera_cli PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(APPLE)
  target_link_options(depz_camera_cli PRIVATE
    "LINKER:-sectcreate,__TEXT,__info_plist,${CMAKE_CURRENT_SOURCE_DIR}/tools/depz-camera/Info.plist")
endif()
endif()

# ---- examples and tests ---------------------------------------------------------
if(DEPZ_BUILD_TESTS)
  enable_testing()
endif()
if(DEPZ_BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()
if(DEPZ_BUILD_TESTS)
  add_subdirectory(tests)
endif()
if(WIN32 AND DEPZ_BUILD_TESTS)
  # Windows finds a program's DLLs beside it or on PATH (no RPATH): every test gets
  # the libraries' folder in front of its PATH.
  foreach(dir examples tests)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${dir}" AND (DEPZ_BUILD_EXAMPLES OR NOT dir STREQUAL "examples"))
      get_property(_depz_tests DIRECTORY ${dir} PROPERTY TESTS)
      if(_depz_tests)
        set_property(TEST ${_depz_tests} DIRECTORY ${dir} APPEND PROPERTY
          ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:depz>")
      endif()
    endif()
  endforeach()
endif()
# No test reaches a site, as the reference's tests (the repository's conftest.py): every test of
# every directory runs with the calibration web off (DEPZ_CALIBRATION_WEB=off, for what reads its
# environment: depz_config_from_env, the binding) and the HTTP client held to this machine
# (DEPZ_TEST_LOOPBACK_ONLY=1: net::request refuses any other host, whatever a context says).
# A tree configured with DEPZ_TESTS_MAY_STORE=1 in its environment (a run meant to reach the
# site, as the reference's) does without.
if(DEPZ_BUILD_TESTS AND NOT "$ENV{DEPZ_TESTS_MAY_STORE}" STREQUAL "1")
  function(_depz_no_site dir)
    get_property(_tests DIRECTORY "${dir}" PROPERTY TESTS)
    if(_tests)
      set_property(TEST ${_tests} DIRECTORY "${dir}" APPEND PROPERTY
        ENVIRONMENT_MODIFICATION "DEPZ_CALIBRATION_WEB=set:off" "DEPZ_CALIBRATION_CACHE=set:off"
                                 "DEPZ_CORRECTION_LOCAL_COPY=set:off" "DEPZ_TEST_LOOPBACK_ONLY=set:1")
    endif()
    get_property(_subs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
    foreach(_sub IN LISTS _subs)
      _depz_no_site("${_sub}")
    endforeach()
  endfunction()
  _depz_no_site("${CMAKE_CURRENT_SOURCE_DIR}")
endif()

# The libMNN the SDK package carries on Linux aarch64, beside the mnn plugin.
if(TARGET depz_engine_mnn AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
  include(cmake/MNNBundle.cmake)
endif()

# ---- install ------------------------------------------------------------------
# The installed tree is the release archive (tools/native/make_dist.py adds the
# licence agreement of the binaries): the three libraries, the engine plugins, the
# command line, the headers, the CMake package (find_package(depz): depz::depz,
# depz::depz_inference, depz::depz_depth), pkg-config files (depz, depz-inference,
# depz-depth), the licences and notices, and the examples' sources.
# iOS has no such tree: an app holds the frameworks (packages/depz-camera-sdk-swift/tools/build_native_ios.sh).
# Nor has the web SDK, one .wasm; and with CMake 4.2.0 to 4.2.5 and 4.3.0 to 4.3.2 Emscripten makes the shared
# libraries static ones, which the CMake package cannot name.
if(NOT IOS AND NOT EMSCRIPTEN)
  include(cmake/Install.cmake)
endif()
