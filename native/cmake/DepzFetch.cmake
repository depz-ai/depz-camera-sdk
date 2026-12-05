# SPDX-License-Identifier: Apache-2.0
#
# depz_fetch_archive(<name> URL <url> SHA256 <hash> OUT <var>): every third-party archive of the
# native SDK and the Python clients is fetched through here before its FetchContent_Declare
# (contracts/sdk/porting.md, "FetchContent pins"). It downloads the archive itself, checked
# against the pinned SHA-256, and retries: a mirror's passing HTTP 500 or a dropped connection
# no longer fails a configure (FetchContent's own download gives up on the first HTTP error).
# <var> is then the downloaded file, which FetchContent_Declare(... URL "${<var>}" URL_HASH
# SHA256=<hash>) unpacks as before, the hash checked again. Nothing else changes: the same
# archive, the same pin, the same source folder.
#
# Left to FetchContent as it is (<var> = <url>): a file:// URL (DEPZ_MNN_ARCHIVE,
# DEPZ_OPENCV_ARCHIVE), FETCHCONTENT_SOURCE_DIR_<NAME> (a local source) and
# FETCHCONTENT_FULLY_DISCONNECTED.
#
#   DEPZ_FETCH_CACHE     where the archives are kept (default <build>/_deps/depz-downloads); an
#                        archive already there with the right hash is not downloaded again
#   DEPZ_FETCH_ATTEMPTS  how many tries (default 4)
#   DEPZ_FETCH_WAITS     the seconds between them (default 5;15;30; the last repeats)
include_guard(GLOBAL)

set(DEPZ_FETCH_CACHE "${CMAKE_BINARY_DIR}/_deps/depz-downloads"
    CACHE PATH "Where depz_fetch_archive keeps the downloaded third-party archives")
set(DEPZ_FETCH_ATTEMPTS 4 CACHE STRING "How many times depz_fetch_archive tries one download")
set(DEPZ_FETCH_WAITS "5;15;30" CACHE STRING "depz_fetch_archive's waits between tries (seconds)")

function(depz_fetch_archive name)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "URL;SHA256;OUT" "")
  if(NOT arg_URL OR NOT arg_SHA256 OR NOT arg_OUT)
    message(FATAL_ERROR "depz_fetch_archive(${name}): URL, SHA256 and OUT are required")
  endif()
  string(TOUPPER "${name}" _upper)
  if(arg_URL MATCHES "^file://" OR FETCHCONTENT_SOURCE_DIR_${_upper} OR FETCHCONTENT_FULLY_DISCONNECTED)
    set(${arg_OUT} "${arg_URL}" PARENT_SCOPE)
    return()
  endif()

  # <hash prefix>-<the URL's file name>: the extension tells FetchContent how to unpack it.
  string(REGEX REPLACE "[?#].*$" "" _path "${arg_URL}")
  get_filename_component(_file "${_path}" NAME)
  string(SUBSTRING "${arg_SHA256}" 0 12 _short)
  set(_dest "${DEPZ_FETCH_CACHE}/${_short}-${_file}")
  if(EXISTS "${_dest}")
    file(SHA256 "${_dest}" _have)
    if(_have STREQUAL arg_SHA256)
      set(${arg_OUT} "${_dest}" PARENT_SCOPE)
      return()
    endif()
    file(REMOVE "${_dest}")
  endif()

  file(MAKE_DIRECTORY "${DEPZ_FETCH_CACHE}")
  set(_waits ${DEPZ_FETCH_WAITS})
  set(_errors "")
  foreach(_try RANGE 1 ${DEPZ_FETCH_ATTEMPTS})
    # A partial file is never left where a later configure would look.
    set(_part "${_dest}.part")
    file(REMOVE "${_part}")
    file(DOWNLOAD "${arg_URL}" "${_part}" STATUS _status TLS_VERIFY ON INACTIVITY_TIMEOUT 120)
    list(GET _status 0 _code)
    if(_code EQUAL 0)
      file(SHA256 "${_part}" _have)
      if(_have STREQUAL arg_SHA256)
        file(RENAME "${_part}" "${_dest}")
        if(_try GREATER 1)
          message(STATUS "${name}: downloaded on try ${_try} of ${DEPZ_FETCH_ATTEMPTS}")
        endif()
        set(${arg_OUT} "${_dest}" PARENT_SCOPE)
        return()
      endif()
      set(_status "0;SHA256 ${_have}, expected ${arg_SHA256}")
    endif()
    file(REMOVE "${_part}")
    list(GET _status 1 _text)
    list(APPEND _errors "  try ${_try}: ${_text}")
    if(_try LESS DEPZ_FETCH_ATTEMPTS)
      math(EXPR _i "${_try} - 1")
      list(LENGTH _waits _n)
      if(_i GREATER_EQUAL _n)
        math(EXPR _i "${_n} - 1")
      endif()
      list(GET _waits ${_i} _wait)
      message(STATUS "${name}: download failed (${_text}); trying again in ${_wait} s")
      if(_wait GREATER 0)
        execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep ${_wait})
      endif()
    endif()
  endforeach()
  list(JOIN _errors "\n" _errors)
  message(FATAL_ERROR "${name}: ${arg_URL} could not be downloaded in ${DEPZ_FETCH_ATTEMPTS} tries:\n${_errors}")
endfunction()
