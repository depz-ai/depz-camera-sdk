# SPDX-License-Identifier: Apache-2.0
#
# A minimal OpenCV: core, imgproc and imgcodecs (JPEG only, with OpenCV's own
# libjpeg-turbo) for decoding and resampling frames, features2d and calib3d (with
# flann, which calib3d needs) for the recalibration's matcher; static and position independent,
# linked into libdepz. The reference decodes with cv2.imdecode and rectifies with
# cv2.remap: bit-exactness depends on calling the same code, so nothing of it is
# reimplemented (contracts/sdk/porting.md, "Decoding and rectifying").
#
# Two ways to get it, both without a system package:
#   - default: the source archive of OpenCV 4.14.0 (the reference's, REFERENCE_ENV.json),
#     pinned by its SHA-256, downloaded at configure time and built once per machine into
#     DEPZ_NATIVE_DEPS_DIR (~/.cache/depz-native-deps/opencv-4.14.0-<hash>; about a minute
#     at -j6), under `flock <prefix>.lock`; every build folder and worktree reuses it.
#     DEPZ_OPENCV_ARCHIVE names a local copy of the same archive (the hash is checked).
#     One line of it is changed (opencv_lasting_codecs.cmake).
#   - DEPZ_OPENCV_DIR: an OpenCV already built with this file's options (the folder of
#     its OpenCVConfig.cmake): find_package only, nothing is built.
#
# DEPZ_OPENCV_EXTRA_MODULES (a list, normally empty): modules a build needs beyond these; they are part of the
# prefix's key, so a build without them keeps its own prefix.
#
# Result: the target depz_opencv (an interface library: opencv_core, opencv_imgproc,
# opencv_imgcodecs, opencv_flann, opencv_features2d, opencv_calib3d with their static
# 3rdparty libraries, the headers as SYSTEM).
include_guard(GLOBAL)
include(${CMAKE_CURRENT_LIST_DIR}/NeutralPaths.cmake)

set(DEPZ_OPENCV_VERSION 4.14.0)
set(DEPZ_OPENCV_SHA256 ee8fb9b30eb60850431b4656447080e3737b56e45719c92b67f245950609f86e)
set(DEPZ_OPENCV_ARCHIVE "" CACHE FILEPATH "A local copy of opencv-${DEPZ_OPENCV_VERSION}.tar.gz (hash checked)")
set(DEPZ_OPENCV_DIR "" CACHE PATH "A prebuilt minimal OpenCV (the folder of its OpenCVConfig.cmake)")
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

# The JPEG decoder's SIMD (libjpeg-turbo's, assembled by NASM). Decoding is bit-exact
# with and without it (the recording family's decoded_sha256); AUTO takes it when nasm
# is on the PATH. The choice is resolved here and is part of the prefix's hash, so a
# build with SIMD and one without never share a prefix; DEPZ_OPENCV_JPEG_SIMD_ON tells
# the tests which one this is (ctest label jpeg-simd / jpeg-no-simd).
set(DEPZ_OPENCV_JPEG_SIMD AUTO CACHE STRING "libjpeg-turbo's SIMD in OpenCV: AUTO (when nasm is found), ON, OFF")
set_property(CACHE DEPZ_OPENCV_JPEG_SIMD PROPERTY STRINGS AUTO ON OFF)
if(DEPZ_OPENCV_JPEG_SIMD STREQUAL "AUTO")
  find_program(DEPZ_NASM NAMES nasm yasm)
  if(DEPZ_NASM AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|i.86|x86)$")
    set(DEPZ_OPENCV_JPEG_SIMD_ON ON)
  elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64|arm.*)$")
    set(DEPZ_OPENCV_JPEG_SIMD_ON ON)  # Neon: C intrinsics, no assembler needed
  else()
    set(DEPZ_OPENCV_JPEG_SIMD_ON OFF)
  endif()
elseif(DEPZ_OPENCV_JPEG_SIMD)
  set(DEPZ_OPENCV_JPEG_SIMD_ON ON)
else()
  set(DEPZ_OPENCV_JPEG_SIMD_ON OFF)
endif()

