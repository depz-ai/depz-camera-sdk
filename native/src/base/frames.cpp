// SPDX-License-Identifier: Apache-2.0
//
// Frames: pulled, reference counted; their images belong to them (c_api.md
// section 4).
#include <depz/depz.h>

#include <algorithm>
#include <cstring>

#include "base/objects.hpp"
#include "common/abi.hpp"
#include "timing/point_time.hpp"

using depz::detail::fail;
using depz::detail::guarded;

namespace {

// The frame's own part of a question about the time of its points; DepzError unavailable where
// it has none.
depz::timing::PointTimeFrame point_time_frame(const depz_frame &f) {
  if (!f.has_timing)
    throw depz::detail::DepzError(DEPZ_E_UNAVAILABLE, "the frame has no timing: its source does not time its frames");
  if (!f.picture_rows)
    throw depz::detail::DepzError(DEPZ_E_UNAVAILABLE, "no pipeline made this frame: its points have no time");
  depz::timing::PointTimeFrame q;
  q.rows = f.timing.rows;
  q.row_time_ns = f.timing.row_time_ns;
  q.exposure_start_ns = f.timing.exposure_start_ns;
  q.exposure_ns = f.timing.exposure_ns;
  q.right_shift_px = f.info.right_shift_px;
  q.maps_in_right_eye = f.info.eye == DEPZ_EYE_RIGHT;
  if (const DepzImage *d = f.find(DEPZ_IMAGE_DISPARITY); d != nullptr && d->format == DEPZ_PIX_F32) {
    q.disparity = reinterpret_cast<const float *>(d->data.data());
    q.disparity_width = d->width;
    q.disparity_height = d->height;
    q.disparity_stride_bytes = d->stride_bytes;
  }
  return q;
}

}  // namespace

depz_frame::depz_frame() {
  info.struct_size = sizeof info;
  info.source_frame_index = -1;
  info.sequence = -1;
  timing.struct_size = sizeof timing;
}

const DepzImage *depz_frame::find(depz_image_kind kind) const noexcept {
  for (const DepzImage &im : images)
    if (im.kind == kind) return &im;
  return nullptr;
}

bool depz_frame::picture(depz_image_kind kind, depz_image_t &out) const {
  out = depz_image_t{};
  out.struct_size = sizeof out;
  if (const DepzImage *im = find(kind)) {
    out.data = im->data.data();
    out.width = im->width;
    out.height = im->height;
    out.stride_bytes = im->stride_bytes;
    out.format = im->format;
    return true;
  }
  if (!pictures) return false;
  std::optional<depz::sources::PictureView> v;
  if (kind == DEPZ_IMAGE_RAW) v = pictures->whole(payload);
  else if (kind == DEPZ_IMAGE_LEFT) v = pictures->eye(0, payload);
  else if (kind == DEPZ_IMAGE_RIGHT) v = pictures->eye(1, payload);
  if (!v) return false;
  out.data = v->data;
  out.width = v->width;
  out.height = v->height;
  out.stride_bytes = v->stride;
  out.format = DEPZ_PIX_BGR8;
  return true;
}

bool depz_frame::decode() const { return !pictures || pictures->whole(payload).has_value(); }

depz_status depz_frame::put(depz_image_kind kind, const depz_image_t &img) {
  if (kind == DEPZ_IMAGE_CANVAS_LEFT || kind == DEPZ_IMAGE_CANVAS_RIGHT)
    return fail(DEPZ_E_INVALID_ARGUMENT, "the canvases are the pipeline's: they are not put into a frame");
  if (kind < DEPZ_IMAGE_RAW || kind > DEPZ_IMAGE_POINT_CLOUD)
    return fail(DEPZ_E_INVALID_ARGUMENT, "not a depz_image_kind");
  const int32_t bpp = depz::detail::bytes_per_pixel(img.format);
  if (bpp == 0) return fail(DEPZ_E_INVALID_ARGUMENT, "not a depz_pixel_format");
  if (img.data == nullptr || img.width <= 0 || img.height <= 0)
    return fail(DEPZ_E_INVALID_ARGUMENT, "an empty image");
  const int64_t row = static_cast<int64_t>(img.width) * bpp;
  if (img.stride_bytes < row) return fail(DEPZ_E_INVALID_ARGUMENT, "stride_bytes is less than a row");
  DepzImage im;
  im.kind = kind;
  im.width = img.width;
  im.height = img.height;
  im.format = img.format;
  im.stride_bytes = static_cast<int32_t>(row);
  im.data.resize(static_cast<size_t>(row) * static_cast<size_t>(img.height));
  const auto *src = static_cast<const unsigned char *>(img.data);
  for (int32_t y = 0; y < img.height; y++)
    std::memcpy(im.data.data() + static_cast<size_t>(row) * static_cast<size_t>(y),
                src + static_cast<size_t>(img.stride_bytes) * static_cast<size_t>(y), static_cast<size_t>(row));
  for (DepzImage &old : images) {
    if (old.kind == kind) {
      // what a stage read of the image it replaces stays valid while the frame lives
      retired.push_back(std::move(old.data));
      old = std::move(im);
      return DEPZ_OK;
    }
  }
  images.push_back(std::move(im));
  return DEPZ_OK;
}

