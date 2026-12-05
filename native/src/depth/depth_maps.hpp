// SPDX-License-Identifier: Apache-2.0
//
// The depth stage's map step (open: the reference's depz_camera_sdk_depth/postprocess.py,
// Postprocessor.process after the inference's postprocess): what the stage makes of a model's
// map of the canvas's valid region, and which maps the frame gets.
//
//   the map made finite and positive or 0 (porting.md N6a);
//   a stereo model: the layout's offset added back, the disparity filters, then - when depth
//   or the cloud is wanted - depth from the canvas, the depth filters;
//   a monocular model: the map is the depth, the depth filters (no disparity);
//   the cloud, when wanted, from the filtered depth, then the cloud filters.
//
// The frame gets each map only when its stream is wanted and it was made. The geometry, the
// offset rule and the filters are the caller's (the stage: libdepz's image ops and its chain;
// the parity harness: the vectors' analytic canvas and depz_filter_*), so that this one
// function is what both run. Parity: contracts/filters/postprocess.json (family postprocess).
//
// Header only: internal C++, not the C ABI.
#pragma once

#include <depz/depth.h>

#include <cmath>
#include <cstdint>
#include <vector>

namespace depz::depth {

struct MapsMade {
  bool disparity = false, depth = false, cloud = false;  // the frame gets it
};

// disparity / depth: the model's map (w x h floats) is in disparity for a stereo model and in
// depth for one that outputs depth; the others are sized here. The callables:
//   run_filters(depz_filter_domain, float *data, w, h)   the chain's filters of one domain
//   add_offset(float *disparity, w, h, int32_t shift) -> depz_status
//   to_depth(const float *disparity, w, h, float *depth) -> depz_status
//   to_cloud(const float *depth, w, h, float *points) -> depz_status
// has_layout false (a source without a calibration): no depth from disparity and no cloud.
template <class RunFilters, class AddOffset, class ToDepth, class ToCloud>
depz_status make_maps(bool outputs_depth, bool has_layout, int32_t right_shift_px, uint32_t wanted, int32_t w,
                      int32_t h, std::vector<float> &disparity, std::vector<float> &depth, std::vector<float> &cloud,
                      MapsMade &made, RunFilters &&run_filters, AddOffset &&add_offset, ToDepth &&to_depth,
                      ToCloud &&to_cloud) {
  made = MapsMade{};
  std::vector<float> &map = outputs_depth ? depth : disparity;
  // A model's map is finite and positive, or 0 = no value: no engine checks its output.
  for (float &v : map)
    if (!(std::isfinite(v) && v > 0.0f)) v = 0.0f;
  const bool want_cloud = (wanted & DEPZ_STREAM_CLOUD) != 0;
  bool have_depth = false;
  depz_status s = DEPZ_OK;
  if (outputs_depth) {
    run_filters(DEPZ_FILTER_DEPTH, depth.data(), w, h);
    have_depth = true;
  } else {
    if (right_shift_px != 0 && (s = add_offset(disparity.data(), w, h, right_shift_px)) != DEPZ_OK) return s;
    run_filters(DEPZ_FILTER_DISPARITY, disparity.data(), w, h);
    if (has_layout && (wanted & (DEPZ_STREAM_DEPTH | DEPZ_STREAM_CLOUD)) != 0) {
      depth.resize(size_t(w) * size_t(h));
      if ((s = to_depth(disparity.data(), w, h, depth.data())) != DEPZ_OK) return s;
      run_filters(DEPZ_FILTER_DEPTH, depth.data(), w, h);
      have_depth = true;
    }
  }
  bool have_cloud = false;
  if (have_depth && want_cloud && has_layout) {
    cloud.resize(size_t(w) * size_t(h) * 3);
    if ((s = to_cloud(depth.data(), w, h, cloud.data())) != DEPZ_OK) return s;
    run_filters(DEPZ_FILTER_POINT_CLOUD, cloud.data(), w, h);
    have_cloud = true;
  }
  made.disparity = !outputs_depth && (wanted & DEPZ_STREAM_DISPARITY) != 0;
  made.depth = have_depth && (wanted & DEPZ_STREAM_DEPTH) != 0;
  made.cloud = have_cloud;
  return DEPZ_OK;
}

}  // namespace depz::depth
