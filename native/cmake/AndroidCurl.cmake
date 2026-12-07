# SPDX-License-Identifier: Apache-2.0
#
# Android only: libcurl and mbedTLS built with the NDK and linked into depz_net (src/net/http.cpp,
# DEPZ_BUNDLED_CURL), because an Android device has no libcurl and the NDK no TLS library
# (docs/architecture/android-http.md). Both archives are pinned by SHA-256 (contracts/sdk/porting.md,
# "FetchContent pins"). Static, position-independent, hidden: the libraries' export maps still
# export depz_* only. HTTP and HTTPS only; no HTTP/2, cookies, compression, IDN or other protocol.
# Certificates: the platform's store, set by http.cpp per transfer (no CA file is compiled in).
include_guard(GLOBAL)
include(FetchContent)
include(cmake/DepzFetch.cmake)

set(DEPZ_MBEDTLS_USER_CONFIG "${CMAKE_CURRENT_LIST_DIR}/android_mbedtls_config.h")

function(depz_android_curl)
  # Every target the two projects make: static, PIC, hidden, out of `all` and of the install.
  set(BUILD_SHARED_LIBS OFF)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
  set(CMAKE_C_VISIBILITY_PRESET hidden)
  set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
  set(CMAKE_SKIP_INSTALL_RULES ON)
  set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)  # the option() calls below take these values

  # mbedTLS 3.6 LTS: the library only
  set(ENABLE_PROGRAMS OFF)
  set(ENABLE_TESTING OFF)
  set(USE_SHARED_MBEDTLS_LIBRARY OFF)
  set(USE_STATIC_MBEDTLS_LIBRARY ON)
  set(MBEDTLS_FATAL_WARNINGS OFF)
  set(DISABLE_PACKAGE_CONFIG_AND_INSTALL ON)
  # threads (android_mbedtls_config.h); a cache variable of Mbed TLS's, so set as one
  set(MBEDTLS_USER_CONFIG_FILE "${DEPZ_MBEDTLS_USER_CONFIG}" CACHE FILEPATH "Mbed TLS user config (the SDK's)" FORCE)
  depz_fetch_archive(depz_mbedtls OUT _depz_mbedtls_archive
    URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2
    SHA256 bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b)
  FetchContent_Declare(depz_mbedtls
    URL "${_depz_mbedtls_archive}"
    URL_HASH SHA256=bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b
    DOWNLOAD_EXTRACT_TIMESTAMP ON
    EXCLUDE_FROM_ALL)
  FetchContent_MakeAvailable(depz_mbedtls)

  # libcurl 8: HTTP and HTTPS on mbedTLS, nothing else
  set(BUILD_CURL_EXE OFF)
  set(BUILD_LIBCURL_DOCS OFF)
  set(BUILD_MISC_DOCS OFF)
  set(ENABLE_CURL_MANUAL OFF)
  set(BUILD_TESTING OFF)
  set(BUILD_EXAMPLES OFF)
  set(CURL_DISABLE_INSTALL ON)
  set(BUILD_STATIC_LIBS ON)
  set(HTTP_ONLY ON)
  set(CURL_DISABLE_COOKIES ON)
  set(CURL_DISABLE_ALTSVC ON)
  set(CURL_DISABLE_HSTS ON)
  set(CURL_DISABLE_NETRC ON)
  set(CURL_DISABLE_WEBSOCKETS ON)
  set(CURL_USE_MBEDTLS ON)
  set(CURL_USE_OPENSSL OFF)
  set(CURL_USE_LIBPSL OFF)
  set(CURL_USE_LIBSSH2 OFF)
  set(CURL_USE_LIBSSH OFF)
  set(CURL_USE_GSSAPI OFF)
  set(CURL_ZLIB OFF)
  set(CURL_BROTLI OFF)
  set(CURL_ZSTD OFF)
  set(USE_NGHTTP2 OFF)
  set(USE_LIBIDN2 OFF)
  set(USE_LIBRTMP OFF)
  set(ENABLE_ARES OFF)
  set(ENABLE_THREADED_RESOLVER ON)
  set(CURL_CA_BUNDLE "none")
  set(CURL_CA_PATH "none")
  set(CURL_CA_FALLBACK OFF)
  # curl's FindMbedTLS: the targets just made, the source tree's headers
  set(MBEDTLS_INCLUDE_DIR "${depz_mbedtls_SOURCE_DIR}/include")
  set(MBEDTLS_LIBRARY mbedtls)
  set(MBEDX509_LIBRARY mbedx509)
  set(MBEDCRYPTO_LIBRARY mbedcrypto)
  depz_fetch_archive(depz_curl OUT _depz_curl_archive
    URL https://curl.se/download/curl-8.23.0.tar.gz
    SHA256 e3de77cfa6367083c776a26647fc9f633b538c06c3baa73d931a252ac8f72b49)
  FetchContent_Declare(depz_curl
    URL "${_depz_curl_archive}"
    URL_HASH SHA256=e3de77cfa6367083c776a26647fc9f633b538c06c3baa73d931a252ac8f72b49
    DOWNLOAD_EXTRACT_TIMESTAMP ON
    EXCLUDE_FROM_ALL)
  FetchContent_MakeAvailable(depz_curl)
endfunction()

depz_android_curl()

# http.cpp's libcurl client fills its table from these instead of dlsym (DEPZ_BUNDLED_CURL)
target_link_libraries(depz_net PRIVATE libcurl_static mbedtls mbedx509 mbedcrypto)
# libcurl's sources include Mbed TLS's headers: the same configuration as the library's (the
# targets above carry it as a PUBLIC definition too; said here so that it never depends on that)
target_compile_definitions(libcurl_static PRIVATE MBEDTLS_USER_CONFIG_FILE="${DEPZ_MBEDTLS_USER_CONFIG}")
target_compile_definitions(depz_net PRIVATE DEPZ_BUNDLED_CURL=1)
