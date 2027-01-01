// SPDX-License-Identifier: Apache-2.0
//
// The pipeline's canvas (canvas.hpp). Python: Pipeline._merged_request,
// _rebuild_calibration_geometry, _refresh_plan, the worker's step 5.
#include "base/canvas.hpp"

#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>

#include <opencv2/imgproc.hpp>

#include "base/objects.hpp"
#include "common/abi.hpp"
#include "recording/replay.hpp"
#include "sources/remap_bgr.hpp"
#include "timing/point_time.hpp"

namespace depz::base {

namespace {

using detail::DepzError;

constexpr uint32_t kBothEyes = DEPZ_CANVAS_EYE_LEFT | DEPZ_CANVAS_EYE_RIGHT;

[[noreturn]] void throw_thread_error(depz_status s) {
  const StoredError e = StoredError::of_thread(s);
  throw DepzError(e.code, e.message, e.details);
}

bool same_region(const depz_canvas_request_t &a, const depz_canvas_request_t &b) {
  if (a.has_region != b.has_region) return false;
  if (!a.has_region) return true;
  return a.region_x == b.region_x && a.region_y == b.region_y && a.region_w == b.region_w &&
         a.region_h == b.region_h && a.region_frame_width == b.region_frame_width;
}

std::string describe(const depz_canvas_request_t &r) {
  std::string s = std::to_string(r.width) + " x " + std::to_string(r.height) + ", eyes " + std::to_string(r.eyes) +
                  ", shift " + std::to_string(r.right_shift_px);
  if (r.has_region) s += ", a region";
  return s;
}

bool same_request(const depz_canvas_request_t &a, const depz_canvas_request_t &b) {
  return a.width == b.width && a.height == b.height && a.eyes == b.eyes && a.right_shift_px == b.right_shift_px &&
         same_region(a, b);
}

// A stage's request as CanvasRequest.__post_init__ checks it.
void check_request(const depz_stage &st, const depz_canvas_request_t &r) {
  const std::string who = "{\"stage\": " + detail::json_string(st.name) + "}";
  if (r.width < 1 || r.height < 1)
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "a canvas request's width and height must be at least 1", who);
  if (r.eyes == 0 || (r.eyes & ~kBothEyes) != 0)
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "a canvas request's eyes must be one or both DEPZ_CANVAS_EYE_*", who);
  if (r.right_shift_px < 0)
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "a canvas request's right_shift_px must be at least 0", who);
  if (r.right_shift_px != 0 && r.eyes != kBothEyes)
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "a canvas request's right_shift_px needs both eyes", who);
}

// _merged_request: size, region and shift must agree; the eyes are the union. An SDK stage asking
// for one eye of a stereo source (the depth stage's mono model) gets `mono_eye` (the C API keeps
// it in the configuration; the reference's DepthStage.requested_canvas asks for its mono_eye).
// right_alone: the source's one eye is the right one: a stage that asks for an eye gets that.
// Throws what a stage's requested_canvas failed with.
MergedRequest merged_request(depz_pipeline *p, bool stereo, bool right_alone, depz_eye mono_eye) {
  MergedRequest m;
  const depz_stage *owner = nullptr;
  for (auto &ref : p->stages) {
    const depz_stage &st = *ref.get();
    depz_canvas_request_t r{};
    r.struct_size = sizeof r;
    int32_t wanted = 0;
    if (st.vt.requested_canvas != nullptr) {
      const depz_status s = detail::call_extension(
          "stage.requested_canvas", [&] { return st.vt.requested_canvas(st.vt.user, &r, &wanted); });
      if (s != DEPZ_OK) throw_thread_error(s);
    }
    if (wanted == 0) {  // _refresh_plan: a stage without a request reads both eyes
      m.read |= kBothEyes;
      continue;
    }
    check_request(st, r);
    if (st.scopes != nullptr && stereo && r.eyes == DEPZ_CANVAS_EYE_LEFT) {
      m.mono_sdk_stage = true;
      if (mono_eye == DEPZ_EYE_RIGHT) r.eyes = DEPZ_CANVAS_EYE_RIGHT;
    }
    if (right_alone) {
      r.eyes = DEPZ_CANVAS_EYE_RIGHT;
      r.right_shift_px = 0;
    }
    m.read |= r.eyes;
    if (owner == nullptr) {
      m.any = true;
      m.req = r;
      owner = &st;
      continue;
    }
    if (r.width != m.req.width || r.height != m.req.height || r.right_shift_px != m.req.right_shift_px ||
        !same_region(r, m.req))
      throw DepzError(DEPZ_E_INVALID_ARGUMENT,
                      "stages '" + owner->name + "' and '" + st.name + "' ask for different canvases (" +
                          describe(m.req) + " / " + describe(r) + "); one pipeline rectifies onto one",
                      "{\"stages\": [" + detail::json_string(owner->name) + ", " + detail::json_string(st.name) +
                          "]}");
    m.req.eyes |= r.eyes;
  }
  return m;
}

