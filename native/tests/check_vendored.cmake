# SPDX-License-Identifier: Apache-2.0
#
# cmake -DDIR=<third_party/onnxruntime-x.y.z> -P check_vendored.cmake
# Every file the README's table names has the SHA-256 the table gives.
file(READ "${DIR}/README.md" readme)
string(REGEX MATCHALL "\\| `([^`]+)` \\|[^|]*\\| `([0-9a-f]+)` \\|" rows "${readme}")
list(LENGTH rows n)
if(n LESS 2)
  message(FATAL_ERROR "${DIR}/README.md: no table of files and SHA-256")
endif()
foreach(row IN LISTS rows)
  string(REGEX REPLACE "^\\| `([^`]+)` .*" "\\1" path "${row}")
  string(REGEX REPLACE ".*\\| `([0-9a-f]+)` \\|$" "\\1" want "${row}")
  file(SHA256 "${DIR}/${path}" got)
  if(NOT got STREQUAL want)
    message(FATAL_ERROR "${DIR}/${path}: sha256 ${got}, the README pins ${want}")
  endif()
endforeach()
message(STATUS "${n} vendored files match their README")