set(_depz_opencv_extra "")
foreach(_module IN LISTS DEPZ_OPENCV_EXTRA_MODULES)
  string(APPEND _depz_opencv_extra ",${_module}")
endforeach()

# The OpenCV build: only what the SDK calls; no system library, no download of its own
# (no IPP binaries), no Python / Java / apps / tests.
set(_depz_opencv_options
  -DENABLE_LIBJPEG_TURBO_SIMD=${DEPZ_OPENCV_JPEG_SIMD_ON}
  -DCMAKE_BUILD_TYPE=Release
  -DBUILD_SHARED_LIBS=OFF
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON
  -DBUILD_LIST=core,imgproc,imgcodecs,flann,features2d,calib3d${_depz_opencv_extra}
  -DBUILD_JPEG=ON -DWITH_JPEG=ON -DBUILD_ZLIB=ON
  -DWITH_PNG=OFF -DWITH_SPNG=OFF -DWITH_TIFF=OFF -DWITH_WEBP=OFF -DWITH_OPENJPEG=OFF -DWITH_JASPER=OFF
  -DWITH_OPENEXR=OFF -DWITH_AVIF=OFF -DWITH_JPEGXL=OFF -DWITH_GDAL=OFF -DWITH_GDCM=OFF
  -DWITH_IMGCODEC_HDR=OFF -DWITH_IMGCODEC_SUNRASTER=OFF -DWITH_IMGCODEC_PXM=OFF -DWITH_IMGCODEC_PFM=OFF
  -DWITH_IMGCODEC_GIF=OFF
  -DWITH_IPP=OFF -DWITH_ITT=OFF -DWITH_OPENCL=OFF -DWITH_LAPACK=OFF -DWITH_EIGEN=OFF -DWITH_TBB=OFF
  -DWITH_OPENMP=OFF -DWITH_PROTOBUF=OFF -DWITH_FFMPEG=OFF -DWITH_GSTREAMER=OFF -DWITH_V4L=OFF
  -DWITH_GTK=OFF -DWITH_QT=OFF -DWITH_VA=OFF -DWITH_CUDA=OFF -DWITH_ADE=OFF -DWITH_KLEIDICV=OFF
  -DWITH_CAROTENE=OFF -DWITH_FASTCV=OFF -DWITH_OPENVINO=OFF -DWITH_1394=OFF -DWITH_OBSENSOR=OFF
  -DWITH_QUIRC=OFF -DWITH_FLATBUFFERS=OFF
  -DBUILD_TESTS=OFF -DBUILD_PERF_TESTS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_opencv_apps=OFF -DBUILD_DOCS=OFF
  -DBUILD_JAVA=OFF -DBUILD_opencv_python3=OFF -DBUILD_opencv_python_bindings_generator=OFF
  -DBUILD_opencv_java_bindings_generator=OFF -DBUILD_opencv_js_bindings_generator=OFF
  -DBUILD_opencv_objc_bindings_generator=OFF -DOPENCV_GENERATE_PKGCONFIG=OFF -DCV_TRACE=OFF
  -DOPENCV_ENABLE_NONFREE=OFF -DBUILD_WITH_STATIC_CRT=OFF -DINSTALL_CREATE_DISTRIB=OFF)
# MSVC: OpenCV is linked into depz.dll, so its std::mutex objects follow the SDK's rule
# (CMakeLists.txt: _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR, a host's older msvcp140). Part of the key.
if(MSVC)
  list(APPEND _depz_opencv_options -DOPENCV_EXTRA_CXX_FLAGS=/D_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)
endif()
# Android (the NDK's toolchain): none of OpenCV's Android projects, samples (their CMake needs the
# SDK's Gradle helpers) or Android camera / media modules; the libraries are the same.
if(ANDROID)
  list(APPEND _depz_opencv_options -DBUILD_ANDROID_PROJECTS=OFF -DBUILD_ANDROID_EXAMPLES=OFF
       -DBUILD_FAT_JAVA_LIB=OFF -DWITH_ANDROID_MEDIANDK=OFF -DWITH_ANDROID_NATIVE_CAMERA=OFF)
endif()