geometry::InferenceRoi roi_of(const depz_roi_t &r) {
  geometry::InferenceRoi g;
  g.x = r.x;
  g.y = r.y;
  g.w = r.w;
  g.h = r.h;
  g.frame_width = r.frame_width;
  return g;
}

// An eye of a grabbed frame to rectify: a part of its picture, no copy (the whole picture of a
// one-eye source, whose eye the caller names).
std::optional<sources::PictureView> eye_part(const depz_frame &f, int eye, bool stereo) {
  if (!f.pictures) return std::nullopt;
  return stereo ? f.pictures->eye_part(eye, f.payload) : f.pictures->whole(f.payload);
}

}  // namespace

std::optional<double> Canvas::model_focal() const noexcept {
  if (!cal_) return std::nullopt;
  // A view window: recalibration works on its own full-angle frame, in the lens's own
  // pixels; the window does not reach it (the reference publishes nothing).
  if (cal_->view_geometry()) return std::nullopt;
  if (std::isfinite(geometry_.fx)) return geometry_.fx;
  return std::nullopt;
}

void prebuild_view(ViewPrebuilt &pre) {
  const CanvasInputs &in = pre.inputs;
  try {
    geometry::InferenceRoi roi;
    if (in.has_region) roi = roi_of(in.region);
    pre.prepared = std::shared_ptr<geometry::Calibration>(pre.source->clone());
    pre.P = pre.prepared->prepare_canvas(std::array<int32_t, 2>{in.eye_w, in.eye_h}, in.w, in.h,
                                         in.has_region ? &roi : nullptr, in.shift, in.eye, &in.view);
  } catch (const geometry::Error &e) {
    throw DepzError(e.code(), e.what());
  }
}

bool CanvasInputs::same(const CanvasInputs &o) const {
  return source == o.source && eye_w == o.eye_w && eye_h == o.eye_h && w == o.w && h == o.h &&
         has_region == o.has_region &&
         (!has_region || (region.x == o.region.x && region.y == o.region.y && region.w == o.region.w &&
                          region.h == o.region.h && region.frame_width == o.region.frame_width)) &&
         shift == o.shift && eye == o.eye && view == o.view;
}

bool Canvas::request_changed(depz_pipeline *p) const {
  const MergedRequest now = merged_request(p, stereo_, right_alone_, built_mono_eye_);
  return now.any != built_.any || now.read != built_.read || (now.any && !same_request(now.req, built_.req));
}

