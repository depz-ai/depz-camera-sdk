# SPDX-License-Identifier: Apache-2.0
# cmake -DSRC=<mnn-x.y.z> -DDST=<depz-engines/mnn-x.y.z> -DMANIFEST=<engines.json> -P copy_mnn_bundle.cmake
# Copies the bundled MNN (libMNN.so, LICENSE.txt) after checking that libMNN.so is the
# file the manifest pins (the mnn component's linux-aarch64 row).
file(READ "${MANIFEST}" _m)
string(JSON _want GET "${_m}" components mnn platforms linux-aarch64 sha256)
string(JSON _size GET "${_m}" components mnn platforms linux-aarch64 size)
file(SHA256 "${SRC}/libMNN.so" _have)
file(SIZE "${SRC}/libMNN.so" _have_size)
if(NOT _have STREQUAL _want OR NOT _have_size EQUAL _size)
  message(FATAL_ERROR "${SRC}/libMNN.so is not the manifest's (sha256 ${_have}, ${_have_size} bytes; "
                      "pinned ${_want}, ${_size} bytes): rebuild it with tools/native/build_mnn_linux_aarch64.sh")
endif()
file(MAKE_DIRECTORY "${DST}")
file(COPY "${SRC}/libMNN.so" "${SRC}/LICENSE.txt" DESTINATION "${DST}")