# iOS: OpenCV's iOS conversions (UIKit) and camera are not of use here; an app's own OpenCV does not meet ours.
if(IOS)
  list(APPEND _depz_opencv_options -DAPPLE_FRAMEWORK=OFF -DCPU_BASELINE=DETECT -DWITH_AVFOUNDATION=OFF -DWITH_CAP_IOS=OFF
       -DBUILD_opencv_world=OFF)
endif()

# WebAssembly (Emscripten; packages/depz-camera-sdk-web): the same libraries on one thread, with
# WebAssembly's SIMD and exceptions as the rest of the module; no programs, no position independent
# code. The flags are part of the key. -include iterator: 4.14.0's stereo_geom.cpp uses
# std::back_inserter without it, and Emscripten's libc++ no longer brings it along.
if(EMSCRIPTEN)
  list(APPEND _depz_opencv_options -DENABLE_PIC=OFF -DWITH_PTHREADS_PF=OFF -DCV_ENABLE_INTRINSICS=ON
       "-DCPU_BASELINE=" "-DCPU_DISPATCH=" -DBUILD_WASM_INTRIN_TESTS=OFF
       "'-DOPENCV_EXTRA_C_FLAGS=-msimd128 -fwasm-exceptions'" "'-DOPENCV_EXTRA_CXX_FLAGS=-msimd128 -fwasm-exceptions -include iterator'")
endif()

if(DEPZ_OPENCV_DIR)
  set(_depz_opencv_config_dir "${DEPZ_OPENCV_DIR}")
