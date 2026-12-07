# SPDX-License-Identifier: Apache-2.0
#
# cmake -DLIB=<library> -DNAMESPACE=<C++ namespace, e.g. depz::controls> (-DNM=<nm> | -DDUMPBIN=<dumpbin>)
#       -P check_hidden_symbols.cmake
# No symbol of the C++ namespace is in the library's dynamic table: the code linked into several
# module libraries (depz_controls: libdepz, libdepz_inference, libdepz_depth) stays one hidden
# copy per library, so that no library's copy can stand in for another's (src/common/controls.hpp).
# check_exports.cmake says the same of every C++ symbol; this one names the hazard.
string(REPLACE "::" ";" parts "${NAMESPACE}")
set(itanium "")
set(msvc "")
foreach(p IN LISTS parts)
  string(LENGTH "${p}" n)
  string(APPEND itanium "${n}${p}")
  set(msvc "${p}@${msvc}")
endforeach()
# Itanium (Linux): _ZN4depz8controls...; MSVC (Windows): ?name@controls@depz@@...
set(pattern "${itanium}|@${msvc}@")
if(DUMPBIN)
  execute_process(COMMAND ${DUMPBIN} /nologo /exports ${LIB} OUTPUT_VARIABLE out RESULT_VARIABLE rc)
else()
  execute_process(COMMAND ${NM} -D --defined-only ${LIB} OUTPUT_VARIABLE out RESULT_VARIABLE rc)
endif()
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "listing the symbols of ${LIB} failed")
endif()
string(REGEX MATCHALL "[^\n]+" lines "${out}")
set(found "")
foreach(line IN LISTS lines)
  if(line MATCHES "${pattern}")
    string(STRIP "${line}" line)
    list(APPEND found "${line}")
  endif()
endforeach()
if(found)
  message(FATAL_ERROR "${LIB} exports symbols of ${NAMESPACE} (each module library must keep its own hidden copy): ${found}")
endif()
message(STATUS "${LIB}: no symbol of ${NAMESPACE} exported")
