# SPDX-License-Identifier: Apache-2.0
#
# MNN (alibaba/MNN, Apache-2.0), the runtime of the mnn plugin: one shared libMNN.so,
# shipped in the SDK package next to the plugin. We build a vendor library ourselves
# only where there is no official build: alibaba's releases ship MNN for Android,
# iOS, macOS, linux_x64 and windows_x64, not for Linux aarch64 (Raspberry Pi,
# Orange Pi 5), so this file builds it there (contracts/sdk/porting.md, "MNN for
# Linux ARM64: the build"). DEPZ_WITH_MNN (below: AUTO by default); the mnn plugin links
# it (native-private, src/engines/mnn; "N5b: mnn").
#
# Two ways to get it, both without a system package:
#   - default: the source archive of MNN 3.6.2, pinned by its SHA-256, downloaded at
#     configure time and built once per machine into DEPZ_NATIVE_DEPS_DIR
#     (~/.cache/depz-native-deps/mnn-3.6.2-<hash>), under `flock <prefix>.lock`;
#     every build folder and worktree reuses it. DEPZ_MNN_ARCHIVE names a local copy
#     of the same archive (the hash is checked). A cross build passes its
#     CMAKE_TOOLCHAIN_FILE on to MNN's (part of the prefix's hash); on a dev box,
#     tools/native/aarch64_cross_toolchain.sh makes one. Release builds run in the
#     manylinux_2_28_aarch64 image (glibc 2.28).
#   - DEPZ_MNN_DIR: an MNN 3.6.2 already built or unpacked (a prefix with
#     include/MNN/ and lib/libMNN.so, as alibaba's release archives and the default
#     way's prefix are laid out): nothing is built.
#
# Result: the target depz_mnn (an interface library: libMNN.so, the headers as
# SYSTEM) and DEPZ_MNN_LIBRARY (the library the plugin is linked against; at run time the
# component's copy is preloaded by the loader).
include_guard(GLOBAL)

set(DEPZ_MNN_VERSION 3.6.2)
set(DEPZ_MNN_SHA256 3470ee82104c3c2b570ef581030e29956bb38f972c5f6cef51805ba8f41a40e5)
set(DEPZ_MNN_ARCHIVE "" CACHE FILEPATH "A local copy of MNN-${DEPZ_MNN_VERSION}.tar.gz (hash checked)")
set(DEPZ_MNN_DIR "" CACHE PATH "A prebuilt MNN ${DEPZ_MNN_VERSION} (a prefix with include/MNN/ and lib/libMNN.so)")
if(DEFINED ENV{HOME})
  set(_depz_deps_default "$ENV{HOME}/.cache/depz-native-deps")
else()
  set(_depz_deps_default "${CMAKE_BINARY_DIR}/_deps/native-deps")
endif()
set(DEPZ_NATIVE_DEPS_DIR "${_depz_deps_default}" CACHE PATH
    "Where third-party libraries are built once and shared: <dir>/<name>-<version>-<hash of compiler and options>")
# 6 (a developer PC stays usable), unless the environment says how wide this machine builds:
# CMAKE_BUILD_PARALLEL_LEVEL (the build pods and CI set it) - a cold 32-thread machine
# otherwise spends most of its first build on 6 cores.
set(_depz_deps_jobs 6)
if("$ENV{CMAKE_BUILD_PARALLEL_LEVEL}" MATCHES "^[1-9][0-9]*$")
  set(_depz_deps_jobs "$ENV{CMAKE_BUILD_PARALLEL_LEVEL}")
endif()
set(DEPZ_DEPS_JOBS "${_depz_deps_jobs}" CACHE STRING "Parallel jobs when building a third-party library")

