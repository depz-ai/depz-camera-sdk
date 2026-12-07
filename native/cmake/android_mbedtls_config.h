/* SPDX-License-Identifier: Apache-2.0
 *
 * Mbed TLS's user configuration on Android (cmake/AndroidCurl.cmake, MBEDTLS_USER_CONFIG_FILE),
 * appended to its default one: the SDK makes HTTPS requests from several threads at once
 * (engine and model downloads, the calibration web API, the correction uploads), and Mbed TLS
 * 3.6's PSA crypto core (TLS 1.3, the key slots) is thread-safe only with MBEDTLS_THREADING_C.
 * Bionic's pthreads; nothing else to set (mbedtls_threading_set_alt is for _ALT only). The same
 * file is defined for libcurl's compilation, so both see the same structures. */
#define MBEDTLS_THREADING_C
#define MBEDTLS_THREADING_PTHREAD
