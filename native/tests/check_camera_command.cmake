# SPDX-License-Identifier: Apache-2.0
#
# ctest cli.camera: the program depz-camera: its version and help, the exit codes of a wrong command,
# `check` on a computer without an engine (exit 5, the command that repairs it, JSON that parses, nothing
# written) and `prepare` of an unknown model (exit 2) or for hardware that is not there (exit 3), before any download.
# cmake -DDEPZ_CAMERA=<the program> -DVERSION=<DEPZ_VERSION> -DWORK=<a folder> -P check_camera_command.cmake

set(home "${WORK}/home")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${home}")
function(run want)
  execute_process(
    COMMAND ${CMAKE_COMMAND} -E env --unset=DEPZ_ENGINE_PATH --unset=XDG_DATA_HOME --unset=XDG_CACHE_HOME "HOME=${home}"
            "USERPROFILE=${home}" "LOCALAPPDATA=${home}" DEPZ_TEST_NO_DEVICES=1 "${DEPZ_CAMERA}" ${ARGN}
    RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
  if(NOT rc MATCHES "^(${want})$")
    message(FATAL_ERROR "depz-camera ${ARGN}: exit ${rc} (want ${want})\nstdout: ${out}\nstderr: ${err}")
  endif()
  set(out "${out}" PARENT_SCOPE)
  set(err "${err}" PARENT_SCOPE)
  set(rc "${rc}" PARENT_SCOPE)
endfunction()

run(0 --version)
if(NOT out STREQUAL "depz-camera ${VERSION}\n")
  message(FATAL_ERROR "depz-camera --version: printed '${out}'")
endif()
run(0 --help)
if(NOT out MATCHES "depz-camera check" OR NOT out MATCHES "depz-camera prepare")
  message(FATAL_ERROR "depz-camera --help: ${out}")
endif()
foreach(wrong "" "no-such-command" "check;--size;1x1" "prepare;--size;big" "prepare;--engine" "check;extra"
        "prepare;--engine;onnx-cpu;--all-for-this-machine")
  run(2 ${wrong})
endforeach()
run(2 prepare no-such-model)
if(NOT err MATCHES "lite-any-stereo")
  message(FATAL_ERROR "an unknown model does not name those there are: ${err}")
endif()
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" AND NOT EXISTS "/proc/device-tree/compatible")
  run(3 prepare --engine rknn-npu)  # no such hardware here: refused before any download and any licence
endif()
run("0|5" check --json)
string(JSON schema GET "${out}" schema)
string(JSON ok GET "${out}" ok)
if(NOT schema STREQUAL "depz.check/1" OR (ok AND NOT rc EQUAL 0) OR (NOT ok AND NOT rc EQUAL 5))
  message(FATAL_ERROR "depz-camera check --json: exit ${rc}, ${out}")
endif()
run("0|5" check)
string(FIND "${out}" "a file of this SDK is missing" damaged)  # an ARM Linux build without its MNN: no prepare helps
if(rc EQUAL 5 AND damaged EQUAL -1 AND NOT out MATCHES "-> depz-camera prepare")
  message(FATAL_ERROR "depz-camera check does not say what to do: ${out}")
endif()
# a package's launcher that is on no PATH: the commands it names can be typed
set(ENV{DEPZ_CAMERA_COMMAND} "npx @depz/camera-sdk")
run("0|5" check)
unset(ENV{DEPZ_CAMERA_COMMAND})
if(rc EQUAL 5 AND damaged EQUAL -1 AND (NOT out MATCHES "-> npx @depz/camera-sdk prepare" OR NOT out MATCHES "run: npx @depz/camera-sdk check"))
  message(FATAL_ERROR "depz-camera check through a launcher names a command that is not there: ${out}")
endif()
# a check that could not begin still gives a program JSON, with the reason
set(ENV{DEPZ_PROGRESS} "nonsense")
run(2 check --json)
unset(ENV{DEPZ_PROGRESS})
string(JSON code ERROR_VARIABLE no_json GET "${out}" error code)
if(NOT code STREQUAL "invalid_argument")
  message(FATAL_ERROR "depz-camera check --json that failed: ${no_json}, ${out}")
endif()
file(GLOB_RECURSE left "${home}/*")
if(left)
  message(FATAL_ERROR "depz-camera wrote ${left}")
endif()
message(STATUS "depz-camera ${VERSION}: the command line is as it should")
