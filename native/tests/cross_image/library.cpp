// SPDX-License-Identifier: Apache-2.0
#include "cross_image.h"

#include <exception>

#include "common/abi.hpp"
#include "engines/errors.hpp"
#include "geometry/calibration.hpp"

namespace {

void throw_depz_error(depz_status code, const char *details) {
  throw depz::detail::DepzError(code, "thrown in the library", details);
}

void throw_engine_error(depz_status code) {
  throw depz::engines::EngineError(code, "thrown in the library", {{"where", "library"}});
}

void throw_geometry_error(depz_status code) {
  throw depz::geometry::Error(code, "thrown in the library");
}

depz_status guarded_call(void (*fn)()) {
  return depz::detail::guarded([&]() -> depz_status {
    fn();
    return DEPZ_OK;
  });
}

template <class E>
int catch_typed(void (*fn)()) {
  try {
    fn();
    return 0;
  } catch (const E &e) {
    return static_cast<int>(e.code());
  } catch (const std::exception &) {
    return -1;
  }
}

const depz::test::CrossImage kTable{throw_depz_error,
                                    throw_engine_error,
                                    throw_geometry_error,
                                    guarded_call,
                                    catch_typed<depz::engines::EngineError>,
                                    catch_typed<depz::geometry::Error>};

}  // namespace

extern "C" const depz::test::CrossImage *depz_test_cross_image(void) {
  return &kTable;
}