void Canvas::build(depz_pipeline *p, std::shared_ptr<const geometry::Calibration> cal) {
  p->canvas_builds++;
  const depz_source_info_t &si = p->source->info;
  stereo_ = si.is_stereo != 0;
  right_alone_ = !stereo_ && p->source->right_eye_alone();
  const int32_t eye_w = stereo_ ? si.width / 2 : si.width;
  const int32_t eye_h = si.height;

  // a replay's recorded eye, unless the caller chose one (DepthStage._adopt_recorded)
  const depz_eye mono_eye = !p->mono_eye_pinned && p->followed_mono_eye >= 0
                                ? static_cast<depz_eye>(p->followed_mono_eye)
                                : p->config.mono_eye;
  const MergedRequest asks = merged_request(p, stereo_, right_alone_, mono_eye);
  built_ = asks;
  built_mono_eye_ = mono_eye;
  const bool merged = asks.any, mono_sdk_stage = asks.mono_sdk_stage;
  const depz_canvas_request_t &req = asks.req;
  const uint32_t read = asks.read;
  if (mono_sdk_stage) p->config.mono_eye = mono_eye;
  // what a recording's pipeline track keeps (DepthStage._recorded_settings: mono_eye
  // when a mono model runs on a stereo camera)
  p->recorded_mono_eye = mono_sdk_stage ? (p->config.mono_eye == DEPZ_EYE_RIGHT ? DEPZ_EYE_RIGHT : DEPZ_EYE_LEFT) : -1;
  eye_l_ = !right_alone_ && (read & DEPZ_CANVAS_EYE_LEFT) != 0;
  eye_r_ = (stereo_ || right_alone_) && (read & DEPZ_CANVAS_EYE_RIGHT) != 0;

  int32_t w = 0, h = 0, shift = 0;
  const depz_roi_t *region = nullptr;
  depz_roi_t asked{};  // the merged request's own region (its flattened region_* fields)
  geometry::Eye eye = right_alone_ ? geometry::Eye::right : geometry::Eye::left;
  if (merged) {
    w = req.width;
    h = req.height;
    // The C API keeps the region and the disparity offset in the pipeline's
    // configuration (the reference: the depth stage's): they apply to the
    // canvas a stage asks for, unless its request names its own.
    if (req.has_region) {
      asked.struct_size = sizeof asked;
      asked.x = req.region_x;
      asked.y = req.region_y;
      asked.w = req.region_w;
      asked.h = req.region_h;
      asked.frame_width = req.region_frame_width;
      region = &asked;
    }
    else if (p->has_roi) region = &p->roi;
    shift = req.right_shift_px;
    if (shift == 0 && req.eyes == kBothEyes) shift = p->config.disparity_offset_px;
    if (!stereo_) shift = 0;
    if (req.eyes == DEPZ_CANVAS_EYE_RIGHT) eye = geometry::Eye::right;
  } else if (p->config.canvas_width > 0 && p->config.canvas_height > 0) {
    w = p->config.canvas_width;
    h = p->config.canvas_height;
  } else {
    w = eye_w;
    h = eye_h;
  }

  // the recalibration track's px_basis (Python: _canvas_size, (w, h) of this canvas)
  p->recorded_canvas_size = (static_cast<int64_t>(w) << 32) | static_cast<int64_t>(static_cast<uint32_t>(h));

  depz_stage_geometry_t g{};
  g.struct_size = sizeof g;
  g.fx = g.fy = g.cx = g.cy = std::numeric_limits<double>::quiet_NaN();
  g.baseline_m = std::numeric_limits<double>::quiet_NaN();
  g.px_per_rad_x = g.px_per_rad_y = std::numeric_limits<double>::quiet_NaN();
  const depz::sources::EyeLayout eyes = p->source->eye_layout();
  g.eye_rotations_deg[0] = eyes.rotations[0];
  g.eye_rotations_deg[1] = eyes.rotations[1];
  g.eyes_swapped = eyes.swapped ? 1 : 0;
  g.is_stereo = stereo_ ? 1 : 0;
  g.eye = eye == geometry::Eye::right ? DEPZ_EYE_RIGHT : DEPZ_EYE_LEFT;
  source_cal_ = cal;
  cal_.reset();
  inputs_.reset();
  has_intrinsics_ = false;
  if (!cal) {
    // A program's own source (or an open-only build): no calibration, the eyes as captured.
    g.canvas_width = eye_w;
    g.canvas_height = eye_h;
    g.is_rectified = 0;
    g.has_layout = 0;
    geometry_ = g;
    rows_ = std::make_shared<const timing::PictureRows>(eye_w, eye_h, stereo_, right_alone_, eyes, p->source->captured_rows(),
                                                        nullptr);
    return;
  }
  std::shared_ptr<geometry::Calibration> own;
  std::optional<geometry::Mat34> P;
  try {
    geometry::InferenceRoi roi;
    if (region != nullptr) roi = roi_of(*region);
    // a wide-angle calibration: the view scope's window; a region is a part of it (under ctlmu)
    depz::view::Request view = p->view;
    if (cal->supports_view()) view.check_and_clamp();
    CanvasInputs in;
    in.source = cal.get();
    in.eye_w = eye_w;
    in.eye_h = eye_h;
    in.w = w;
    in.h = h;
    in.has_region = region != nullptr;
    if (region != nullptr) in.region = *region;
    in.shift = shift;
    in.eye = eye;
    in.view = view;
    const std::shared_ptr<const ViewPrebuilt> pre = p->view_prebuilt;
    if (pre && pre->prepared && pre->inputs.same(in)) {
      own = pre->prepared;  // a view set built these maps off the worker (Python: _canvas_state)
      P = pre->P;
      p->view_prebuilt.reset();
    } else {
      own = std::shared_ptr<geometry::Calibration>(cal->clone());
      P = own->prepare_canvas(std::array<int32_t, 2>{eye_w, eye_h}, w, h, region != nullptr ? &roi : nullptr, shift,
                              eye, own->supports_view() ? &view : nullptr);
    }
    inputs_ = in;
  } catch (const geometry::Error &e) {
    throw DepzError(e.code(), e.what());
  }
  const std::shared_ptr<const view::Geometry> vg = own->view_geometry();
  if (P) {
    g.fx = (*P)[0];
    g.cx = (*P)[2];
    g.fy = (*P)[5];
    g.cy = (*P)[6];
  } else if (vg) {
    // A view window: a plane has a focal length (in the window's own frame: what a
    // focal-aware monocular model needs); the others an angular resolution at their
    // centre, the same on both axes.
    if (vg->window.projection == view::Projection::plane) {
      const auto f = vg->window.focal();
      g.fx = f[0];
      g.fy = f[1];
      // the canvas's pixels: the packets' window is the valid region (a region's), the
      // canvas holds it at the padding
      const geometry::CanvasLayout *lay = own->layout();
      g.cx = vg->window.cx() + (lay != nullptr ? lay->pad_x : 0);
      g.cy = vg->window.cy() + (lay != nullptr ? lay->pad_y : 0);
    } else {
      g.px_per_rad_x = g.px_per_rad_y = 1.0 / vg->window.pitch;
    }
  }
  const bool stereo_cal = own->is_stereo() && stereo_;
  if (stereo_cal) g.baseline_m = own->baseline_m();
  g.is_stereo = stereo_cal ? 1 : 0;
  g.canvas_width = w;
  g.canvas_height = h;
  g.is_rectified = 1;
  if (const geometry::CanvasLayout *l = own->layout(); l != nullptr) {
    g.has_layout = 1;
    g.layout_scale = l->scale;
    g.layout_valid_w = l->valid_w;
    g.layout_valid_h = l->valid_h;
    g.layout_pad_x = l->pad_x;
    g.layout_pad_y = l->pad_y;
    g.layout_eye_w = l->eye_w;
    g.layout_eye_h = l->eye_h;
    g.layout_frame_x = l->frame_x;
    g.layout_frame_y = l->frame_y;
    g.layout_frame_w = l->frame_w;
    g.layout_frame_h = l->frame_h;
    g.layout_right_shift_px = l->right_shift_px;
    g.layout_eye = l->eye == geometry::Eye::right ? DEPZ_EYE_RIGHT : DEPZ_EYE_LEFT;
    g.layout_canvas_width = w;
    g.layout_canvas_height = h;
    g.layout_is_view = vg ? 1 : 0;
    g.layout_is_border_replicate = own->border() == geometry::Border::replicate ? 1 : 0;
  }
  intrinsics_ = Intrinsics{};
  if (vg) {
    // a view window's images have no projection matrix of the camera frame (the frame's
    // view maps their pixels): NaN, as on any wide-angle canvas
    intrinsics_.fx = intrinsics_.fy = intrinsics_.cx = intrinsics_.cy = std::numeric_limits<double>::quiet_NaN();
  } else {
    intrinsics_.fx = g.fx;
    intrinsics_.fy = g.fy;
    intrinsics_.cx = g.cx - (g.has_layout ? g.layout_pad_x : 0);
    intrinsics_.cy = g.cy - (g.has_layout ? g.layout_pad_y : 0);
  }
  has_intrinsics_ = true;
  const size_t bytes = static_cast<size_t>(w) * static_cast<size_t>(h) * 3;
  // a new pair: frames rectified onto the old canvas (and the views a stage kept of
  // them) keep theirs
  for (auto &b : buf_) b = std::make_shared<std::vector<unsigned char>>(bytes, static_cast<unsigned char>(0));
  cal_ = std::move(own);
  rows_ = std::make_shared<const timing::PictureRows>(eye_w, eye_h, stereo_, right_alone_, eyes, p->source->captured_rows(), cal_);
  geometry_ = g;
}

