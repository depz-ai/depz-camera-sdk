// SPDX-License-Identifier: Apache-2.0
//
// The test library of tests/cross_image: built like an SDK module (hidden visibility,
// cmake/depz_exports.map / .darwin), it throws the SDK's exception types for another
// image to catch and catches by type what another image throws. One C entry point
// hands out C++ function pointers (an extern "C" function that throws is undefined
// behaviour on MSVC's /EHsc).
#pragma once

#include <depz/depz.h>

#if defined(_WIN32)
#if defined(DEPZ_TEST_CROSS_IMAGE_BUILDING)
#define DEPZ_TEST_CROSS_IMAGE_API __declspec(dllexport)
#else
#define DEPZ_TEST_CROSS_IMAGE_API __declspec(dllimport)
#endif
#else
#define DEPZ_TEST_CROSS_IMAGE_API __attribute__((visibility("default")))
#endif

namespace depz::test {

struct CrossImage {
  // Throws depz::detail::DepzError(code, "thrown in the library", details).
  void (*throw_depz_error)(depz_status code, const char *details);
  // Throws depz::engines::EngineError(code, "thrown in the library", {"where": "library"}).
  void (*throw_engine_error)(depz_status code);
  // Throws depz::geometry::Error(code, "thrown in the library").
  void (*throw_geometry_error)(depz_status code);
  // guarded(fn) inside the library: what the C API returns when fn, of another image, throws.
  depz_status (*guarded_call)(void (*fn)());
  // fn inside the library's catch of EngineError / geometry::Error: the code, or -1 when the
  // exception escaped the typed catch (caught as std::exception).
  int (*catch_engine_error)(void (*fn)());
  int (*catch_geometry_error)(void (*fn)());
};

}  // namespace depz::test

extern "C" DEPZ_TEST_CROSS_IMAGE_API const depz::test::CrossImage *depz_test_cross_image(void);
