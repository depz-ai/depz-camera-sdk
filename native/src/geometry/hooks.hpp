// SPDX-License-Identifier: Apache-2.0
//
// The closed geometry the open part calls: calibration / rectification (the
// calibration JSON, the canvas; the lens models' maths is open: geometry/lens.hpp).
// One table, filled by the closed part (depz_private_install_geometry); a build
// without it has none, and a calibration is unavailable.
//
// Internal C++ (not the C ABI): the open and the closed part are built together
// into the same library.
#pragma once

#include <memory>
#include <string>
#include <string_view>

#include "geometry/calibration.hpp"

namespace depz::geometry {

struct GeometryHooks {
  // ---- calibration (Python: depz_camera_sdk.calibration)
  // A calibration from the SDK's calibration JSON; throws Error
  // (DEPZ_E_CALIBRATION_MALFORMED) for one it does not read.
  std::unique_ptr<Calibration> (*calibration_from_json)(std::string_view json) = nullptr;
};

// The table; nullptr in a build without the closed part.
const GeometryHooks *geometry_hooks() noexcept;

}  // namespace depz::geometry

// Filled by the closed part (C++ linkage, hidden: inside the module library).
void depz_private_install_geometry(depz::geometry::GeometryHooks &hooks);