# The MNN build: one shared library with the expression API inside (MNN_SEP_BUILD=OFF),
# the CPU backend only (Neon; ARMv8.2 FP16 and SME2 kernels chosen at run time),
# alibaba's own thread pool; no tools, tests, demos, converter or GPU backends.
set(_depz_mnn_options
  -DCMAKE_BUILD_TYPE=Release
  -DMNN_BUILD_SHARED_LIBS=ON
  -DMNN_SEP_BUILD=OFF
  -DMNN_BUILD_TOOLS=OFF -DMNN_BUILD_DEMO=OFF -DMNN_BUILD_TEST=OFF -DMNN_BUILD_BENCHMARK=OFF
  -DMNN_BUILD_QUANTOOLS=OFF -DMNN_EVALUATION=OFF -DMNN_BUILD_CONVERTER=OFF -DMNN_BUILD_TRAIN=OFF
  -DMNN_BUILD_OPENCV=OFF -DMNN_BUILD_LLM=OFF -DMNN_BUILD_DIFFUSION=OFF -DMNN_BUILD_AUDIO=OFF
  -DMNN_OPENCL=OFF -DMNN_VULKAN=OFF -DMNN_OPENGL=OFF -DMNN_CUDA=OFF -DMNN_TENSORRT=OFF -DMNN_RKNN=OFF
  -DMNN_OPENMP=OFF -DMNN_USE_THREAD_POOL=ON)

# The shared prefix of this compiler's build: keyed by the pinned version, the compiler,
# the toolchain file and the options.
set(_depz_mnn_toolchain "")
set(_depz_mnn_tc_hash "")
if(CMAKE_TOOLCHAIN_FILE)
  get_filename_component(_depz_mnn_tc "${CMAKE_TOOLCHAIN_FILE}" ABSOLUTE)
  file(SHA256 "${_depz_mnn_tc}" _depz_mnn_tc_hash)
  set(_depz_mnn_toolchain "-DCMAKE_TOOLCHAIN_FILE=${_depz_mnn_tc}")
