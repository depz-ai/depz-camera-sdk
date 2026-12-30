# SPDX-License-Identifier: Apache-2.0
#
# A vectors family whose comparison another test program holds (tests/CMakeLists.txt,
# _depz_family_compared_by): the ctest entry parity.<family> runs those test cases and writes their
# result into the family's part of the parity report.
#
#   cmake -DPARITY=... -DCONTRACTS=... -DFAMILY=... -DREPORT=... -DPROGRAM=... -DCASES=<doctest filter>
#         -DCOUNT=<how many cases the filter names> -DBY=<what the report says> -P run_family_elsewhere.cmake
#
# doctest passes when a filter names no case: a renamed test case fails here, by COUNT.
if(NOT IS_DIRECTORY "${CONTRACTS}")  # the open tree alone; ctest: SKIP_REGULAR_EXPRESSION
  message("contracts not found: skipped")
  return()
endif()
execute_process(COMMAND "${PARITY}" --contracts "${CONTRACTS}" --family "${FAMILY}" --report "${REPORT}" -tc=families
                RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT rc EQUAL 77)  # the harness has no runner of its own for it (kSkipped); it counted the vectors
  message(FATAL_ERROR "parity --family ${FAMILY} ended with ${rc}, 77 expected (a runner of its own by now?):\n${out}")
endif()
execute_process(COMMAND "${PROGRAM}" "--test-case=${CASES}" RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
message("${out}")
set(ok FALSE)
if(rc EQUAL 0 AND out MATCHES "test cases: +${COUNT} \\| +${COUNT} passed \\| +0 failed")
  set(ok TRUE)
endif()
file(READ "${REPORT}" report)
string(JSON vectors GET "${report}" families 0 vectors)
if(ok)
  string(JSON report SET "${report}" families 0 passed ${vectors})
  string(JSON report SET "${report}" families 0 status "\"compared by ${BY}: passed\"")
else()
  string(JSON report SET "${report}" families 0 failed ${vectors})
  string(JSON report SET "${report}" families 0 status "\"compared by ${BY}: failed\"")
  string(JSON report SET "${report}" state "\"failed\"")
endif()
file(WRITE "${REPORT}" "${report}\n")
if(NOT ok)
  message(FATAL_ERROR "${FAMILY}: ${COUNT} passed test case(s) '${CASES}' of ${BY} expected, exit code ${rc}")
endif()
