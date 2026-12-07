# SPDX-License-Identifier: Apache-2.0
#
# ctest cli.version: `depz --version` and `depz version` print "depz <VERSION>" and exit 0;
# an unknown command prints the usage on stderr and exits 2.
# cmake -DDEPZ=<the depz program> -DVERSION=<DEPZ_VERSION> -P check_cli_version.cmake

# (a dev build's version may carry "+local": "." and "+" escaped)
string(REGEX REPLACE "([.+])" "\\\\\\1" version_re "${VERSION}")
foreach(form "--version" "version")
  execute_process(COMMAND "${DEPZ}" ${form} RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "depz ${form}: exit ${rc} (want 0)\nstdout: ${out}\nstderr: ${err}")
  endif()
  if(NOT out MATCHES "^depz ${version_re}\r?\n$")
    message(FATAL_ERROR "depz ${form}: printed '${out}' (want 'depz ${VERSION}')")
  endif()
endforeach()
execute_process(COMMAND "${DEPZ}" no-such-command RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 2 OR NOT err MATCHES "usage: depz")
  message(FATAL_ERROR "depz no-such-command: exit ${rc} (want 2 and the usage on stderr)\nstderr: ${err}")
endif()
message(STATUS "depz ${VERSION}: --version, version and the usage exit as they should")
