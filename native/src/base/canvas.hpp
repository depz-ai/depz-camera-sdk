// SPDX-License-Identifier: Apache-2.0
//
// The pipeline's canvas (pipeline.md rule 2): the stages' requests merged, the
// calibration in force prepared for that canvas (geometry::Calibration, closed),
// the geometry the stages get, and the per-frame remap of the eyes onto the
// preallocated canvas buffers. Python: Pipeline._merged_request,
// _rebuild_calibration_geometry, _refresh_plan, and step 5 of the worker loop
// (_canvas_remap, _valid_copy).
//
// Internal: never installed.
#pragma once

#include <depz/depz.h>

#include <memory>
#include <optional>
#include <vector>

#include "base/objects.hpp"
#include "geometry/calibration.hpp"

struct depz_pipeline;
struct depz_frame;

namespace depz::base {

// The pipeline's region (depz_pipeline_config_t.roi) changed while it may run: roi, or
// none (NULL: the whole frame). Between frames; a running pipeline gets its canvas
// built again at once (the rectification maps, not the model) and its stages
// prepared again. A region the canvas refuses (not a region of the frame, or larger in
// pixels than the stages' canvas): its error (invalid_argument), and the region and the
// canvas in force stay. libdepz_depth reaches it through depz_internal_image_ops.
depz_status set_region(depz_pipeline *p, const depz_roi_t *roi);

// What a canvas is built for, besides the stages' geometry: the calibration, the eye size,
// the canvas, the region, the disparity shift, the eye, the view window (clamped).
struct CanvasInputs {
  const geometry::Calibration *source = nullptr;
  int32_t eye_w = 0, eye_h = 0, w = 0, h = 0;
  bool has_region = false;
  depz_roi_t region{};
  int32_t shift = 0;
  geometry::Eye eye = geometry::Eye::left;
  depz::view::Request view;
  bool same(const CanvasInputs &o) const;
};

// A view window's maps built off the worker (controls.cpp, Python: Pipeline._set_view): the
// calibration prepared for `inputs` and its projection. Canvas::build takes them when it
// builds for the same inputs (the expensive part of a window change: the maps).
struct ViewPrebuilt {
  CanvasInputs inputs;
  std::shared_ptr<const geometry::Calibration> source;  // keeps inputs.source alive
  std::shared_ptr<geometry::Calibration> prepared;
  std::optional<geometry::Mat34> P;
};

// pre.prepared and pre.P made from pre.source for pre.inputs (off the worker: a clone is
// prepared; the calibration in force is only read). Throws detail::DepzError (a window the
// calibration refuses).
void prebuild_view(ViewPrebuilt &pre);

// The canvas requests of a pipeline's stages as one.
struct MergedRequest {
  bool any = false;             // a stage asks (else `req` says nothing)
  depz_canvas_request_t req{};
  uint32_t read = 0;            // DEPZ_CANVAS_EYE_*: the eyes the stages read
  bool mono_sdk_stage = false;  // the depth stage runs a mono model on this stereo source
};

class Canvas {
 public:
  // The inputs of the last build (none before one, or without a calibration).
  const std::optional<CanvasInputs> &inputs() const noexcept { return inputs_; }
  // Merges the stages' requests and builds the canvas for `cal` (none: no
  // rectification, the eyes as captured). Fills geometry(). Throws
  // detail::DepzError (a stage's requested_canvas failing: its status) or
  // geometry::Error (a canvas the calibration refuses).
  void build(depz_pipeline *p, std::shared_ptr<const geometry::Calibration> cal);

  // Whether the stages together ask for another canvas than at the last build (a control of one
  // changed it). Under ctlmu, as build. Throws what a requested_canvas failed with, and
  // invalid_argument for requests that do not agree.
  bool request_changed(depz_pipeline *p) const;

  const depz_stage_geometry_t &geometry() const noexcept { return geometry_; }
  const geometry::Calibration *source_calibration() const noexcept { return source_cal_.get(); }
  // The calibration the canvas was built from, and its copy with the canvas placed (none
  // without a calibration): the pipeline's calibration as the reference's after a frame.
  const std::shared_ptr<const geometry::Calibration> &source() const noexcept { return source_cal_; }
  std::shared_ptr<const geometry::Calibration> prepared() const noexcept { return cal_; }
  // The delivered images' intrinsics (Python: Intrinsics): the canvas projection with the
  // principal point moved by the padding; NaN on a view window (a wide-angle calibration); none
  // without a calibration.
  bool has_intrinsics() const noexcept { return has_intrinsics_; }
  const Intrinsics &intrinsics() const noexcept { return intrinsics_; }
  // The focal length of the canvas the stages get, pixels (the reference's
  // _publish_model_geometry): the projection's fx; none on a view window (recalibration
  // works in the lens's own frame) and without a calibration.
  std::optional<double> model_focal() const noexcept;

  // Step 5 of the worker: the eyes the stages read (and both while the
  // rectified stream is on) onto the canvas buffers; the frame's canvas views
  // point at them (or at the eyes as captured without a calibration), and the
  // valid-region copies go into the frame when `rectified`. Throws as build.
  // Returns the time of the remap itself in microseconds (the reference's
  // rectify_p50_us: _canvas_remap only, not the valid-region copies; 0 without a
  // calibration or an eye to remap).
  int64_t rectify(depz_frame &f, bool rectified);
  // After the stages: the frame's canvas views are cleared (rule: valid
  // inside process only). The frame keeps its hold of the canvas buffers
  // (depz_frame::canvas_hold), so a view taken inside process never dangles.
  static void clear_views(depz_frame &f) noexcept;
  // Before a frame's later stages run (its asynchronous stage finished, drain_completed):
  // the views clear_views took away, back (the reference hands every stage of a frame the
  // same StageFrame over the canvas buffers; their pixels may be a later frame's by then).
  static void restore_views(depz_frame &f) noexcept;

 private:
  MergedRequest built_;                     // the stages', at the last build
  depz_eye built_mono_eye_ = DEPZ_EYE_DEFAULT;  // the mono model's eye it was merged with
  std::optional<CanvasInputs> inputs_;
  std::shared_ptr<const geometry::Calibration> source_cal_;  // what the canvas was built from
  std::shared_ptr<geometry::Calibration> cal_;                // its prepared copy
  std::shared_ptr<const timing::PictureRows> rows_;           // its pixels -> the captured rows
  depz_stage_geometry_t geometry_{};
  bool has_intrinsics_ = false;
  Intrinsics intrinsics_{};
  bool eye_l_ = true, eye_r_ = true;  // the eyes the stages read
  bool stereo_ = false;
  bool right_alone_ = false;  // one eye, the right one (depz_source::right_eye_alone)
  // The canvas buffers, shared with the frames rectified into them (canvas_hold): a frame
  // whose view a stage keeps keeps its buffer allocated. Reused frame after frame (rule 3:
  // the same buffer pair); a new pair for every build.
  std::shared_ptr<std::vector<unsigned char>> buf_[2];
  std::vector<unsigned char> crop_;
};

}  // namespace depz::base
