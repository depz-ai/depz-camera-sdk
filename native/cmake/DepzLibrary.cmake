# SPDX-License-Identifier: Apache-2.0
#
# depz_add_module(<name> BUILDING <define> PRIVATE_PART <target> [DEPENDS <lib>...] [INTERNAL <static lib>...]
#                 SOURCES <src>...)
#
# One module library of the SDK: shared, C ABI only (hidden visibility, the
# version script on GNU ld, the exact export list on ld64), the closed part's static library linked into it
# when the build has the closed part.
set(DEPZ_EXPORTS_MAP "${CMAKE_CURRENT_LIST_DIR}/depz_exports.map")
if(ANDROID)  # libc++ compares typeinfos by address: the exception types' are exported there
  set(DEPZ_EXPORTS_MAP "${CMAKE_CURRENT_LIST_DIR}/depz_exports_android.map")
endif()
get_filename_component(DEPZ_MODULE_HEADERS_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

# The functions a module library exports: those its public header declares (include/depz/<h>)
# and, for libdepz, its internal header's depz_internal_image_ops (src/common/image_ops.h; the
# same rule as tests/check_exports.cmake and make_dist.py verify).
function(_depz_module_exports name out_var)
  if(name STREQUAL "depz")
    set(headers "${DEPZ_MODULE_HEADERS_ROOT}/include/depz/depz.h" "${DEPZ_MODULE_HEADERS_ROOT}/src/common/image_ops.h")
  else()
    string(REPLACE "depz_" "" h "${name}")
    set(headers "${DEPZ_MODULE_HEADERS_ROOT}/include/depz/${h}.h")
  endif()
  set(text "")
  foreach(h IN LISTS headers)
    file(READ "${h}" t)
    string(APPEND text "\n${t}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${h}")
    # depz.h includes its parts (#include "base/<part>.h", one per section): their declarations too
    string(REGEX MATCHALL "#include \"base/[a-z0-9_]+\\.h\"" parts "${t}")
    get_filename_component(hdir "${h}" DIRECTORY)
    foreach(inc IN LISTS parts)
      string(REGEX REPLACE "^#include \"(.*)\"$" "\\1" part "${inc}")
      file(READ "${hdir}/${part}" pt)
      string(APPEND text "\n${pt}")
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${hdir}/${part}")
    endforeach()
  endforeach()
  string(REGEX REPLACE "/\\*([^*]|\\*+[^*/])*\\*+/" "" text "${text}")  # comments out
  string(REGEX MATCHALL "DEPZ_[A-Z_]*API [^;{(]*[ *](depz_[a-z0-9_]+)\\(" decls "${text}")
  set(names "")
  foreach(d IN LISTS decls)
    string(REGEX MATCH "(depz_[a-z0-9_]+)\\($" m "${d}")
    string(REGEX REPLACE "\\($" "" n "${m}")
    list(APPEND names "${n}")
  endforeach()
  list(REMOVE_DUPLICATES names)
  list(SORT names)
  if(NOT names)
    message(FATAL_ERROR "${name}: no exported function found in ${headers}")
  endif()
  set(${out_var} "${names}" PARENT_SCOPE)
endfunction()

function(depz_add_module name)
  cmake_parse_arguments(PARSE_ARGV 1 ARG "" "BUILDING;PRIVATE_PART" "DEPENDS;INTERNAL;SOURCES")
  add_library(${name} SHARED ${ARG_SOURCES})
  add_library(depz::${name} ALIAS ${name})
  target_compile_definitions(${name} PRIVATE ${ARG_BUILDING})
  target_link_libraries(${name}
    PUBLIC depz_headers ${ARG_DEPENDS}
    PRIVATE depz_internal depz_warnings ${ARG_INTERNAL})
  if(DEPZ_WITH_PRIVATE)
    target_link_libraries(${name} PRIVATE ${ARG_PRIVATE_PART})
  endif()
  # The SONAME follows DEPZ_API_VERSION: it changes only on an incompatible change.
  # Android: no version in the file name or SONAME - an APK's native library folder holds lib<name>.so
  # files only, and the dynamic linker looks for the DT_NEEDED name there.
  if(IOS)
    depz_ios_framework(${name})
  elseif(NOT ANDROID)
    set_target_properties(${name} PROPERTIES VERSION ${PROJECT_VERSION} SOVERSION 1)
  endif()
  # Installed: each library finds the others beside it (an archive unpacked anywhere);
  # macOS: the install name @rpath/lib<name>.1.dylib.
  if(APPLE AND NOT IOS)
    set_target_properties(${name} PROPERTIES INSTALL_NAME_DIR "@rpath" INSTALL_RPATH "@loader_path")
  elseif(UNIX AND NOT APPLE)
    set_target_properties(${name} PROPERTIES INSTALL_RPATH "$ORIGIN")
  endif()
  if(CMAKE_SYSTEM_NAME MATCHES "^(Linux|Android)$")
    target_link_options(${name} PRIVATE "LINKER:--version-script=${DEPZ_EXPORTS_MAP}" "LINKER:--no-undefined")
    set_property(TARGET ${name} APPEND PROPERTY LINK_DEPENDS "${DEPZ_EXPORTS_MAP}")
  elseif(APPLE)
    # ld64: exactly the library's own C functions. Without a list the static OpenCV's
    # CV_EXPORTS symbols and the Objective-C classes are exported; a "_depz_*" wildcard is not
    # enough either: it matches the depz_* functions a library IMPORTS from libdepz /
    # libdepz_inference too, and ld64 re-exports those (indirect symbols).
    _depz_module_exports(${name} functions)
    list(TRANSFORM functions PREPEND "_")
    list(JOIN functions "\n" lines)
    set(list_file "${CMAKE_CURRENT_BINARY_DIR}/${name}.exported_symbols")
    file(CONFIGURE OUTPUT "${list_file}" CONTENT "${lines}\n" @ONLY)
    target_link_options(${name} PRIVATE "LINKER:-exported_symbols_list,${list_file}")
    set_property(TARGET ${name} APPEND PROPERTY LINK_DEPENDS "${list_file}")
  endif()
endfunction()
