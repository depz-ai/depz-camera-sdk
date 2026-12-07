# SPDX-License-Identifier: Apache-2.0
#
# An installed SDK used as a program of your own uses it: the examples of
# share/depz/examples built against PREFIX through its CMake package and (not on Windows)
# through their Makefile, on its own and through pkg-config, then run.
#
#   cmake -DPREFIX=<installed SDK> -DWORK=<empty folder> [-DRECORDING=<tiny_stereo.mkv>]
#         [-DGENERATOR=<cmake generator>] [-DCLOSED=ON] -P check_installed.cmake
#
# - list_cameras / list_cameras_cpp: run, "<n> camera(s)" (no camera needed);
# - custom_stage_c / custom_stage: an own stage on the synthetic source, checked by the program;
# - depth_to_disk / depth_to_disk_cpp (CLOSED, RECORDING given and DEPTH not OFF): the
#   recording's depth on disk, checked file by file (examples/check_depth_to_disk.cmake);
# - bin/depz engines list: every pack listed, nothing installed needed; bin/depz --version.
# With INSTALL_FROM=<build folder>: first `cmake --install <build> --prefix PREFIX`.
# BUILD_DEPS: the build's third-party folders ("|"-joined; the machine that built it: the
# native-deps cache) the install takes files from. One that is not on this host (a build tree
# copied to another machine to run its tests, F-arm-16) skips the test, said ("DEPZ_SKIP: ",
# ctest's SKIP_REGULAR_EXPRESSION); where it exists a file missing in it still fails.
# LIBDIR: the libraries' folder under PREFIX (the build's GNUInstallDirs CMAKE_INSTALL_LIBDIR:
# lib, or lib64 on the distributions that use it); not given: lib, else lib64, whichever holds
# the pkg-config files.
cmake_minimum_required(VERSION 3.16)
foreach(v PREFIX WORK)
  if(NOT ${v})
    message(FATAL_ERROR "check_installed.cmake: -D${v}=... missing")
  endif()
endforeach()
if(INSTALL_FROM AND BUILD_DEPS)
  string(REPLACE "|" ";" _deps "${BUILD_DEPS}")
  foreach(d IN LISTS _deps)
    if(d AND NOT EXISTS "${d}")
      message("DEPZ_SKIP: the build's third-party folder ${d} is not on this host (a build tree "
              "copied from the machine that built it): cmake --install takes its files from there")
      return()
    endif()
  endforeach()
endif()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
if(INSTALL_FROM)
  file(REMOVE_RECURSE "${PREFIX}")
  execute_process(COMMAND "${CMAKE_COMMAND}" --install "${INSTALL_FROM}" --prefix "${PREFIX}" COMMAND_ERROR_IS_FATAL ANY
                  OUTPUT_QUIET)
endif()
set(examples "${PREFIX}/share/depz/examples")
# The depth check beside this script (installed: share/depz/examples/check/) or in the source tree.
set(depth_check "${CMAKE_CURRENT_LIST_DIR}/check_depth_to_disk.cmake")
if(NOT EXISTS "${depth_check}")
  set(depth_check "${CMAKE_CURRENT_LIST_DIR}/../examples/check_depth_to_disk.cmake")
endif()
if(NOT EXISTS "${examples}/CMakeLists.txt")
  message(FATAL_ERROR "${examples}: no examples project")
endif()

function(run_checked name)  # name exe args... ; output must match EXPECT
  cmake_parse_arguments(ARG "" "EXPECT" "COMMAND" ${ARGN})
  execute_process(COMMAND ${ARG_COMMAND} RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 120)
  message("[${name}] ${out}${err}")
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "${name}: exit ${rc}")
  endif()
  if(ARG_EXPECT AND NOT "${out}" MATCHES "${ARG_EXPECT}")
    message(FATAL_ERROR "${name}: the output does not match ${ARG_EXPECT}")
  endif()
endfunction()

# Windows: the programs find the DLLs beside them (the project copies them) or on PATH.
if(WIN32)
  set(ENV{PATH} "${PREFIX}/bin;$ENV{PATH}")
endif()