extern "C" {

DEPZ_API depz_status depz_frame_info(const depz_frame *f, depz_frame_info_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (f == nullptr) return depz::detail::null_argument("f");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    depz_frame_info_t v = f->info;
    v.has_frame_record = f->record ? 1 : 0;
    if (f->record) {
      v.frame_record_frame = f->record->frame;
      v.frame_record_counter = f->record->counter;
      v.frame_record_exposure_lines = f->record->exposure_lines;
      v.frame_record_frame_length_lines = f->record->frame_length_lines;
    }
    // RawFrame.device_time: the camera clock's u32 values, -1 when absent
    v.has_device_time = f->device ? 1 : 0;
    if (f->device) {
      const depz::timing::UvcFrameTime &d = *f->device;
      const auto ticks = [](const std::optional<uint32_t> &t) { return t ? static_cast<int64_t>(*t) : int64_t{-1}; };
      v.device_time_complete = d.complete ? 1 : 0;
      v.device_time_sequence = d.sequence;
      v.device_time_buffer_ns = d.buffer_ns;
      v.device_time_headers = d.headers;
      v.device_time_pts = ticks(d.pts);
      v.device_time_first_data_stc = ticks(d.first_data_stc);
      v.device_time_eof_stc = ticks(d.eof_stc);
      v.device_time_sync_stc = ticks(d.sync_stc);
      v.device_time_sync_host_ns = d.sync_host_ns ? *d.sync_host_ns : int64_t{-1};
    }
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_frame_calibration(const depz_frame *f, depz_calibration **out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (f == nullptr) return depz::detail::null_argument("f");
    return depz::detail::give_snapshot(f->calibration, "the frame was not rectified: it has no calibration", out);
  });
}

