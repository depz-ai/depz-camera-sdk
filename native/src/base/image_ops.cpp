// SPDX-License-Identifier: Apache-2.0
//
// depz_internal_image_ops (common/image_ops.h): OpenCV's resize, the left-right check and
// the classical matchers for libdepz_inference, and filterSpeckles for libdepz_depth's
// speckle filter: neither has OpenCV of its own (porting.md, question 8). Internal: not part of the public ABI.
#include "common/image_ops.h"

#include <cstring>
#include <string_view>

#include <opencv2/calib3d.hpp>
#include <opencv2/core/utility.hpp>
#include <opencv2/imgproc.hpp>

#include "base/canvas.hpp"
#include "base/objects.hpp"
#include "common/abi.hpp"
#include "common/thread_name.hpp"
#include "geometry/calibration.hpp"
#include "depth/disparity_rules.hpp"
#include "inference/classical_stereo.hpp"
#include "sources/picture_mark.hpp"
#include "timing/point_time.hpp"

struct depz_internal_classical {
  depz::classical::Matcher matcher;
  depz_internal_classical(depz::classical::Kind kind, int32_t h, int32_t w) : matcher(kind, h, w) {}
};

struct depz_internal_lr_check {
  depz::depth::LeftRightCheck check;
};

namespace {

using depz::detail::DepzError;
using depz::detail::guarded;
using depz::detail::null_argument;

depz_status resize_linear_u8c3(const uint8_t *src, int32_t w, int32_t h, int64_t stride, uint8_t *dst, int32_t dst_w,
                               int32_t dst_h, int64_t dst_stride) {
  return guarded([&]() -> depz_status {
    if (src == nullptr) return null_argument("src");
    if (dst == nullptr) return null_argument("dst");
    if (w <= 0 || h <= 0 || dst_w <= 0 || dst_h <= 0 || stride < int64_t(w) * 3 || dst_stride < int64_t(dst_w) * 3)
      return depz::detail::fail(DEPZ_E_INVALID_ARGUMENT, "a picture of no size or a stride shorter than a row");
    const cv::Mat in(h, w, CV_8UC3, const_cast<uint8_t *>(src), static_cast<size_t>(stride));
    cv::Mat out(dst_h, dst_w, CV_8UC3, dst, static_cast<size_t>(dst_stride));
    cv::resize(in, out, cv::Size(dst_w, dst_h), 0, 0, cv::INTER_LINEAR);
    if (out.data != dst) throw DepzError(DEPZ_E_INTERNAL, "cv::resize did not write into the buffer");
    return DEPZ_OK;
  });
}

depz_status lr_check_create(depz_internal_lr_check **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return null_argument("out");
    *out = new depz_internal_lr_check();
    return DEPZ_OK;
  });
}

depz_status lr_check_run(depz_internal_lr_check *lr, const float *left, const float *mirrored, int32_t w, int32_t h,
                         double tolerance_px, int32_t pad_x, int32_t pad_y, int32_t valid_w, int32_t valid_h, float *out,
                         int64_t out_stride_bytes) {
  return guarded([&]() -> depz_status {
    if (lr == nullptr) return null_argument("lr");
    if (left == nullptr || mirrored == nullptr || out == nullptr) return null_argument("left, mirrored, out");
    lr->check.run(left, mirrored, w, h, tolerance_px, pad_x, pad_y, valid_w, valid_h, out, out_stride_bytes);
    return DEPZ_OK;
  });
}

void lr_check_release(depz_internal_lr_check *lr) { delete lr; }

depz_status classical_create(const char *slug, int32_t canvas_w, int32_t canvas_h, depz_internal_classical **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return null_argument("out");
    *out = nullptr;
    if (slug == nullptr) return null_argument("slug");
    const std::string_view s(slug);
    depz::classical::Kind kind;
    if (s == depz::classical::slug(depz::classical::Kind::sgbm))
      kind = depz::classical::Kind::sgbm;
    else if (s == depz::classical::slug(depz::classical::Kind::stereo_bm))
      kind = depz::classical::Kind::stereo_bm;
    else
      return depz::detail::fail(DEPZ_E_NOT_FOUND, "not a classical matcher",
                                "{\"model\": " + depz::detail::json_string(s) + "}");
    *out = new depz_internal_classical(kind, canvas_h, canvas_w);
    return DEPZ_OK;
  });
}