function(run_examples dir how)
  if(WIN32)
    set(x ".exe")
  else()
    set(x "")
  endif()
  # The scan of the closed build reads each attached camera's flash (requests to the camera):
  # run only with the leave of DEPZ_TEST_CAMERA_SCAN (a machine with no camera, a CI runner),
  # as tests/hardware_gate.cmake asks of every test; the open build reads sysfs alone.
  if(NOT CLOSED OR "$ENV{DEPZ_TEST_CAMERA_SCAN}" STREQUAL "1")
    run_checked("${how} list_cameras" COMMAND "${dir}/list_cameras${x}" EXPECT "[0-9]+ camera\\(s\\)")
    run_checked("${how} list_cameras_cpp" COMMAND "${dir}/list_cameras_cpp${x}" EXPECT "[0-9]+ camera\\(s\\)")
  else()
    message(STATUS "${how} list_cameras: built, not run (the closed build's scan reads the cameras: DEPZ_TEST_CAMERA_SCAN=1)")
  endif()
  run_checked("${how} custom_stage_c" COMMAND "${dir}/custom_stage_c${x}" EXPECT "stage info: .*\"frames\": 3")
  run_checked("${how} custom_stage" COMMAND "${dir}/custom_stage${x}" EXPECT "the left eye unchanged: yes")
  if(CLOSED AND RECORDING AND NOT DEPTH STREQUAL "OFF")
    foreach(p depth_to_disk depth_to_disk_cpp)
      execute_process(COMMAND "${CMAKE_COMMAND}" -DPROGRAM=${dir}/${p}${x} -DOUT=${WORK}/${how}-${p}
                              -DRECORDING=${RECORDING} -P "${depth_check}"
                      RESULT_VARIABLE rc)
      if(NOT rc EQUAL 0)
        message(FATAL_ERROR "${how} ${p}: depth on disk checked: failed")
      endif()
    endforeach()
  endif()
endfunction()

# The libraries' folder under PREFIX (LIBDIR given by the test; not given: lib, else lib64).
if(NOT LIBDIR)
  set(LIBDIR lib)
  if(NOT EXISTS "${PREFIX}/lib" AND EXISTS "${PREFIX}/lib64")
    set(LIBDIR lib64)
  endif()
endif()

# ---- CMake: find_package(depz) --------------------------------------------------------
set(gen_args "")
if(GENERATOR)
  set(gen_args -G "${GENERATOR}")
endif()
# A libdir other than lib (lib64): CMake searches <prefix>/lib64/cmake only where the platform
# says so (FIND_LIBRARY_USE_LIB64_PATHS: a lib64 distribution, not Debian or Ubuntu; a cache
# variable cannot turn it on), so the package's folder is named as a prefix of its own too. What
# the test checks is unchanged: the installed depzConfig.cmake, its import prefix from lib64 and
# the examples built and run against it.
set(prefix_path "${PREFIX}")
if(NOT LIBDIR STREQUAL "lib")
  set(prefix_path "${PREFIX};${PREFIX}/${LIBDIR}/cmake")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" -S "${examples}" -B "${WORK}/cmake" ${gen_args}
                        "-DCMAKE_PREFIX_PATH=${prefix_path}" -DCMAKE_BUILD_TYPE=Release
                RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "configure the examples against ${PREFIX}: ${out}${err}")
endif()
if(NOT out MATCHES "DEPZ SDK [0-9]")
  message(FATAL_ERROR "find_package(depz) reported no version: ${out}")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" --build "${WORK}/cmake" --config Release RESULT_VARIABLE rc
                OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "build the examples: ${out}${err}")
endif()
if(EXISTS "${WORK}/cmake/Release/list_cameras.exe")
  set(cmake_bin "${WORK}/cmake/Release")  # a multi-config generator
else()
  set(cmake_bin "${WORK}/cmake")
endif()
# Windows: the copied layout (the DLLs and depz-engines\ beside the programs) holds the SDK's
# plugins - without them a program that does not have the SDK's bin\ on PATH has no neural engine.
if(WIN32 AND EXISTS "${PREFIX}/bin/depz-engines")
  file(GLOB shipped RELATIVE "${PREFIX}/bin/depz-engines" "${PREFIX}/bin/depz-engines/*.dll")
  if(NOT shipped)
    message(FATAL_ERROR "the SDK's bin/depz-engines holds no plugin")
  endif()
  foreach(f ${shipped})
    if(NOT EXISTS "${cmake_bin}/depz-engines/${f}")
      message(FATAL_ERROR "the examples' copied layout lacks depz-engines/${f} beside the programs (${cmake_bin})")
    endif()
  endforeach()
  message(STATUS "copied layout: ${shipped} beside the programs")
