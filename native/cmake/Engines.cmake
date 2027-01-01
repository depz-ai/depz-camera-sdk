# SPDX-License-Identifier: Apache-2.0
#
# The engines of libdepz_inference (contracts/sdk/porting.md, "Engines"):
#   - depz_engines_core: the loader of the engine plugins and their runtimes, the
#     fetcher (`depz engines ...`), the one HTTP stack (src/net: file:// of ours,
#     https through the system's libcurl loaded at run time - nothing linked), the
#     model files' download and the open model rule (src/models: the closed model
#     base of native-private decides which files) -
#     static, position independent, hidden; linked into libdepz_inference and
#     into the unit tests (tests/unit_engines.cpp).
#   - miniz 3.0.2 (MIT), pinned by its SHA-256: inflates the wheels (zip); one check fixed
#     (cmake/miniz_zip64_offset.cmake: zip64 local header offsets).
#   - depz_add_engine_plugin(<kind> SOURCES ...): an engine plugin, a MODULE
#     libdepz_engine_<kind> in <build>/depz-engines/ (<libdir>/depz-engines/ when
#     installed), exporting only depz_engine_plugin_* (cmake/depz_engine_plugin.map).
include_guard(GLOBAL)
include(FetchContent)

include(${CMAKE_CURRENT_LIST_DIR}/DepzFetch.cmake)
depz_fetch_archive(miniz OUT _depz_miniz_archive  # retried; cmake/DepzFetch.cmake
  URL https://github.com/richgel999/miniz/releases/download/3.0.2/miniz-3.0.2.zip
  SHA256 ada38db0b703a56d3dd6d57bf84a9c5d664921d870d8fea4db153979fb5332c5)
FetchContent_Declare(miniz
  URL "${_depz_miniz_archive}"
  URL_HASH SHA256=ada38db0b703a56d3dd6d57bf84a9c5d664921d870d8fea4db153979fb5332c5
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  PATCH_COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_LIST_DIR}/miniz_zip64_offset.cmake
  SOURCE_SUBDIR do-not-add)
FetchContent_MakeAvailable(miniz)

# miniz: zip reading and inflate only (no zip writing of ours, no stdio-less build).
add_library(depz_miniz OBJECT "${miniz_SOURCE_DIR}/miniz.c")
target_include_directories(depz_miniz SYSTEM PUBLIC "${miniz_SOURCE_DIR}")
target_compile_definitions(depz_miniz PUBLIC MINIZ_NO_ZLIB_COMPATIBLE_NAMES MINIZ_NO_ARCHIVE_WRITING_APIS
                                             MINIZ_NO_TIME)
set_target_properties(depz_miniz PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)

# The one HTTP stack (src/net/http: the system's libcurl at run time, WinHTTP on Windows): the
# engine and model downloads (depz_engines_core, libdepz_inference) and the calibration web API's
# requests (the closed part's web client, libdepz).
add_library(depz_net STATIC src/net/http.cpp)
target_link_libraries(depz_net PUBLIC depz_internal depz_headers depz_json ${CMAKE_DL_LIBS} PRIVATE depz_warnings)
if(WIN32)
  target_link_libraries(depz_net PUBLIC winhttp)
