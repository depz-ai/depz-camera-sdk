// SPDX-License-Identifier: Apache-2.0
//
// An exception of the SDK thrown in one image is caught by its type in another: the
// modules (libdepz, libdepz_depth, libdepz_inference), the test programs and the parity
// binary all throw and catch depz::detail::DepzError (and EngineError, geometry::Error)
// across their boundaries. With hidden visibility each image had a typeinfo of its own,
// which libc++ on macOS compares by address: the typed catch missed and a refusal came
// out as `internal` (the macOS full ctest, 2026-12-04). DEPZ_EXCEPTION_VISIBLE
// (src/common/visibility.hpp) and the exports lists (cmake/depz_exports.darwin) keep one.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "cross_image.h"

#include <string>

#include "common/abi.hpp"
#include "engines/errors.hpp"
#include "geometry/calibration.hpp"

namespace {

const depz::test::CrossImage &lib() {
  return *depz_test_cross_image();
}

void throw_here_depz_error() {
  throw depz::detail::DepzError(DEPZ_E_CAMERA_BUSY, "thrown in the program");
}
void throw_here_engine_error() {
  throw depz::engines::EngineError(DEPZ_E_CAMERA_BUSY, "thrown in the program");
}
void throw_here_geometry_error() {
  throw depz::geometry::Error(DEPZ_E_CAMERA_BUSY, "thrown in the program");
}

}  // namespace

TEST_CASE("a DepzError thrown in a library is caught by its type in the program") {
  bool caught = false;
  try {
    lib().throw_depz_error(DEPZ_E_INVALID_ARGUMENT, "{\"a\": 1}");
  } catch (const depz::detail::DepzError &e) {
    caught = true;
    CHECK(e.code() == DEPZ_E_INVALID_ARGUMENT);
    CHECK(std::string(e.what()) == "thrown in the library");
    CHECK(e.details() == "{\"a\": 1}");
  } catch (const std::exception &e) {
    FAIL("caught as std::exception, not as DepzError: " << std::string(e.what()));
  }
  CHECK(caught);
}

TEST_CASE("EngineError and geometry::Error thrown in a library are caught by their types") {
  int engine = 0, geometry = 0;
  try {
    lib().throw_engine_error(DEPZ_E_UNAVAILABLE);
  } catch (const depz::engines::EngineError &e) {
    engine = static_cast<int>(e.code());
    CHECK(e.details().at("where") == "library");
  } catch (const std::exception &) {
    engine = -1;
  }
  try {
    lib().throw_geometry_error(DEPZ_E_INVALID_ARGUMENT);
  } catch (const depz::geometry::Error &e) {
    geometry = static_cast<int>(e.code());
  } catch (const std::exception &) {
    geometry = -1;
  }
  CHECK(engine == DEPZ_E_UNAVAILABLE);
  CHECK(geometry == DEPZ_E_INVALID_ARGUMENT);
}

TEST_CASE("the library's guarded() keeps the code of a DepzError the program throws") {
  // The failing case of the macOS ctest: thrown in libdepz_depth, caught in libdepz.
  CHECK(lib().guarded_call(throw_here_depz_error) == DEPZ_E_CAMERA_BUSY);
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  CHECK(e.code == DEPZ_E_CAMERA_BUSY);
  CHECK(std::string(e.message) == "thrown in the program");
  CHECK(lib().catch_engine_error(throw_here_engine_error) == DEPZ_E_CAMERA_BUSY);
  CHECK(lib().catch_geometry_error(throw_here_geometry_error) == DEPZ_E_CAMERA_BUSY);
}