endif()
run_examples("${cmake_bin}" cmake)

# ---- make: the examples' Makefile, then pkg-config ------------------------------------
find_program(PKG_CONFIG_EXE NAMES pkg-config pkgconf)
find_program(MAKE_EXE NAMES make gmake)
if(WIN32)
  message(STATUS "make and pkg-config: not on Windows")
elseif(NOT MAKE_EXE)
  if(REQUIRE_PKG_CONFIG)
    message(FATAL_ERROR "make not found (REQUIRE_PKG_CONFIG)")
  endif()
  message(STATUS "make: skipped (make not found)")
else()
  # The Makefile runs no program it builds: the libraries through the loader's path variable.
  if(APPLE)
    set(ENV{DYLD_LIBRARY_PATH} "${PREFIX}/${LIBDIR}")
  else()
    set(ENV{LD_LIBRARY_PATH} "${PREFIX}/${LIBDIR}")
  endif()
  # In the installed SDK the Makefile takes the SDK's folders from its own place (relative:
  # PREFIX may hold a space and non-ASCII letters, F-x86-02 / F-arm-04); no pkg-config.
  unset(ENV{PKG_CONFIG_PATH})
  execute_process(COMMAND "${MAKE_EXE}" -C "${examples}" "OUT=${WORK}/make" "PKG_CONFIG=false"
                  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "build the examples with make in ${PREFIX}: ${out}${err}")
  endif()
  run_examples("${WORK}/make" make)
  if(NOT PKG_CONFIG_EXE)
    if(REQUIRE_PKG_CONFIG)
      message(FATAL_ERROR "pkg-config not found (REQUIRE_PKG_CONFIG)")
    endif()
    message(STATUS "pkg-config: skipped (pkg-config not found)")
  else()
    # The .pc files (DEPZ_SDK= : the Makefile through pkg-config). pkg-config prints paths
    # unquoted, older ones (0.29, pkgconf 1.4) split them at a space and escape non-ASCII
    # bytes: a prefix of other letters is reached through a link of ASCII ones (docs/c/guide.md
    # says so). CMake and the Makefile handle such a path themselves (above).
    set(pc_prefix "${PREFIX}")
    if(NOT PREFIX MATCHES "^[A-Za-z0-9_./+-]+$")
      string(SHA1 tag "${PREFIX}")
      string(SUBSTRING "${tag}" 0 12 tag)
      set(pc_prefix "/tmp/depz-sdk-${tag}")
      file(REMOVE "${pc_prefix}")
      file(CREATE_LINK "${PREFIX}" "${pc_prefix}" SYMBOLIC)
    endif()
    set(ENV{PKG_CONFIG_PATH} "${pc_prefix}/${LIBDIR}/pkgconfig")
    execute_process(COMMAND "${PKG_CONFIG_EXE}" --modversion depz-depth OUTPUT_VARIABLE pcver RESULT_VARIABLE rc
                    OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT rc EQUAL 0)
      message(FATAL_ERROR "pkg-config depz-depth: not found under ${PREFIX}/${LIBDIR}/pkgconfig")
    endif()
    message(STATUS "pkg-config depz-depth ${pcver}")
    execute_process(COMMAND "${MAKE_EXE}" -C "${examples}" "OUT=${WORK}/pkgconfig" "PKG_CONFIG=${PKG_CONFIG_EXE}" "DEPZ_SDK="
                    RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT rc EQUAL 0)
      message(FATAL_ERROR "build the examples with pkg-config: ${out}${err}")
    endif()
    run_examples("${WORK}/pkgconfig" pkg-config)
    if(NOT pc_prefix STREQUAL PREFIX)
      file(REMOVE "${pc_prefix}")
    endif()
  endif()
endif()

# ---- the command line ------------------------------------------------------------------
set(depz_cli "${PREFIX}/bin/depz")
if(WIN32)
  set(depz_cli "${depz_cli}.exe")
endif()
run_checked("depz engines list" COMMAND "${depz_cli}" engines list --engines-dir "${WORK}/engines" EXPECT "cpu")
run_checked("depz --version" COMMAND "${depz_cli}" --version EXPECT "^depz [0-9]+\\.[0-9]+\\.[0-9]+")
message(STATUS "the installed SDK at ${PREFIX}: checked")