int64_t Canvas::rectify(depz_frame &f, bool rectified) {
  f.picture_rows = rows_;
  f.canvas[0] = f.canvas[1] = nullptr;
  f.canvas_hold[0].reset();
  f.canvas_hold[1].reset();
  f.canvas_rectified[0] = f.canvas_rectified[1] = nullptr;
  if (!cal_) {
    // No calibration: the stages read the eyes as captured; no rectified stream.
    for (int e = 0; e < 2; e++) {
      depz_image_t im{};
      if (!stereo_ && (e == 1) != right_alone_) continue;
      if (!f.picture(!stereo_ ? DEPZ_IMAGE_RAW : e == 0 ? DEPZ_IMAGE_LEFT : DEPZ_IMAGE_RIGHT, im)) continue;
      f.canvas[e] = static_cast<const unsigned char *>(im.data);
      f.canvas_width = im.width;
      f.canvas_height = im.height;
      f.canvas_stride = im.stride_bytes;
    }
    f.canvas_cal.reset();
    f.view.reset();
    f.calibration.reset();
    return 0;
  }
  std::chrono::steady_clock::duration remap_time{};
  const int32_t w = geometry_.canvas_width, h = geometry_.canvas_height;
  const int border = cal_->border() == geometry::Border::replicate ? cv::BORDER_REPLICATE : cv::BORDER_CONSTANT;
  for (int e = 0; e < 2; e++) {
    const bool for_stages = e == 0 ? eye_l_ : eye_r_;
    const bool shown = rectified && (stereo_ || (e == 1) == right_alone_);
    if (!for_stages && !shown) continue;
    const geometry::FixedMap *map = cal_->map(e == 0 ? geometry::Eye::left : geometry::Eye::right);
    const std::optional<sources::PictureView> im = eye_part(f, e, stereo_);
    if (map == nullptr || !im) continue;
    if (map->width != w || map->height != h)
      throw DepzError(DEPZ_E_INTERNAL, "the canvas map is not of the canvas's size");
    const cv::Mat src(im->height, im->width, CV_8UC3, const_cast<unsigned char *>(im->data),
                      static_cast<size_t>(im->stride));
    const cv::Mat m1(h, w, CV_16SC2, const_cast<int16_t *>(map->xy.data()));
    const cv::Mat m2(h, w, CV_16UC1, const_cast<uint16_t *>(map->index.data()));
    unsigned char *const buf = buf_[e]->data();
    cv::Mat dst(h, w, CV_8UC3, buf);
    const auto r0 = std::chrono::steady_clock::now();
    sources::remap_bgr(src, dst, m1, m2, border);
    remap_time += std::chrono::steady_clock::now() - r0;
    if (dst.data != buf) throw DepzError(DEPZ_E_INTERNAL, "the remap did not write into the canvas");
    if (for_stages) {
      f.canvas[e] = buf;
      f.canvas_hold[e] = buf_[e];  // the view a stage takes stays allocated while the frame lives
    }
    if (shown) {
      // _valid_copy: the packet's rectified image is the valid region's copy.
      const geometry::CanvasLayout *l = cal_->layout();
      const int32_t x = l != nullptr ? l->pad_x : 0, y = l != nullptr ? l->pad_y : 0;
      depz_image_t v{};
      v.struct_size = sizeof v;
      v.format = DEPZ_PIX_BGR8;
      v.width = l != nullptr ? l->valid_w : w;
      v.height = l != nullptr ? l->valid_h : h;
      v.stride_bytes = w * 3;
      v.data = buf + (static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 3;
      const depz_status s = f.put(e == 0 ? DEPZ_IMAGE_RECTIFIED_LEFT : DEPZ_IMAGE_RECTIFIED_RIGHT, v);
      if (s != DEPZ_OK) throw_thread_error(s);
    }
  }
  f.canvas_width = w;
  f.canvas_height = h;
  f.canvas_stride = w * 3;
  f.canvas_cal = cal_;
  f.calibration = cal_;
  f.view = cal_->view_geometry();
  f.info.has_intrinsics = 1;
  f.info.intrinsics_fx = intrinsics_.fx;
  f.info.intrinsics_fy = intrinsics_.fy;
  f.info.intrinsics_cx = intrinsics_.cx;
  f.info.intrinsics_cy = intrinsics_.cy;
  return std::chrono::duration_cast<std::chrono::microseconds>(remap_time).count();
}

void Canvas::clear_views(depz_frame &f) noexcept {
  if (f.canvas[0] != nullptr || f.canvas[1] != nullptr) {
    f.canvas_rectified[0] = f.canvas[0];
    f.canvas_rectified[1] = f.canvas[1];
    f.canvas_rectified_width = f.canvas_width;
    f.canvas_rectified_height = f.canvas_height;
    f.canvas_rectified_stride = f.canvas_stride;
  }
  f.canvas[0] = f.canvas[1] = nullptr;
  f.canvas_width = f.canvas_height = f.canvas_stride = 0;
}

void Canvas::restore_views(depz_frame &f) noexcept {
  // still allocated: the canvas buffers through canvas_hold, the eyes as captured are the
  // frame's own images (a replaced one is retired, never freed, while the frame lives)
  f.canvas[0] = f.canvas_rectified[0];
  f.canvas[1] = f.canvas_rectified[1];
  f.canvas_width = f.canvas_rectified_width;
  f.canvas_height = f.canvas_rectified_height;
  f.canvas_stride = f.canvas_rectified_stride;
}

}  // namespace depz::base
