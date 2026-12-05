// SPDX-License-Identifier: Apache-2.0
//
// The family `canvas` (contracts/sdk/canvas_vectors.json, tools/native/make_canvas_vectors.py):
// the pipeline's canvas (contracts/sdk/pipeline.md rule 2) and the delivered images'
// intrinsics as the reference's Pipeline makes them on a replay of the contract's recording.
// Each case: the recording (every frame, no pacing), the rectified stream on, no stage (the
// canvas: canvas_width / canvas_height, else the eye's size) or one stage asking for the case's
// canvas through the vtable's requested_canvas. Compared: the geometry the stage was prepared
// with, depz_pipeline_info's canvas intrinsics, the first frame's intrinsics and its
// rectified images (size exactly, mean within 0.5). The rectification is the closed part's: an
// open build skips the family.
#include <depz/depz.h>

#include <cmath>
#include <limits>
#include <string>

#include "parity.hpp"

namespace fs = std::filesystem;

namespace depz::parity {

namespace {

struct Probe {
  depz_canvas_request_t req{};
  depz_stage_geometry_t geometry{};  // start's prepare (the first)
  int prepared = 0;
};

double num(const json &v) { return v.is_null() ? std::numeric_limits<double>::quiet_NaN() : v.get<double>(); }

void compare_layout(Check &c, const std::string &what, const depz_stage_geometry_t &g, const json &want) {
  c.close(what + ".scale", g.layout_scale, want.at("scale"), 1e-9, true);
  c.equal(what + ".valid_w", g.layout_valid_w, want.at("valid_w").get<int32_t>());
  c.equal(what + ".valid_h", g.layout_valid_h, want.at("valid_h").get<int32_t>());
  c.equal(what + ".pad_x", g.layout_pad_x, want.at("pad_x").get<int32_t>());
  c.equal(what + ".pad_y", g.layout_pad_y, want.at("pad_y").get<int32_t>());
  c.equal(what + ".eye_w", g.layout_eye_w, want.at("eye_w").get<int32_t>());
  c.equal(what + ".eye_h", g.layout_eye_h, want.at("eye_h").get<int32_t>());
  c.equal(what + ".frame_x", g.layout_frame_x, want.at("frame_x").get<int32_t>());
  c.equal(what + ".frame_y", g.layout_frame_y, want.at("frame_y").get<int32_t>());
  c.equal(what + ".frame_w", g.layout_frame_w, want.at("frame_w").get<int32_t>());
  c.equal(what + ".frame_h", g.layout_frame_h, want.at("frame_h").get<int32_t>());
  c.equal(what + ".right_shift_px", g.layout_right_shift_px, want.at("right_shift_px").get<int32_t>());
}

void compare_intrinsics(Check &c, const std::string &what, int32_t has, double fx, double fy, double cx, double cy,
                        const json &want) {
  if (want.is_null()) {
    c.equal(what + ": none", has, 0);
    return;
  }
  if (!c.equal(what + ": given", has, 1)) return;
  c.close(what + ".fx", fx, num(want.at("fx")), 1e-9, true);
  c.close(what + ".fy", fy, num(want.at("fy")), 1e-9, true);
  c.close(what + ".cx", cx, num(want.at("cx")), 1e-9, true);
  c.close(what + ".cy", cy, num(want.at("cy")), 1e-9, true);
}

void compare_image(Check &c, const std::string &what, const depz_frame *f, depz_image_kind kind, const json &want) {
  depz_image_t im{};
  im.struct_size = sizeof im;
  const depz_status s = depz_frame_image(f, kind, &im);
  if (want.is_null()) {
    c.equal(what + ": none", std::string(depz_status_name(s)), std::string("unavailable"));
    return;
  }
  if (!c.equal(what, s, DEPZ_OK)) return;
  c.equal(what + ".width", im.width, want.at("width").get<int32_t>());
  c.equal(what + ".height", im.height, want.at("height").get<int32_t>());
  double sum = 0;
  const auto *px = static_cast<const uint8_t *>(im.data);
  for (int32_t y = 0; y < im.height; y++)
    for (int32_t x = 0; x < im.width * 3; x++) sum += px[size_t(y) * size_t(im.stride_bytes) + size_t(x)];
  c.close(what + ".mean", sum / (double(im.width) * im.height * 3), want.at("mean"), 0.5, false, "rectified mean");
}

}  // namespace

Result run_canvas(const fs::path &contracts) {
  Result r;
  const json doc = load(contracts / "sdk" / "canvas_vectors.json");
#ifndef DEPZ_PARITY_CLOSED
  if (true) {
    r.skipped = doc.at("cases").size();
    r.skipped_why = "the rectification is the closed part's: not in this build";
    return r;
  }
#endif
  depz_context *ctx = nullptr;
  if (depz_context_create(nullptr, &ctx) != DEPZ_OK) {
    r.failed = doc.at("cases").size();
    r.failures.push_back("depz_context_create failed");
    return r;
  }
  const std::string path = (contracts / "recording" / doc.at("recording").get<std::string>()).string();
  for (const json &cs : doc.at("cases")) {
    Check c(r, cs.at("case").get<std::string>());
    depz_replay_options_t o;
    depz_replay_options_init(&o);
    o.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
    o.pace_playback = DEPZ_SWITCH_OFF;
    depz_source *src = nullptr;
    if (!c.equal("source", depz_source_create_recording(ctx, path.c_str(), &o, &src), DEPZ_OK)) continue;
    Probe probe;
    depz_stage *st = nullptr;
    const bool staged = cs.contains("request");
    if (staged) {
      const json &q = cs.at("request");
      probe.req.width = q.at("width");
      probe.req.height = q.at("height");
      for (const json &e : q.at("eyes"))
        probe.req.eyes |= e.get<std::string>() == "left" ? DEPZ_CANVAS_EYE_LEFT : DEPZ_CANVAS_EYE_RIGHT;
      probe.req.right_shift_px = q.value("right_shift_px", 0);
      depz_stage_vtable_t tv{};
      tv.struct_size = sizeof tv;
      tv.name = "probe";
      tv.streams = DEPZ_STREAM_DEPTH;
      tv.user = &probe;
      tv.requested_canvas = [](void *u, depz_canvas_request_t *req, int32_t *wanted) {
        const uint32_t size = req->struct_size;
        *req = static_cast<Probe *>(u)->req;
        req->struct_size = size;
        *wanted = 1;
        return static_cast<depz_status>(DEPZ_OK);
      };
      tv.prepare = [](void *u, const depz_stage_geometry_t *g) {
        auto *p = static_cast<Probe *>(u);
        if (p->prepared++ == 0) p->geometry = *g;
        return static_cast<depz_status>(DEPZ_OK);
      };
      tv.process = [](void *, depz_frame *) { return static_cast<depz_status>(DEPZ_OK); };
      if (!c.equal("stage", depz_stage_create(&tv, &st), DEPZ_OK)) {
        depz_source_release(src);
        continue;
      }
    }
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.output_drop_policy = DEPZ_DROP_BLOCK;
    cfg.streams = staged ? (DEPZ_STREAM_RECTIFIED | DEPZ_STREAM_DEPTH) : DEPZ_STREAM_RECTIFIED;
    if (cs.contains("canvas_size")) {  // (height, width)
      cfg.canvas_height = cs.at("canvas_size")[0];
      cfg.canvas_width = cs.at("canvas_size")[1];
    }
    depz_pipeline *p = nullptr;
    if (c.equal("pipeline", depz_pipeline_create(src, staged ? &st : nullptr, staged ? 1 : 0, &cfg, &p), DEPZ_OK) &&
        c.equal("start", depz_pipeline_start(p, nullptr, nullptr), DEPZ_OK)) {
      depz_frame *f = nullptr;
      if (c.equal("get", depz_pipeline_get(p, 30000, &f), DEPZ_OK)) {
        if (staged) {
          const json &g = cs.at("geometry");
          const depz_stage_geometry_t &got = probe.geometry;
          c.truth("prepared at start", probe.prepared >= 1);
          c.equal("canvas_width", got.canvas_width, g.at("canvas_width").get<int32_t>());
          c.equal("canvas_height", got.canvas_height, g.at("canvas_height").get<int32_t>());
          c.close("fx", got.fx, num(g.at("fx")), 1e-9, true);
          c.close("fy", got.fy, num(g.at("fy")), 1e-9, true);
          c.close("cx", got.cx, num(g.at("cx")), 1e-9, true);
          c.close("cy", got.cy, num(g.at("cy")), 1e-9, true);
          c.close("baseline_m", got.baseline_m, num(g.at("baseline_m")), 1e-9, true);
          c.equal("is_stereo", got.is_stereo != 0, g.at("is_stereo").get<bool>());
          c.equal("is_rectified", got.is_rectified != 0, g.at("is_rectified").get<bool>());
          c.equal("eye", std::string(got.eye == DEPZ_EYE_RIGHT ? "right" : "left"), g.at("eye").get<std::string>());
          if (c.equal("has_layout", got.has_layout, 1)) compare_layout(c, "layout", got, g.at("layout"));
        }
        depz_frame_info_t fi{};
        fi.struct_size = sizeof fi;
        if (c.equal("frame_info", depz_frame_info(f, &fi), DEPZ_OK))
          compare_intrinsics(c, "intrinsics", fi.has_intrinsics, fi.intrinsics_fx, fi.intrinsics_fy, fi.intrinsics_cx,
                             fi.intrinsics_cy, cs.at("packet").at("intrinsics"));
        compare_image(c, "rectified_left", f, DEPZ_IMAGE_RECTIFIED_LEFT, cs.at("packet").at("rectified_left"));
        compare_image(c, "rectified_right", f, DEPZ_IMAGE_RECTIFIED_RIGHT, cs.at("packet").at("rectified_right"));
        depz_frame_release(f);
      }
      depz_pipeline_stop(p);
    }
    depz_pipeline_release(p);
    depz_stage_release(st);
    depz_source_release(src);
  }
  depz_context_release(ctx);
  return r;
}

}  // namespace depz::parity
