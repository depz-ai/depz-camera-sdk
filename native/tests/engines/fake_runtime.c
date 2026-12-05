/* SPDX-License-Identifier: Apache-2.0 */
/* A stand-in for a vendor runtime (tests/unit_engines.cpp): a shared library
 * named like ONNX Runtime's, with an ELF version definition VERS_<version>
 * (its version script) and one function the fake plugin calls; and a symbol
 * named after the version (FAKE_VERSION_SYMBOL: fake_runtime_version_1_2_3), as
 * TensorRT's tensorrt_version_10_16_1_11. */
#include <stdint.h>

__attribute__((visibility("default"))) const char *fake_runtime_version(void) { return FAKE_RUNTIME_VERSION; }

__attribute__((visibility("default"))) const int FAKE_VERSION_SYMBOL = 1;
