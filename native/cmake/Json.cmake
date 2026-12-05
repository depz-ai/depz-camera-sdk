# SPDX-License-Identifier: Apache-2.0
#
# nlohmann/json 3.12.0 (MIT), header only, pinned by its SHA-256: the one JSON
# library of the SDK - the libraries (error details), the closed part (the
# calibration JSON, contracts/calibration/sdk_json.md; the calibration storage's
# documents) and the tests (the contract vectors, the fixtures). Target:
# depz_json (an interface library: the include folder).
include_guard(GLOBAL)
include(FetchContent)

include(${CMAKE_CURRENT_LIST_DIR}/DepzFetch.cmake)
depz_fetch_archive(nlohmann_json OUT _depz_nlohmann_json_archive  # retried; cmake/DepzFetch.cmake
  URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  SHA256 42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa)
FetchContent_Declare(nlohmann_json
  URL "${_depz_nlohmann_json_archive}"
  URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  SOURCE_SUBDIR do-not-add)
FetchContent_MakeAvailable(nlohmann_json)

add_library(depz_json INTERFACE)
target_include_directories(depz_json SYSTEM INTERFACE "${nlohmann_json_SOURCE_DIR}/include")
