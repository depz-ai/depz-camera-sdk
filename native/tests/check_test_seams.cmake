# SPDX-License-Identifier: Apache-2.0
#
# The recalibration's test seams (native-private src/recalibration/test_hooks.hpp) in a build
# of the tests: their code is in libdepz (its mark, the seams' messages, is in the file: what
# tools/native/make_dist.py verify refuses in a shipped library), yet no symbol of theirs is
# exported, and no client of the SDK names them.
#   cmake -DLIB=<libdepz> -DNM=<nm> -DCLIENTS=<dir|dir...> -P check_test_seams.cmake
file(STRINGS "${LIB}" marks REGEX "recalibration test seam: ")
if(NOT marks)
  message(FATAL_ERROR "${LIB}: no mark of the test seams (a build of the tests must have them)")
endif()
# the usbfs backend's test seam (src/platform/usbfs.hpp, usbfs::testing; Linux and Android: -DUSBFS=1)
if(USBFS)
  file(STRINGS "${LIB}" usbfs_marks REGEX "usbfs test seam: ")
  if(NOT usbfs_marks)
    message(FATAL_ERROR "${LIB}: no mark of the usbfs test seam (a build of the tests must have it)")
  endif()
endif()

if(NM)
  execute_process(COMMAND ${NM} -D --defined-only "${LIB}" OUTPUT_VARIABLE dynamic RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "${NM} -D failed on ${LIB}")
  endif()
  string(REGEX MATCHALL "[^\n]*(testing|set_hooks|apply_now|set_store_factory)[^\n]*" exported "${dynamic}")
  if(exported)
    message(FATAL_ERROR "${LIB} exports a test seam: ${exported}")
  endif()
endif()

string(REPLACE "|" ";" CLIENTS "${CLIENTS}")
foreach(dir IN LISTS CLIENTS)
  file(GLOB_RECURSE files "${dir}/*.py" "${dir}/*.pyi" "${dir}/*.cpp" "${dir}/*.hpp" "${dir}/*.h" "${dir}/*.cs"
       "${dir}/*.ts" "${dir}/*.rs" "${dir}/*.java" "${dir}/*.swift" "${dir}/*.kt")
  foreach(f IN LISTS files)
    file(READ "${f}" text)
    if(text MATCHES "recal_test_hooks|test_hooks\\.hpp|recal::testing|DEPZ_RECAL_TEST_HOOKS|usbfs::testing|DEPZ_USBFS_TEST_SEAM")
      message(FATAL_ERROR "${f} reaches a test seam (the recalibration's or the usbfs backend's)")
    endif()
  endforeach()
endforeach()
message(STATUS "the test seams: in this build, not exported, named by no client")