depz_status classical_compute(depz_internal_classical *m, const uint8_t *left, int64_t left_stride,
                              const uint8_t *right, int64_t right_stride, float *out, int64_t out_stride_bytes) {
  return guarded([&]() -> depz_status {
    if (m == nullptr) return null_argument("m");
    if (left == nullptr || right == nullptr || out == nullptr) return null_argument("left, right, out");
    const int32_t w = m->matcher.canvas_w(), h = m->matcher.canvas_h();
    const depz::classical::BgrView l{left, w, h, left_stride}, r{right, w, h, right_stride};
    m->matcher.compute(l, r, depz::classical::ValidRegion{0, 0, w, h}, out, out_stride_bytes);
    return DEPZ_OK;
  });
}

depz_status classical_control_set(depz_internal_classical *m, const char *name, double value, double *applied) {
  return guarded([&]() -> depz_status {
    if (m == nullptr) return null_argument("m");
    if (name == nullptr) return null_argument("name");
    const int32_t v = m->matcher.control_set(name, value);
    if (applied != nullptr) *applied = v;
    return DEPZ_OK;
  });
}

depz_status classical_control_get(const depz_internal_classical *m, const char *name, double *value) {
  return guarded([&]() -> depz_status {
    if (m == nullptr) return null_argument("m");
    if (name == nullptr) return null_argument("name");
    if (value == nullptr) return null_argument("value");
    *value = m->matcher.control(name);
    return DEPZ_OK;
  });
}

void classical_release(depz_internal_classical *m) { delete m; }

depz_status filter_speckles_s16(int16_t *img, int32_t w, int32_t h, int64_t stride, int16_t new_val,
                                int32_t max_speckle_size, int32_t max_diff) {
  return guarded([&]() -> depz_status {
    if (img == nullptr) return null_argument("img");
    if (w <= 0 || h <= 0 || stride < int64_t(w) * 2)
      return depz::detail::fail(DEPZ_E_INVALID_ARGUMENT, "a map of no size or a stride shorter than a row");
    cv::Mat m(h, w, CV_16SC1, img, static_cast<size_t>(stride));
    cv::filterSpeckles(m, new_val, max_speckle_size, max_diff);
    return DEPZ_OK;
  });
}

depz_status canvas_depth(const depz_frame *f, const float *disparity, int32_t w, int32_t h, float *depth) {
  return guarded([&]() -> depz_status {
    if (f == nullptr) return null_argument("f");
    if (disparity == nullptr || depth == nullptr) return null_argument("disparity, depth");
    if (w <= 0 || h <= 0) return depz::detail::fail(DEPZ_E_INVALID_ARGUMENT, "a map of no size");
    if (!f->canvas_cal)
      return depz::detail::fail(DEPZ_E_UNAVAILABLE, "no calibration: depth from disparity needs the source's");
    if (!f->canvas_cal->is_stereo())
      return depz::detail::fail(DEPZ_E_UNAVAILABLE, "disparity_to_depth on a mono calibration");
    f->canvas_cal->disparity_to_depth(disparity, w, h, depth);
    return DEPZ_OK;
  });
}

depz_status canvas_point_cloud(const depz_frame *f, const float *depth, int32_t w, int32_t h, float *points) {
  return guarded([&]() -> depz_status {
    if (f == nullptr) return null_argument("f");
    if (depth == nullptr || points == nullptr) return null_argument("depth, points");
    if (w <= 0 || h <= 0) return depz::detail::fail(DEPZ_E_INVALID_ARGUMENT, "a map of no size");
    if (!f->canvas_cal)
      return depz::detail::fail(DEPZ_E_UNAVAILABLE, "no calibration: the point cloud needs the source's");
    f->canvas_cal->depth_to_point_cloud(depth, w, h, points);
    return DEPZ_OK;
  });
}

uint32_t frame_wanted(const depz_frame *f) { return f != nullptr ? f->wanted : 0; }

depz_status add_disparity_offset(float *disparity, int32_t w, int32_t h, int64_t stride_bytes,
                                 int32_t right_shift_px) {
  return guarded([&]() -> depz_status {
    if (disparity == nullptr) return null_argument("disparity");
    depz::depth::add_disparity_offset(disparity, w, h, stride_bytes, right_shift_px);
    return DEPZ_OK;
  });
}

depz_status pipeline_disparity_to_depth(depz_pipeline *p, const float *disparity, int32_t w, int32_t h,
                                        float *depth) {
  return guarded([&]() -> depz_status {
    if (p == nullptr) return null_argument("p");
    if (disparity == nullptr || depth == nullptr) return null_argument("disparity, depth");
    if (w <= 0 || h <= 0) return depz::detail::fail(DEPZ_E_INVALID_ARGUMENT, "a map of no size");
    std::shared_ptr<const depz::geometry::Calibration> cal;
    {
      std::lock_guard<std::mutex> lock(p->mmu);
      cal = p->canvas_cal;
    }
    if (!cal)
      return depz::detail::fail(DEPZ_E_UNAVAILABLE,
                                "no canvas calibration yet: depth from disparity needs the source's calibration "
                                "and a started pipeline");
    if (!cal->is_stereo())
      return depz::detail::fail(DEPZ_E_UNAVAILABLE, "disparity_to_depth on a mono calibration");
    cal->disparity_to_depth(disparity, w, h, depth);
    return DEPZ_OK;
  });
}