DEPZ_API depz_status depz_frame_timing(const depz_frame *f, depz_frame_timing_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (f == nullptr) return depz::detail::null_argument("f");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    if (!f->has_timing) return fail(DEPZ_E_UNAVAILABLE, "the frame has no timing");
    depz::detail::write_out(out, f->timing);
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_frame_point_time(const depz_frame *f, depz_picture picture, depz_eye eye, const double *x,
                                           const double *y, size_t n, int64_t *start_ns, int64_t *middle_ns,
                                           int64_t *end_ns) {
  return depz::detail::guarded([&]() -> depz_status {
    if (f == nullptr) return depz::detail::null_argument("f");
    if (n > 0 && (x == nullptr || y == nullptr)) return depz::detail::null_argument("x, y");
    const depz::timing::PointTimeFrame q = point_time_frame(*f);
    f->picture_rows->point_time(q, picture, eye, x, y, n, start_ns, middle_ns, end_ns);
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_frame_point_time_offsets(const depz_frame *f, depz_picture picture, depz_eye eye,
                                                   depz_image_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (f == nullptr) return depz::detail::null_argument("f");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    const depz::timing::PointTimeFrame q = point_time_frame(*f);
    std::shared_ptr<const depz::timing::PointTimeOffsets> got;
    const void *const made_from = f->picture_rows->by_disparity(q, picture, eye) ? q.disparity : nullptr;
    if (made_from == nullptr) got = f->picture_rows->offsets(q, picture, eye);  // the kept one (or its refusal)
    {
      std::lock_guard<std::mutex> lock(f->lent_mu);
      const auto lent = std::find_if(f->lent_offsets.begin(), f->lent_offsets.end(), [&](const auto &l) {
        return made_from != nullptr ? l.disparity == made_from && l.eye == eye : l.offsets == got;
      });
      if (lent != f->lent_offsets.end()) {
        got = lent->offsets;
      } else {
        if (made_from != nullptr) got = f->picture_rows->offsets(q, picture, eye);
        f->lent_offsets.push_back({got, made_from, eye});
      }
    }
    depz_image_t v{};
    v.struct_size = sizeof v;
    v.data = got->ns.data();
    v.width = got->width;
    v.height = got->height;
    v.stride_bytes = got->width * static_cast<int32_t>(sizeof(float));
    v.format = DEPZ_PIX_F32;
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_frame_image(const depz_frame *f, depz_image_kind kind, depz_image_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (f == nullptr) return depz::detail::null_argument("f");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    if (kind == DEPZ_IMAGE_CANVAS_LEFT || kind == DEPZ_IMAGE_CANVAS_RIGHT) {
      // Inside a stage's process only: the pipeline's buffer, not a copy.
      const unsigned char *data = f->canvas[kind == DEPZ_IMAGE_CANVAS_LEFT ? 0 : 1];
      if (data == nullptr)
        return fail(DEPZ_E_UNAVAILABLE, "no canvas of this eye: a canvas is there inside a stage's process only",
                    "{\"kind\": " + std::to_string(kind) + "}");
      depz_image_t v{};
      v.struct_size = sizeof v;
      v.data = data;
      v.width = f->canvas_width;
      v.height = f->canvas_height;
      v.stride_bytes = f->canvas_stride;
      v.format = DEPZ_PIX_BGR8;
      depz::detail::write_out(out, v);
      return DEPZ_OK;
    }
    if (kind == DEPZ_IMAGE_RAW || kind == DEPZ_IMAGE_LEFT || kind == DEPZ_IMAGE_RIGHT) {
      depz_image_t v{};
      if (f->picture(kind, v)) {
        depz::detail::write_out(out, v);
        return DEPZ_OK;
      }
      if (!f->decode())
        return fail(DEPZ_E_UNAVAILABLE, "the frame did not decode (a damaged frame: dropped)",
                    "{\"kind\": " + std::to_string(kind) + "}");
    }
    const DepzImage *im = f->find(kind);
    if (im == nullptr)
      return fail(DEPZ_E_UNAVAILABLE, "the frame does not carry this image",
                  "{\"kind\": " + std::to_string(kind) + "}");
    depz_image_t v{};
    v.struct_size = sizeof v;
    v.data = im->data.data();
    v.width = im->width;
    v.height = im->height;
    v.stride_bytes = im->stride_bytes;
    v.format = im->format;
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_frame_payload(const depz_frame *f, const void **data, size_t *size) {
  return depz::detail::guarded([&]() -> depz_status {
    if (f == nullptr) return depz::detail::null_argument("f");
    if (data == nullptr || size == nullptr) return depz::detail::null_argument("data, size");
    if (!f->has_payload) return fail(DEPZ_E_UNAVAILABLE, "the frame has no payload (not a grabbed camera frame)");
    *data = f->payload.data();
    *size = f->payload.size();
    return DEPZ_OK;
  });
}

DEPZ_API depz_frame *depz_frame_retain(depz_frame *f) {
  return depz::detail::guarded_or<depz_frame *>(f, [&]() -> depz_frame * {
    return depz::detail::retain(f);
  });
}

DEPZ_API void depz_frame_release(depz_frame *f) {
  depz::detail::guarded_void([&] {
    depz::detail::release(f);
  });
}

DEPZ_API depz_status depz_frame_put_image(depz_frame *f, depz_image_kind kind, const depz_image_t *img) {
  return guarded([&]() -> depz_status {
    if (f == nullptr) return depz::detail::null_argument("f");
    if (img == nullptr) return depz::detail::null_argument("img");
    if (f->sealed.load()) return fail(DEPZ_E_INVALID_STATE, "the frame was handed out: it does not change any more");
    return f->put(kind, *img);
  });
}

}  // extern "C"