endif()
# Off Linux aarch64 (the x86 PC's test build): MNN's x86 assembly has no .note.GNU-stack,
# so its libMNN would ask for an executable stack, which glibc 2.41+ refuses to dlopen
# ("cannot enable executable stack"; CI's GCC 15 image). The aarch64 release build does not
# (its GNU_STACK is RW): its options stay those above (build_mnn_linux_aarch64.sh reads them).
set(_depz_mnn_host_options "")
if(NOT (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$"))
  set(_depz_mnn_host_options "-DCMAKE_SHARED_LINKER_FLAGS=-Wl,-z,noexecstack")
endif()
set(_depz_mnn_all_options ${_depz_mnn_options} ${_depz_mnn_host_options})
string(SHA256 _depz_mnn_key "${DEPZ_MNN_SHA256};${CMAKE_C_COMPILER};${CMAKE_CXX_COMPILER};${_depz_mnn_tc_hash};${_depz_mnn_all_options}")
string(SUBSTRING "${_depz_mnn_key}" 0 16 _depz_mnn_hash)
set(_depz_mnn_shared "${DEPZ_NATIVE_DEPS_DIR}/mnn-${DEPZ_MNN_VERSION}-${_depz_mnn_hash}")
set(_depz_mnn_stamp "${_depz_mnn_shared}/depz-mnn.stamp")

# DEPZ_WITH_MNN: ON (build or take MNN and the mnn plugin), OFF, or AUTO (the default): ON
# when an MNN is already there - DEPZ_MNN_DIR, or this compiler's build in the shared prefix
# (made once by an ON configure) - and, on Linux aarch64, the bundled release libMNN too
# (cmake/MNNBundle.cmake: DEPZ_MNN_BUNDLE_DIR, else <deps>/mnn-bundle). AUTO never starts an
# MNN build, so the standard targets build and test the mnn plugin wherever a machine has
# MNN, and nothing changes where it has none.
set(DEPZ_WITH_MNN AUTO CACHE STRING "ON, OFF or AUTO (ON when MNN is already built or given here)")
set_property(CACHE DEPZ_WITH_MNN PROPERTY STRINGS AUTO ON OFF)
set(_depz_mnn_aarch64 OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
  set(_depz_mnn_aarch64 ON)
endif()
set(_depz_mnn_auto_test_build OFF)
if(DEPZ_WITH_MNN STREQUAL "AUTO")
  set(_depz_mnn_on OFF)
  if(DEPZ_MNN_DIR OR EXISTS "${_depz_mnn_stamp}")
    set(_depz_mnn_on ON)
  endif()
  if(_depz_mnn_on AND _depz_mnn_aarch64)
    set(_depz_mnn_bundle_from "${DEPZ_MNN_BUNDLE_DIR}")
    if(NOT _depz_mnn_bundle_from)
      set(_depz_mnn_bundle_from "${DEPZ_NATIVE_DEPS_DIR}/mnn-bundle")
    endif()
    if(NOT EXISTS "${_depz_mnn_bundle_from}/mnn-${DEPZ_MNN_VERSION}/libMNN.so")
      set(_depz_mnn_on OFF)
    endif()
  endif()
  if(_depz_mnn_on AND NOT DEPZ_MNN_DIR AND NOT _depz_mnn_aarch64 AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(_depz_mnn_auto_test_build ON)  # this host's test build is there (the x86 PC)
  endif()
  message(STATUS "MNN: DEPZ_WITH_MNN=AUTO -> ${_depz_mnn_on}")
elseif(DEPZ_WITH_MNN)
  set(_depz_mnn_on ON)
  if(NOT DEPZ_MNN_DIR AND NOT _depz_mnn_aarch64 AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(_depz_mnn_auto_test_build ON)  # ON on another Linux host: its test build (nothing else exists)
  endif()
else()
  set(_depz_mnn_on OFF)
endif()
if(NOT _depz_mnn_on)
  return()
endif()

# Android arm64-v8a: alibaba's official Android build, as engines.json's mnn row android-arm64
# names it (the release zip, pinned by its SHA-256: libMNN.so and libMNN_Express.so, the expression
# API the plugin uses being a library of its own there), with the headers of the pinned source
# archive (the zip has none): a prefix DEPZ_MNN_DIR-shaped, in the build folder. Nothing is built.
# The app bundles the libraries (the row's 'delivery': 'app'); the loader preloads them.
if(ANDROID AND NOT DEPZ_MNN_DIR)
  if(NOT ANDROID_ABI STREQUAL "arm64-v8a")
    message(FATAL_ERROR "DEPZ_WITH_MNN: alibaba's Android build serves arm64-v8a (and armeabi-v7a), not ${ANDROID_ABI}")
  endif()
  file(READ "${DEPZ_CONTRACTS_DIR}/models/engines.json" _depz_engines_json)
  string(JSON _depz_mnn_zip_url GET "${_depz_engines_json}" components mnn platforms android-arm64 url)
  string(JSON _depz_mnn_zip_sha GET "${_depz_engines_json}" components mnn platforms android-arm64 sha256)
  string(JSON _depz_mnn_zip_strip GET "${_depz_engines_json}" components mnn platforms android-arm64 strip)
  include(FetchContent)
  include(${CMAKE_CURRENT_LIST_DIR}/DepzFetch.cmake)
  depz_fetch_archive(depz_mnn_src OUT _depz_mnn_src_archive
    URL "https://github.com/alibaba/MNN/archive/refs/tags/${DEPZ_MNN_VERSION}.tar.gz" SHA256 ${DEPZ_MNN_SHA256})
  depz_fetch_archive(depz_mnn_android OUT _depz_mnn_zip URL "${_depz_mnn_zip_url}" SHA256 ${_depz_mnn_zip_sha})
  set(_depz_mnn_android "${CMAKE_BINARY_DIR}/_deps/mnn-${DEPZ_MNN_VERSION}-android-arm64")
  if(NOT EXISTS "${_depz_mnn_android}/lib/libMNN_Express.so")
    set(_depz_x "${CMAKE_BINARY_DIR}/_deps/mnn-android-x")
    file(REMOVE_RECURSE "${_depz_x}" "${_depz_mnn_android}")
    file(ARCHIVE_EXTRACT INPUT "${_depz_mnn_src_archive}" DESTINATION "${_depz_x}/src" PATTERNS "*/include/MNN/*")
    file(ARCHIVE_EXTRACT INPUT "${_depz_mnn_zip}" DESTINATION "${_depz_x}/zip"
         PATTERNS "${_depz_mnn_zip_strip}libMNN.so" "${_depz_mnn_zip_strip}libMNN_Express.so")
    file(GLOB _depz_inc LIST_DIRECTORIES true "${_depz_x}/src/*/include")
    file(MAKE_DIRECTORY "${_depz_mnn_android}/lib")
    file(COPY "${_depz_inc}/" DESTINATION "${_depz_mnn_android}/include")
    file(COPY "${_depz_x}/zip/${_depz_mnn_zip_strip}libMNN.so" "${_depz_x}/zip/${_depz_mnn_zip_strip}libMNN_Express.so"
         DESTINATION "${_depz_mnn_android}/lib")
    file(REMOVE_RECURSE "${_depz_x}")
  endif()
  set(DEPZ_MNN_DIR "${_depz_mnn_android}")
  message(STATUS "MNN ${DEPZ_MNN_VERSION}: alibaba's Android build (${_depz_mnn_zip_url})")
endif()

# DEPZ_MNN_TEST_BUILD: build MNN on another Linux host too (the x86-64 dev PC), for the
# mnn plugin's tests only (engine-level parity, the loader); there is no mnn pack for
# such a host and nothing of that build ships.
option(DEPZ_MNN_TEST_BUILD "Build MNN on a Linux host without an mnn pack, for the tests only" OFF)
if(NOT DEPZ_MNN_DIR AND NOT (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$"))
  if((DEPZ_MNN_TEST_BUILD OR _depz_mnn_auto_test_build) AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(STATUS "MNN: a test build for ${CMAKE_SYSTEM_PROCESSOR} (DEPZ_MNN_TEST_BUILD; no mnn pack here, never shipped)")
  else()
    message(FATAL_ERROR "DEPZ_WITH_MNN: MNN is built here only for Linux aarch64 (DEPZ_MNN_TEST_BUILD: "
            "another Linux host, for the tests); on ${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_PROCESSOR} take "
            "alibaba's release build (DEPZ_MNN_DIR)")
  endif()
endif()


if(DEPZ_MNN_DIR)
  set(_depz_mnn_prefix "${DEPZ_MNN_DIR}")
else()
  # Built once per machine into the shared prefix (above); every build folder (and every
  # worktree) reuses it. The first builder holds `flock <prefix>.lock`; the others wait.
  set(_depz_mnn_prefix "${_depz_mnn_shared}")
  if(NOT EXISTS "${_depz_mnn_stamp}")
    include(FetchContent)
    if(DEPZ_MNN_ARCHIVE)
      set(_depz_mnn_url "file://${DEPZ_MNN_ARCHIVE}")
    else()
      set(_depz_mnn_url "https://github.com/alibaba/MNN/archive/refs/tags/${DEPZ_MNN_VERSION}.tar.gz")
    endif()
    include(${CMAKE_CURRENT_LIST_DIR}/DepzFetch.cmake)
    depz_fetch_archive(depz_mnn_src OUT _depz_mnn_src_archive  # retried; cmake/DepzFetch.cmake
      URL "${_depz_mnn_url}"
      SHA256 ${DEPZ_MNN_SHA256})
    FetchContent_Declare(depz_mnn_src
      URL "${_depz_mnn_src_archive}"
      URL_HASH SHA256=${DEPZ_MNN_SHA256}
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
      SOURCE_SUBDIR do-not-add)  # built on its own below, not as a part of this project
    FetchContent_MakeAvailable(depz_mnn_src)
    file(MAKE_DIRECTORY "${DEPZ_NATIVE_DEPS_DIR}")
    set(_depz_mnn_build "${CMAKE_BINARY_DIR}/_deps/mnn-build")
    set(_depz_mnn_log "${CMAKE_BINARY_DIR}/_deps/mnn-build.log")
    string(REPLACE ";" " " _depz_opts "${_depz_mnn_all_options}")
    # One script, run under the lock: it builds only when the stamp is still missing.
    # The library is stripped (libMNN.so ships in the package).
    file(WRITE "${CMAKE_BINARY_DIR}/_deps/build-mnn.sh"
"set -e
[ -f '${_depz_mnn_stamp}' ] && exit 0
'${CMAKE_COMMAND}' -S '${depz_mnn_src_SOURCE_DIR}' -B '${_depz_mnn_build}' -G '${CMAKE_GENERATOR}' \\
  -DCMAKE_C_COMPILER='${CMAKE_C_COMPILER}' -DCMAKE_CXX_COMPILER='${CMAKE_CXX_COMPILER}' ${_depz_mnn_toolchain} \\
  -DCMAKE_INSTALL_PREFIX='${_depz_mnn_prefix}' ${_depz_opts}
'${CMAKE_COMMAND}' --build '${_depz_mnn_build}' -j ${DEPZ_DEPS_JOBS}
'${CMAKE_COMMAND}' --install '${_depz_mnn_build}' --strip
printf %s '${_depz_mnn_key}' > '${_depz_mnn_stamp}'
")
    find_program(_depz_flock flock)
    message(STATUS "MNN ${DEPZ_MNN_VERSION}: building libMNN.so into ${_depz_mnn_prefix} (once per machine; -j${DEPZ_DEPS_JOBS})")
    if(_depz_flock)
      set(_depz_run ${_depz_flock} "${_depz_mnn_prefix}.lock" sh "${CMAKE_BINARY_DIR}/_deps/build-mnn.sh")
    else()
      set(_depz_run sh "${CMAKE_BINARY_DIR}/_deps/build-mnn.sh")
    endif()
    execute_process(COMMAND ${_depz_run} OUTPUT_FILE "${_depz_mnn_log}" ERROR_FILE "${_depz_mnn_log}"
                    RESULT_VARIABLE _depz_rc)
    if(NOT _depz_rc EQUAL 0)
      message(FATAL_ERROR "MNN: build failed (${_depz_mnn_log})")
    endif()
  endif()
endif()

# The version of the headers found, against the pin (a prebuilt DEPZ_MNN_DIR too).
set(_depz_mnn_define "${_depz_mnn_prefix}/include/MNN/MNNDefine.h")
if(NOT EXISTS "${_depz_mnn_define}")
  message(FATAL_ERROR "MNN: no include/MNN/MNNDefine.h in ${_depz_mnn_prefix}")
endif()
file(STRINGS "${_depz_mnn_define}" _depz_mnn_v REGEX "^#define MNN_VERSION_(MAJOR|MINOR|PATCH) ")
string(REGEX REPLACE ".*MAJOR ([0-9]+).*MINOR ([0-9]+).*PATCH ([0-9]+).*" "\\1.\\2.\\3" _depz_mnn_v "${_depz_mnn_v}")
if(NOT _depz_mnn_v STREQUAL DEPZ_MNN_VERSION)
  message(FATAL_ERROR "MNN: ${_depz_mnn_prefix} is MNN ${_depz_mnn_v}, not ${DEPZ_MNN_VERSION}")
endif()
find_library(DEPZ_MNN_LIBRARY NAMES MNN PATHS "${_depz_mnn_prefix}/lib" NO_DEFAULT_PATH NO_CACHE
             NO_CMAKE_FIND_ROOT_PATH REQUIRED)

add_library(depz_mnn INTERFACE)
target_include_directories(depz_mnn SYSTEM INTERFACE "${_depz_mnn_prefix}/include")
target_link_libraries(depz_mnn INTERFACE "${DEPZ_MNN_LIBRARY}")
# alibaba's Android build has the expression API (MNN/expr, the plugin's Module) in a library of its own
find_library(DEPZ_MNN_EXPRESS_LIBRARY NAMES MNN_Express PATHS "${_depz_mnn_prefix}/lib" NO_DEFAULT_PATH NO_CACHE
             NO_CMAKE_FIND_ROOT_PATH)
if(DEPZ_MNN_EXPRESS_LIBRARY)
  target_link_libraries(depz_mnn INTERFACE "${DEPZ_MNN_EXPRESS_LIBRARY}")
endif()
message(STATUS "MNN ${DEPZ_MNN_VERSION}: ${DEPZ_MNN_LIBRARY}")
