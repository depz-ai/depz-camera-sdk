# SPDX-License-Identifier: Apache-2.0
#
# Third-party code: FetchContent, every archive pinned by its SHA-256
# (contracts/sdk/porting.md lists the pins). The tests need these; the libraries
# need nlohmann/json (cmake/Json.cmake, included by the top CMakeLists.txt).
include(FetchContent)
include(${CMAKE_CURRENT_LIST_DIR}/Json.cmake)

# doctest 2.4.12 (MIT): the test programs.
include(${CMAKE_CURRENT_LIST_DIR}/DepzFetch.cmake)
depz_fetch_archive(doctest OUT _depz_doctest_archive  # retried; cmake/DepzFetch.cmake
  URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.12.tar.gz
  SHA256 73381c7aa4dee704bd935609668cf41880ea7f19fa0504a200e13b74999c2d70)
FetchContent_Declare(doctest
  URL "${_depz_doctest_archive}"
  URL_HASH SHA256=73381c7aa4dee704bd935609668cf41880ea7f19fa0504a200e13b74999c2d70
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  SOURCE_SUBDIR do-not-add)  # header only: no add_subdirectory of its CMake

FetchContent_MakeAvailable(doctest)

add_library(depz_doctest INTERFACE)
target_include_directories(depz_doctest SYSTEM INTERFACE "${doctest_SOURCE_DIR}")