// Python: Pipeline._change_stage for a depth-stage control (_set_stage_control_now): the
// control is applied, and when the canvas is built (active_calibration._canvas_layout) the
// geometry is built again; a refusal (a fisheye or splined calibration has no shifted window)
// takes the value back and raises. Here the caller holds ctlmu and the configuration holds the
// new value: the canvas is planned again on a copy, the one in force untouched (the worker
// builds it before the next frame); its refusal is this call's error. The recorded settings a
// build notes (recorded_mono_eye, recorded_canvas_size) stay the worker's to note.
depz_status pipeline_check_canvas(depz_pipeline *p) {
  return guarded([&]() -> depz_status {
    if (p == nullptr) return null_argument("p");
    if (!p->canvas || p->canvas->source_calibration() == nullptr) return DEPZ_OK;  // not built yet
    const int32_t mono_eye = p->recorded_mono_eye.load();
    const int64_t canvas_size = p->recorded_canvas_size.load();
    auto put_back = [&] {
      p->recorded_mono_eye = mono_eye;
      p->recorded_canvas_size = canvas_size;
    };
    depz::base::Canvas trial;
    try {
      trial.build(p, depz::detail::pipeline_calibration(p));
    } catch (...) {
      put_back();
      throw;
    }
    put_back();
    return DEPZ_OK;
  });
}

depz_status pipeline_filter_reset(depz_pipeline *p, const char *slug) {
  return guarded([&]() -> depz_status {
    if (p == nullptr) return null_argument("p");
    if (slug == nullptr) return null_argument("slug");
    // the stages are fixed when the pipeline is made: no lock, no wait for a frame
    for (auto &st : p->stages)
      if (st->scopes != nullptr && st->scopes->reset_filter(slug)) return DEPZ_OK;
    return depz::detail::fail(DEPZ_E_NOT_FOUND, (std::string("no filter ") + slug + " in the pipeline's stages").c_str(),
                              "{\"filter\": " + depz::detail::json_string(slug) + "}");
  });
}

depz_status opencv_threads_set(int32_t threads) {
  return guarded([&]() -> depz_status {
    if (threads < 1) return depz::detail::fail(DEPZ_E_INVALID_ARGUMENT, "threads: 1 or more");
    cv::setNumThreads(threads);
    return DEPZ_OK;
  });
}

depz_status hidden_pixels(const depz_frame *f, const float *disparity, int32_t right_shift_px, int32_t in_right_eye,
                          int32_t w, int32_t h, uint8_t *hidden, int32_t *any) {
  return guarded([&]() -> depz_status {
    if (f == nullptr || hidden == nullptr || any == nullptr) return null_argument("f, hidden, any");
    *any = 0;
    const int32_t rows = f->has_payload && f->picture_rows ? depz::sources::marked_rows(f->payload) : 0;
    if (rows == 0) return DEPZ_OK;
    f->picture_rows->hidden(rows, in_right_eye != 0, disparity, right_shift_px, w, h, hidden);
    *any = 1;
    return DEPZ_OK;
  });
}

const depz_internal_image_ops_t kOps = {
    sizeof(depz_internal_image_ops_t),
    resize_linear_u8c3,
    lr_check_create,
    lr_check_run,
    lr_check_release,
    classical_create,
    classical_compute,
    classical_control_set,
    classical_control_get,
    classical_release,
    filter_speckles_s16,
    canvas_depth,
    canvas_point_cloud,
    frame_wanted,
    add_disparity_offset,
    depz::base::set_region,
    pipeline_disparity_to_depth,
    pipeline_check_canvas,
    pipeline_filter_reset,
    opencv_threads_set,
    hidden_pixels,
};

}  // namespace

extern "C" DEPZ_INTERNAL_API const depz_internal_image_ops_t *depz_internal_image_ops(uint32_t abi_version) {
  // the other libraries' threads reach OpenCV only through these: its pool is started first,
  // under the process's name (src/base/thread_pools.cpp), not under one of their threads' names
#if defined(__linux__)
  if (depz::threads::start_pools != nullptr) depz::threads::start_pools();
#endif
  return abi_version == DEPZ_INTERNAL_IMAGE_OPS_ABI ? &kOps : nullptr;
}