else()
  # Built once per machine into a shared prefix, keyed by the pinned version, the
  # compiler and the options; every build folder (and every worktree) reuses it.
  # The first builder holds `flock <prefix>.lock`; the others wait on it.
  # A cross build passes its CMAKE_TOOLCHAIN_FILE on (part of the key only then, so a
  # native build keeps its prefix): without it OpenCV takes the host's processor
  # (x86_64: SSE baseline, no Neon, and libjpeg-turbo looking for NASM, no SIMD).
  set(_depz_opencv_toolchain "")
  set(_depz_opencv_tc_key "")
  if(CMAKE_TOOLCHAIN_FILE)
    get_filename_component(_depz_opencv_tc "${CMAKE_TOOLCHAIN_FILE}" ABSOLUTE)
    file(SHA256 "${_depz_opencv_tc}" _depz_opencv_tc_hash)
    set(_depz_opencv_toolchain "-DCMAKE_TOOLCHAIN_FILE='${_depz_opencv_tc}'")
    set(_depz_opencv_tc_key ";${_depz_opencv_tc_hash}")
  endif()
  # No path of the machine that built it stays in the libraries (the SDK links OpenCV in): its sources and build
  # folder get neutral names (NeutralPaths.cmake: __FILE__ in its asserts), it is configured for the
  # neutral prefix /opencv (getBuildInformation's "Install to:") and installed into the real one afterwards, and
  # opencv_neutral_paths.cmake takes the folders out of the files it generates. The paths themselves are not part
  # of the key (every build folder would build its own), the rule's version is.
  set(_depz_opencv_paths_key ";neutral-paths-4")
  set(_depz_opencv_patch "${CMAKE_CURRENT_LIST_DIR}/opencv_lasting_codecs.cmake")
  file(SHA256 "${_depz_opencv_patch}" _depz_opencv_patch_hash)
  string(SHA256 _depz_opencv_key "${DEPZ_OPENCV_SHA256};${CMAKE_C_COMPILER};${CMAKE_CXX_COMPILER};${_depz_opencv_options}${_depz_opencv_tc_key}${_depz_opencv_paths_key};${_depz_opencv_patch_hash}")
  string(SUBSTRING "${_depz_opencv_key}" 0 16 _depz_opencv_hash)
  set(_depz_opencv_install "${DEPZ_NATIVE_DEPS_DIR}/opencv-${DEPZ_OPENCV_VERSION}-${_depz_opencv_hash}")
  set(_depz_opencv_stamp "${_depz_opencv_install}/depz-opencv.stamp")
  if(NOT EXISTS "${_depz_opencv_stamp}")
    include(FetchContent)
    if(DEPZ_OPENCV_ARCHIVE)
      set(_depz_opencv_url "file://${DEPZ_OPENCV_ARCHIVE}")
    else()
      set(_depz_opencv_url "https://github.com/opencv/opencv/archive/refs/tags/${DEPZ_OPENCV_VERSION}.tar.gz")
    endif()
    include(${CMAKE_CURRENT_LIST_DIR}/DepzFetch.cmake)
    depz_fetch_archive(depz_opencv_src OUT _depz_opencv_src_archive  # retried; cmake/DepzFetch.cmake
      URL "${_depz_opencv_url}"
      SHA256 ${DEPZ_OPENCV_SHA256})
    FetchContent_Declare(depz_opencv_src
      URL "${_depz_opencv_src_archive}"
      URL_HASH SHA256=${DEPZ_OPENCV_SHA256}
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
      PATCH_COMMAND ${CMAKE_COMMAND} -P ${_depz_opencv_patch}
      SOURCE_SUBDIR do-not-add)  # built on its own below, not as a part of this project
    FetchContent_MakeAvailable(depz_opencv_src)
    file(MAKE_DIRECTORY "${DEPZ_NATIVE_DEPS_DIR}")
    set(_depz_opencv_build "${CMAKE_BINARY_DIR}/_deps/opencv-build")
    set(_depz_opencv_log "${CMAKE_BINARY_DIR}/_deps/opencv-build.log")
    set(_depz_opencv_neutral "${CMAKE_CURRENT_LIST_DIR}/opencv_neutral_paths.cmake")
    depz_neutral_path_options(_depz_opencv_map_src "${depz_opencv_src_SOURCE_DIR}" opencv)
    depz_neutral_path_options(_depz_opencv_map_build "${_depz_opencv_build}" opencv-build)
    set(_depz_opencv_map "${_depz_opencv_map_src} ${_depz_opencv_map_build}")
    string(REPLACE ";" " " _depz_opts "${_depz_opencv_options}")
    # One script, run under the lock: it builds only when the stamp is still missing.
    if(CMAKE_HOST_WIN32)
      set(_depz_opencv_toolchain_cmake "")  # the toolchain file as a CMake argument (no shell quotes)
      if(_depz_opencv_tc)
        set(_depz_opencv_toolchain_cmake "[[-DCMAKE_TOOLCHAIN_FILE=${_depz_opencv_tc}]]")
      endif()
      # Windows has no sh and no flock: the same steps as a CMake script, under
      # file(LOCK); --config Release for the multi-config generators (Visual Studio).
      file(WRITE "${CMAKE_BINARY_DIR}/_deps/build-opencv.cmake"
"file(LOCK [[${_depz_opencv_install}.lock]] GUARD PROCESS TIMEOUT 7200)
if(EXISTS [[${_depz_opencv_stamp}]])
  return()
endif()
execute_process(COMMAND [[${CMAKE_COMMAND}]] -S [[${depz_opencv_src_SOURCE_DIR}]] -B [[${_depz_opencv_build}]]
  -G [[${CMAKE_GENERATOR}]] [[-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}]] [[-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}]]
  -DCMAKE_INSTALL_PREFIX=C:/opencv [[-DOPENCV_EXTRA_C_FLAGS=${_depz_opencv_map}]] ${_depz_opts}
  [[-DOPENCV_EXTRA_CXX_FLAGS=/D_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR ${_depz_opencv_map}]] ${_depz_opencv_toolchain_cmake}
  COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND [[${CMAKE_COMMAND}]] [[-DBUILD=${_depz_opencv_build}]] -P [[${_depz_opencv_neutral}]] COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND [[${CMAKE_COMMAND}]] --build [[${_depz_opencv_build}]] --config Release
  -j ${DEPZ_DEPS_JOBS} COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND [[${CMAKE_COMMAND}]] --install [[${_depz_opencv_build}]] --config Release
  --prefix [[${_depz_opencv_install}]] COMMAND_ERROR_IS_FATAL ANY)
