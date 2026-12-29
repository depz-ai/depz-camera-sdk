// SPDX-License-Identifier: Apache-2.0
//
// The family `filters-ceiling` (contracts/filters/ceiling_vectors.json,
// tools/native/make_reliability_ceiling_vectors.py): the reliability filter's range edge on a
// pipeline. The depth stage gives its filters the model's disparity ceiling (the catalog's
// max_disparity_px for a slug of the catalog, else the own model's
// depz_model_vtable_t.max_disparity_px; 0: none) plus the canvas's right shift, as the
// reference's DepthStage.prepare. Each case: the recording (every frame, no pacing,
// recalibration off, block), the stream disparity, a depth stage on an own model whose output is
// the vectors' ramp over the canvas's columns, the case's disparity_offset_px, and
// filter:reliability enabled, no_match off, the case's range_margin; the first frame's disparity
// against the reference's, bit for bit. The rectification is the closed part's: an open build
// skips the family.
#include <depz/depth.h>
#include <depz/depz.h>
#include <depz/inference.h>

#include <cstring>
#include <string>
#include <vector>

#include "parity.hpp"

namespace fs = std::filesystem;

namespace depz::parity {

namespace {

struct Ramp {
  float base = 0, step = 0;
};

depz_status ramp_infer(void *user, const depz_image_t *left, const depz_image_t *, float *out, int32_t stride) {
  const auto *r = static_cast<const Ramp *>(user);
  for (int32_t y = 0; y < left->height; y++) {
    auto *row = reinterpret_cast<float *>(reinterpret_cast<unsigned char *>(out) + size_t(y) * size_t(stride));
    // np.float32(base) + np.float32(step) * np.arange(w, dtype=np.float32)
    for (int32_t x = 0; x < left->width; x++) row[x] = r->base + r->step * static_cast<float>(x);
  }
  return DEPZ_OK;
}

std::string error_text() {
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  return std::string(depz_status_name(e.code)) + ": " + e.message;
}

}  // namespace

Result run_filters_ceiling(const fs::path &contracts) {
  Result r;
  const json doc = load(contracts / "filters" / "ceiling_vectors.json");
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
  Ramp ramp{doc.at("ramp").at("base").get<float>(), doc.at("ramp").at("step").get<float>()};
  const int32_t in_h = doc.at("input_size").at(0), in_w = doc.at("input_size").at(1);
  for (const json &cs : doc.at("cases")) {
    const std::string name = cs.at("case");
    Check c(r, name);
    const std::string slug = cs.at("slug");
    depz_model_vtable_t mv{};
    mv.struct_size = sizeof mv;
    mv.slug = slug.c_str();
    mv.input_width = in_w;
    mv.input_height = in_h;
    mv.user = &ramp;
    mv.infer = ramp_infer;
    mv.max_disparity_px = cs.at("max_disparity_px").is_null() ? 0.0 : cs.at("max_disparity_px").get<double>();
    depz_inference *inf = nullptr;
    const bool made = depz_inference_create_custom(ctx, &mv, &inf) == DEPZ_OK;
    if (!c.truth("an own model: " + error_text(), made)) continue;
    depz_inference_info_t info{};
    info.struct_size = sizeof info;
    if (c.equal("depz_inference_info", depz_inference_info(inf, &info), DEPZ_OK)) {
      const json &want = cs.at("context").at("disparity_ceiling_px");
      const double shift = cs.at("context").at("disparity_floor_px").get<double>();
      // the stage's ceiling = the inference's max_disparity_px + the shift (0: none)
      c.equal("max_disparity_px (the reference's ceiling less the shift)", info.max_disparity_px,
              want.is_null() ? 0.0 : want.get<double>() - shift);
    }
    depz_stage *depth = nullptr;
    const depz_status st = depz_depth_stage_create(inf, &depth);
    depz_inference_release(inf);
    if (!c.truth("the depth stage: " + error_text(), st == DEPZ_OK)) continue;
    depz_replay_options_t o;
    depz_replay_options_init(&o);
    o.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
    o.pace_playback = DEPZ_SWITCH_OFF;
    depz_source *src = nullptr;
    if (!c.truth("the recording: " + error_text(), depz_source_create_recording(ctx, path.c_str(), &o, &src) == DEPZ_OK)) {
      depz_stage_release(depth);
      continue;
    }
    depz_recal_config_t recal;
    depz_recal_config_init(&recal);
    recal.mode = DEPZ_RECAL_OFF;
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.streams = DEPZ_STREAM_DISPARITY;
    cfg.output_drop_policy = DEPZ_DROP_BLOCK;
    cfg.recalibration = &recal;
    cfg.disparity_offset_px = cs.at("disparity_offset_px").get<int32_t>();
    depz_pipeline *p = nullptr;
    const depz_status created = depz_pipeline_create(src, &depth, 1, &cfg, &p);
    depz_stage_release(depth);
    depz_source_release(src);
    if (!c.truth("the pipeline: " + error_text(), created == DEPZ_OK)) continue;
    const bool set = depz_control_set_number(p, DEPZ_SCOPE_FILTER, "reliability", "enabled", 1) == DEPZ_OK &&
                     depz_control_set_number(p, DEPZ_SCOPE_FILTER, "reliability", "no_match", 0) == DEPZ_OK &&
                     depz_control_set_number(p, DEPZ_SCOPE_FILTER, "reliability", "range_margin",
                                             cs.at("range_margin").get<double>()) == DEPZ_OK;
    if (c.truth("filter:reliability's controls: " + error_text(), set) &&
        c.truth("start: " + error_text(), depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK)) {
      depz_frame *f = nullptr;
      depz_image_t map{};
      map.struct_size = sizeof map;
      bool got = false;
      for (int k = 0; k < 8 && !got; k++) {
        if (depz_pipeline_get(p, 30000, &f) != DEPZ_OK) break;
        got = depz_frame_image(f, DEPZ_IMAGE_DISPARITY, &map) == DEPZ_OK;
        if (!got) {
          depz_frame_release(f);
          f = nullptr;
        }
      }
      if (c.truth("no frame with a disparity: " + error_text(), got)) {
        const json &want = cs.at("disparity");
        const int32_t w = want.at("width"), h = want.at("height");
        if (c.equal("width", map.width, w) && c.equal("height", map.height, h)) {
          const std::vector<uint8_t> bytes = base64(want.at("map").get<std::string>());
          size_t differ = 0, zeros = 0;
          for (int32_t y = 0; y < h; y++) {
            const auto *row =
                reinterpret_cast<const float *>(static_cast<const uint8_t *>(map.data) + size_t(y) * size_t(map.stride_bytes));
            for (int32_t x = 0; x < w; x++) {
              float ref = 0;
              std::memcpy(&ref, bytes.data() + (size_t(y) * size_t(w) + size_t(x)) * 4, 4);
              if (std::memcmp(&row[x], &ref, 4) != 0) differ++;
              if (row[x] == 0.0f) zeros++;
            }
          }
          c.equal("pixels zeroed", zeros, want.at("zeros").get<size_t>());
          c.equal("pixels not the reference's", differ, size_t(0));
        }
      }
      if (f != nullptr) depz_frame_release(f);
      depz_pipeline_stop(p);
    }
    depz_pipeline_release(p);
  }
  depz_context_release(ctx);
  return r;
}

}  // namespace depz::parity