elseif(IOS)
  # the system's URLSession: no libcurl there
  target_sources(depz_net PRIVATE src/net/ios_http.mm)
  set_source_files_properties(src/net/ios_http.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(depz_net PUBLIC "-framework Foundation")
elseif(APPLE)
  # the system's proxy settings, which its libcurl does not read
  target_sources(depz_net PRIVATE src/net/macos_proxy.cpp)
  target_link_libraries(depz_net PUBLIC "-framework CFNetwork" "-framework CoreFoundation")
endif()
set_target_properties(depz_net PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden
                                          VISIBILITY_INLINES_HIDDEN ON)

add_library(depz_engines_core STATIC
  src/engines/archive.cpp
  src/engines/elf_version.cpp
  src/engines/fetcher.cpp
  src/engines/file_lock.cpp
  src/engines/gpu_generations.cpp
  src/engines/loader.cpp
  src/engines/manifest.cpp
  src/engines/sha256.cpp
  src/common/start_times.cpp
  src/models/model_file.cpp
  src/models/policy.cpp
  $<TARGET_OBJECTS:depz_miniz>)
target_link_libraries(depz_engines_core PUBLIC depz_internal depz_headers depz_json depz_net ${CMAKE_DL_LIBS}
                      PRIVATE depz_warnings)
if(WIN32)
  # GetFileVersionInfoW: the NVIDIA driver's version from nvcuda.dll's file (describe loads nothing)
  target_link_libraries(depz_engines_core PUBLIC version)
endif()
target_include_directories(depz_engines_core PRIVATE "${miniz_SOURCE_DIR}")
target_compile_definitions(depz_engines_core PRIVATE MINIZ_NO_ZLIB_COMPATIBLE_NAMES MINIZ_NO_ARCHIVE_WRITING_APIS
                                                     MINIZ_NO_TIME)
set_target_properties(depz_engines_core PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden
                                                   VISIBILITY_INLINES_HIDDEN ON)

# The pinned engine wheels of the tests (the cpu pack's onnxruntime 1.26.0, ~18 MB, by its
# sha256-pinned name): read over file://, never downloaded by a test; absent: those tests skip.
if(DEFINED ENV{HOME})
  set(_depz_wheels_default "$ENV{HOME}/.cache/depz-native-deps/wheels")
else()
  set(_depz_wheels_default "${CMAKE_BINARY_DIR}/_deps/wheels")
endif()
set(DEPZ_ENGINE_WHEEL_DIR "${_depz_wheels_default}" CACHE PATH
    "Where the tests find the pinned engine wheels (the cpu pack's onnxruntime 1.26.0); absent: skipped")

include(${CMAKE_CURRENT_LIST_DIR}/IosFramework.cmake)
set(DEPZ_ENGINE_PLUGIN_DIR "${CMAKE_BINARY_DIR}/depz-engines")
# The plugin file names the loader looks for (src/engines/loader.hpp, plugin_file_name):
# libdepz_engine_<kind>.so / .dylib, depz_engine_<kind>.dll. Set explicitly: CMake's own
# MODULE suffix on macOS is ".so". The real and the stand-in plugins all use these.
if(WIN32)
  set(DEPZ_ENGINE_PLUGIN_PREFIX "")
  set(DEPZ_ENGINE_PLUGIN_SUFFIX ".dll")
elseif(APPLE)
  set(DEPZ_ENGINE_PLUGIN_PREFIX "lib")
  set(DEPZ_ENGINE_PLUGIN_SUFFIX ".dylib")
else()
  set(DEPZ_ENGINE_PLUGIN_PREFIX "lib")
  set(DEPZ_ENGINE_PLUGIN_SUFFIX ".so")
endif()
set(DEPZ_ENGINE_PLUGIN_MAP "${CMAKE_CURRENT_LIST_DIR}/depz_engine_plugin.map")
if(ANDROID)  # as DEPZ_EXPORTS_MAP (DepzLibrary.cmake)
  set(DEPZ_ENGINE_PLUGIN_MAP "${CMAKE_CURRENT_LIST_DIR}/depz_engine_plugin_android.map")
endif()

# depz_add_engine_plugin(<kind> SOURCES <src>... [LINK <target>...])
function(depz_add_engine_plugin kind)
  cmake_parse_arguments(PARSE_ARGV 1 ARG "" "OUTPUT_DIR" "SOURCES;LINK")
  set(target depz_engine_${kind})
  if(IOS)  # a framework of the app, loaded by its path as the others
    add_library(${target} SHARED ${ARG_SOURCES})
  else()
    add_library(${target} MODULE ${ARG_SOURCES})
  endif()
  if(NOT ARG_OUTPUT_DIR)
    set(ARG_OUTPUT_DIR "${DEPZ_ENGINE_PLUGIN_DIR}")
  endif()
  set_target_properties(${target} PROPERTIES
    OUTPUT_NAME depz_engine_${kind}
    LIBRARY_OUTPUT_DIRECTORY "${ARG_OUTPUT_DIR}"
    CXX_VISIBILITY_PRESET hidden
    C_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON)
  # The loader's names (DEPZ_ENGINE_PLUGIN_PREFIX / _SUFFIX above)
  set_target_properties(${target} PROPERTIES
    PREFIX "${DEPZ_ENGINE_PLUGIN_PREFIX}" SUFFIX "${DEPZ_ENGINE_PLUGIN_SUFFIX}")
  # Installed in <libdir>/depz-engines/: the SDK's libraries are one folder up.
  if(IOS)
    depz_ios_framework(${target})
  elseif(APPLE)
    set_target_properties(${target} PROPERTIES INSTALL_RPATH "@loader_path/..")
  elseif(UNIX)
    set_target_properties(${target} PROPERTIES INSTALL_RPATH "$ORIGIN/..")
  endif()
  target_compile_definitions(${target} PRIVATE DEPZ_BUILDING_ENGINE_PLUGIN)
  target_link_libraries(${target} PRIVATE depz depz_internal depz_warnings ${CMAKE_DL_LIBS} ${ARG_LINK})
  if(CMAKE_SYSTEM_NAME MATCHES "^(Linux|Android)$")
    target_link_options(${target} PRIVATE "LINKER:--version-script=${DEPZ_ENGINE_PLUGIN_MAP}" "LINKER:--no-undefined")
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${DEPZ_ENGINE_PLUGIN_MAP}")
  elseif(APPLE)
    # ld64: the plugin interface only, as the version script (a plugin imports no
    # depz_engine_plugin_* function, so the pattern cannot re-export an import).
    target_link_options(${target} PRIVATE "LINKER:-exported_symbol,_depz_engine_plugin_*")
  endif()
endfunction()