file(WRITE [[${_depz_opencv_stamp}]] [[${_depz_opencv_key}]])
")
      set(_depz_run "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/_deps/build-opencv.cmake")
    endif()
    file(WRITE "${CMAKE_BINARY_DIR}/_deps/build-opencv.sh"
"set -e
[ -f '${_depz_opencv_stamp}' ] && exit 0
'${CMAKE_COMMAND}' -S '${depz_opencv_src_SOURCE_DIR}' -B '${_depz_opencv_build}' -G '${CMAKE_GENERATOR}' \\
  -DCMAKE_C_COMPILER='${CMAKE_C_COMPILER}' -DCMAKE_CXX_COMPILER='${CMAKE_CXX_COMPILER}' ${_depz_opencv_toolchain} \\
  -DCMAKE_INSTALL_PREFIX=/opencv '-DCMAKE_C_FLAGS=${_depz_opencv_map}' '-DCMAKE_CXX_FLAGS=${_depz_opencv_map}' ${_depz_opts}
'${CMAKE_COMMAND}' -DBUILD='${_depz_opencv_build}' -P '${_depz_opencv_neutral}'
'${CMAKE_COMMAND}' --build '${_depz_opencv_build}' -j ${DEPZ_DEPS_JOBS}
'${CMAKE_COMMAND}' --install '${_depz_opencv_build}' --prefix '${_depz_opencv_install}'
printf %s '${_depz_opencv_key}' > '${_depz_opencv_stamp}'
")
    find_program(_depz_flock flock)
    message(STATUS "OpenCV ${DEPZ_OPENCV_VERSION}: building core, imgproc, imgcodecs, flann, features2d, calib3d into ${_depz_opencv_install} (once per machine; -j${DEPZ_DEPS_JOBS})")
    if(CMAKE_HOST_WIN32)
      # _depz_run: set above
    elseif(_depz_flock)
      set(_depz_run ${_depz_flock} "${_depz_opencv_install}.lock" sh "${CMAKE_BINARY_DIR}/_deps/build-opencv.sh")
    else()
      set(_depz_run sh "${CMAKE_BINARY_DIR}/_deps/build-opencv.sh")
    endif()
    execute_process(COMMAND ${_depz_run} OUTPUT_FILE "${_depz_opencv_log}" ERROR_FILE "${_depz_opencv_log}"
                    RESULT_VARIABLE _depz_rc)
    if(NOT _depz_rc EQUAL 0)
      message(FATAL_ERROR "OpenCV: build failed (${_depz_opencv_log})")
    endif()
  endif()
  # The config beside its OpenCVModules.cmake: on Windows the prefix's top folder also
  # holds the "Windows pack" wrapper config, which looks for vc<N>/lib or, only with
  # OpenCV_STATIC, vc<N>/staticlib (x64/vc17/staticlib/ here).
  file(GLOB_RECURSE _depz_opencv_modules "${_depz_opencv_install}/OpenCVModules.cmake")
  list(GET _depz_opencv_modules 0 _depz_opencv_config)
  get_filename_component(_depz_opencv_config_dir "${_depz_opencv_config}" DIRECTORY)
endif()

# This prefix, not the one an earlier configure cached (the options or the pin changed).
set(OpenCV_DIR "${_depz_opencv_config_dir}" CACHE PATH "The minimal OpenCV's config (cmake/OpenCV.cmake)" FORCE)
find_package(OpenCV ${DEPZ_OPENCV_VERSION} EXACT REQUIRED CONFIG
  COMPONENTS core imgproc imgcodecs flann features2d calib3d ${DEPZ_OPENCV_EXTRA_MODULES}
  PATHS "${_depz_opencv_config_dir}" NO_DEFAULT_PATH)

add_library(depz_opencv INTERFACE)
# Its headers' asserts name the header: the prefix lies in the home folder of whoever builds.
if(NOT DEPZ_OPENCV_DIR)
  depz_neutral_path_options(_depz_opencv_headers "${_depz_opencv_install}" opencv)
  target_compile_options(depz_opencv INTERFACE "$<$<COMPILE_LANGUAGE:C,CXX,OBJC,OBJCXX>:${_depz_opencv_headers}>")
endif()
target_link_libraries(depz_opencv INTERFACE opencv_core opencv_imgproc opencv_imgcodecs opencv_flann
                      opencv_features2d opencv_calib3d)
foreach(_module IN LISTS DEPZ_OPENCV_EXTRA_MODULES)
  target_link_libraries(depz_opencv INTERFACE opencv_${_module})
endforeach()
