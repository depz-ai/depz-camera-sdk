/* SPDX-License-Identifier: Apache-2.0 */
/* A stand-in for Rockchip's librknnrt (tests/unit_engines.cpp): no ELF version
 * definition; it names its version in its bytes, as librknnrt does
 * ("librknnrt version: 2.5.0 (...)"), and has the one function the fake plugin calls. */
__attribute__((visibility("default"))) const char fake_rknnrt_banner[] =
    "librknnrt version: " FAKE_RUNTIME_VERSION " (fake@2026-12-03)";

__attribute__((visibility("default"))) const char *fake_runtime_version(void) { return FAKE_RUNTIME_VERSION; }
