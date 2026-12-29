# SPDX-License-Identifier: Apache-2.0
#
# The recalibration's test seams (native-private src/recalibration/test_hooks.hpp) in a build
# of the tests: their code is in libdepz (its mark, the seams' messages, is in the file: what
# tools/native/make_dist.py verify refuses in a shipped library), yet no symbol of theirs is
# exported, and no client of the SDK names them.
#   cmake -DLIB=<libdepz> -DNM=<nm> -DCLIENTS=<dir|dir...> -P check_test_seams.cmake
find_program(GREP grep)
# mark_of(<text> <out>): lines of LIB holding the text. A library of the tests is 180 MB: 0.4 s
# with grep, 11 s with file(STRINGS), which is what a machine without grep takes.
function(mark_of text out)
  if(GREP)
    execute_process(COMMAND ${GREP} -a -c -F "${text}" "${LIB}" OUTPUT_VARIABLE count RESULT_VARIABLE rc
                    OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(rc GREATER 1 OR NOT count MATCHES "^[0-9]+$")
      message(FATAL_ERROR "${GREP} failed on ${LIB}: ${rc}")
    endif()
  else()
    file(STRINGS "${LIB}" lines REGEX "${text}")
    list(LENGTH lines count)
  endif()
  set(${out} ${count} PARENT_SCOPE)
endfunction()

mark_of("recalibration test seam: " marks)
if(NOT marks)
  message(FATAL_ERROR "${LIB}: no mark of the test seams (a build of the tests must have them)")
endif()
# the usbfs backend's test seam (src/platform/usbfs.hpp, usbfs::testing; Linux and Android: -DUSBFS=1)
if(USBFS)
  mark_of("usbfs test seam: " usbfs_marks)
  if(NOT usbfs_marks)
    message(FATAL_ERROR "${LIB}: no mark of the usbfs test seam (a build of the tests must have it)")
  endif()
endif()

if(NM)
  execute_process(COMMAND ${NM} -D --defined-only "${LIB}" OUTPUT_VARIABLE dynamic RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "${NM} -D failed on ${LIB}")
  endif()
  string(REGEX MATCHALL "[^\n]*(testing|set_hooks|apply_now)[^\n]*" exported "${dynamic}")
  if(exported)
    message(FATAL_ERROR "${LIB} exports a test seam: ${exported}")
  endif()
endif()

string(REPLACE "|" ";" CLIENTS "${CLIENTS}")
foreach(dir IN LISTS CLIENTS)
  file(GLOB_RECURSE files "${dir}/*.py" "${dir}/*.pyi" "${dir}/*.cpp" "${dir}/*.hpp" "${dir}/*.h" "${dir}/*.cs"
       "${dir}/*.ts" "${dir}/*.rs" "${dir}/*.java" "${dir}/*.swift" "${dir}/*.kt")
  if(NOT files)
    message(FATAL_ERROR "${dir}: no source file to check")
  endif()
  foreach(f IN LISTS files)
    file(READ "${f}" text)
    if(text MATCHES "recal_test_hooks|test_hooks\\.hpp|recal::testing|DEPZ_RECAL_TEST_HOOKS|usbfs::testing|DEPZ_USBFS_TEST_SEAM")
      message(FATAL_ERROR "${f} reaches a test seam (the recalibration's or the usbfs backend's)")
    endif()
  endforeach()
endforeach()
message(STATUS "the test seams: in this build, not exported, named by no client")
