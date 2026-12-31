# SPDX-License-Identifier: Apache-2.0
# Runs PROGRAM on RECORDING TIMES times, its main returning with a pipeline running: every run exits 0.
set(_bad 0)
foreach(_n RANGE 1 ${TIMES})
  execute_process(COMMAND "${PROGRAM}" "${RECORDING}" returns RESULT_VARIABLE _rc OUTPUT_QUIET ERROR_VARIABLE _err)
  if(NOT _rc EQUAL 0)
    math(EXPR _bad "${_bad} + 1")
    message(STATUS "run ${_n}: ${_rc} ${_err}")
  endif()
endforeach()
if(_bad)
  message(FATAL_ERROR "${_bad} of ${TIMES} runs did not end well")
endif()
message(STATUS "${TIMES} runs ended well")
