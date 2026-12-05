// SPDX-License-Identifier: Apache-2.0
//
// The reference's InferenceRoi rule (InferenceRoi.__post_init__), in its order and with its
// exact messages: x, y, w, h finite ("InferenceRoi.<field> must be a number", the first in that
// order); w and h positive; inside the frame with a 1e-6 slack, the values as Python's repr in
// the message; a density (frame_width) of at least 32 px. The one copy of the rule for every
// place a region comes into the native SDK: depz_pipeline_create's config (libdepz), the
// depth's depz_pipeline_set_roi (closed: depth/hooks.cpp) and a calibration's canvas
// (closed: CalibrationImpl::prepare_canvas). Vectors: contracts/sdk/pipeline_config_vectors.json
// "roi". Header only: each library compiles its own copy (no symbol across libraries).
//
// Internal: never installed.
#pragma once

#include <cmath>
#include <cstdint>
#include <optional>
#include <string>

#include "common/py_repr.hpp"

namespace depz::roi {

// The reference's message for a region it refuses (DEPZ_E_INVALID_ARGUMENT, details {}), or
// nullopt for one it takes.
inline std::optional<std::string> refusal(double x, double y, double w, double h, int64_t frame_width) {
  const std::pair<const char *, double> fields[] = {{"x", x}, {"y", y}, {"w", w}, {"h", h}};
  for (const auto &[name, v] : fields)
    if (!std::isfinite(v)) return std::string("InferenceRoi.") + name + " must be a number";
  if (w <= 0 || h <= 0) return std::string("InferenceRoi: w and h must be positive");
  if (x < 0 || y < 0 || x + w > 1 + 1e-6 || y + h > 1 + 1e-6)
    return "InferenceRoi must lie inside the frame: 0 \xe2\x89\xa4 x, y and x + w \xe2\x89\xa4 1, y + h \xe2\x89\xa4 1 (got " +
           depz::py::float_repr(x) + ", " + depz::py::float_repr(y) + ", " + depz::py::float_repr(w) + ", " +
           depz::py::float_repr(h) + ")";
  if (frame_width < 32) return std::string("InferenceRoi.frame_width must be at least 32");
  return std::nullopt;
}

}  // namespace depz::roi
