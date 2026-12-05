# SPDX-License-Identifier: Apache-2.0
#
# The libMNN bundled in the SDK package on Linux aarch64 (contracts/models/engines.json:
# the mnn component's row linux-aarch64, "source": "bundled"; contracts/sdk/porting.md,
# "N5b: mnn"): our reproducible release build of tools/native/build_mnn_linux_aarch64.sh,
# not the library the plugin is linked against at build time (same version, same soname),
# copied beside the plugins into depz-engines/mnn-<version>/ (libMNN.so, LICENSE.txt) and
# installed there; the loader preloads it from there by absolute path, then the plugin.
#   - DEPZ_MNN_BUNDLE_DIR: the output folder of a finished run of the script (it holds
#     mnn-<version>/); empty: <deps>/mnn-bundle when it holds one, else the build runs the
#     script (podman; ~14 min under qemu on x86).
# The library's sha256 must be the manifest's (checked at every copy).
include_guard(GLOBAL)

set(DEPZ_MNN_BUNDLE_DIR "" CACHE PATH
    "The output folder of tools/native/build_mnn_linux_aarch64.sh (holding mnn-${DEPZ_MNN_VERSION}/); empty: the build runs it")
set(_depz_mnn_bundle "mnn-${DEPZ_MNN_VERSION}")
set(_depz_mnn_bundle_from "${DEPZ_MNN_BUNDLE_DIR}")
if(NOT _depz_mnn_bundle_from AND EXISTS "${DEPZ_NATIVE_DEPS_DIR}/mnn-bundle/${_depz_mnn_bundle}/libMNN.so")
  set(_depz_mnn_bundle_from "${DEPZ_NATIVE_DEPS_DIR}/mnn-bundle")
endif()
if(_depz_mnn_bundle_from)
  set(_depz_mnn_release "${_depz_mnn_bundle_from}/${_depz_mnn_bundle}")
  if(NOT EXISTS "${_depz_mnn_release}/libMNN.so")
    message(FATAL_ERROR "DEPZ_MNN_BUNDLE_DIR: no ${_depz_mnn_bundle}/libMNN.so in ${_depz_mnn_bundle_from}")
  endif()
else()
  set(_depz_mnn_out "${CMAKE_BINARY_DIR}/_deps/mnn-release")
  set(_depz_mnn_release "${_depz_mnn_out}/${_depz_mnn_bundle}")
  set(_depz_mnn_env)
  if(DEPZ_MNN_ARCHIVE)
    set(_depz_mnn_env "DEPZ_MNN_ARCHIVE=${DEPZ_MNN_ARCHIVE}")
  endif()
  add_custom_command(OUTPUT "${_depz_mnn_release}/libMNN.so" "${_depz_mnn_release}/LICENSE.txt"
    COMMAND ${CMAKE_COMMAND} -E env ${_depz_mnn_env} sh "${DEPZ_CONTRACTS_DIR}/../tools/native/build_mnn_linux_aarch64.sh"
            "${_depz_mnn_out}"
    COMMENT "MNN ${DEPZ_MNN_VERSION}: the release build to bundle (tools/native/build_mnn_linux_aarch64.sh)"
    VERBATIM)
endif()

set(DEPZ_MNN_BUNDLED "${DEPZ_ENGINE_PLUGIN_DIR}/${_depz_mnn_bundle}")
add_custom_command(OUTPUT "${DEPZ_MNN_BUNDLED}/libMNN.so" "${DEPZ_MNN_BUNDLED}/LICENSE.txt"
  COMMAND ${CMAKE_COMMAND} -DSRC=${_depz_mnn_release} -DDST=${DEPZ_MNN_BUNDLED}
          -DMANIFEST=${DEPZ_CONTRACTS_DIR}/models/engines.json -P "${CMAKE_CURRENT_LIST_DIR}/copy_mnn_bundle.cmake"
  DEPENDS "${_depz_mnn_release}/libMNN.so" "${_depz_mnn_release}/LICENSE.txt"
          "${DEPZ_CONTRACTS_DIR}/models/engines.json" "${CMAKE_CURRENT_LIST_DIR}/copy_mnn_bundle.cmake"
  VERBATIM)
add_custom_target(depz_mnn_bundle ALL DEPENDS "${DEPZ_MNN_BUNDLED}/libMNN.so" "${DEPZ_MNN_BUNDLED}/LICENSE.txt")
add_dependencies(depz_engine_mnn depz_mnn_bundle)
include(GNUInstallDirs)
install(PROGRAMS "${DEPZ_MNN_BUNDLED}/libMNN.so" DESTINATION ${CMAKE_INSTALL_LIBDIR}/depz-engines/${_depz_mnn_bundle})
install(FILES "${DEPZ_MNN_BUNDLED}/LICENSE.txt" DESTINATION ${CMAKE_INSTALL_LIBDIR}/depz-engines/${_depz_mnn_bundle})
message(STATUS "MNN ${DEPZ_MNN_VERSION}: bundled from ${_depz_mnn_release}")
