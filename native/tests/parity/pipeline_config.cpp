// SPDX-License-Identifier: Apache-2.0
//
// The family `pipeline-config` (contracts/sdk/pipeline_config_vectors.json,
// tools/native/make_pipeline_config_vectors.py): what the reference's InferenceRoi and
// PipelineConfig refuse where they are made, depz_pipeline_create refuses with the same error
// (code, message, details) and takes what they take: the region, no_frames_after_s,
// engine_stall_after_s, the config's
// other fields (PipelineConfig's) and the depth stage's options the C config carries
// (DepthStage's), one field per case. Each case: a pipeline on the contract's
// recording (contracts/recording/tiny_stereo.mkv, which carries its calibration) with the
// case's roi, or its no_frames_after_s; {"$float": "nan" | "inf" | "-inf"} is that number.
// Open: the check is libdepz's (src/base/pipeline.cpp). With the closed part the same region
// cases go through the two other doors a region has (the one rule: common/inference_roi.hpp):
// depz_pipeline_set_roi (the depth stage's region, Python DepthStage.set_region) on a pipeline
// that does not run, and depz_calibration_with_canvas (Python Calibration._prepare_canvas) on
// the recording's calibration with a canvas every case's region fits.
#include <depz/depth.h>
#include <depz/depz.h>

#include <cmath>
#include <string>

#include "parity.hpp"

namespace fs = std::filesystem;

namespace depz::parity {

namespace {

double value_of(const json &j) {
  if (j.is_object()) {
    const std::string s = j.at("$float");
    if (s == "nan") return NAN;
    if (s == "inf") return INFINITY;
    if (s == "-inf") return -INFINITY;
    throw std::invalid_argument("not a $float of the vectors: " + s);
  }
  return j.get<double>();
}

json last_error_json(depz_status st) {
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  size_t dn = 0;
  depz_last_error_details(nullptr, 0, &dn);
  std::string details(dn, '\0');
  depz_last_error_details(details.data(), details.size(), &dn);
  return {{"code", depz_status_name(st)},
          {"message", std::string(e.message)},
          {"details", json::parse(details.empty() ? "{}" : details.c_str())}};
}

// depz_pipeline_create with cfg on a fresh source of the recording: the reference's outcome
// (null: taken, else the error).
void create_and_compare(Check &c, depz_context *ctx, const std::string &path, const depz_pipeline_config_t &cfg,
                        const json &want) {
  depz_replay_options_t o;
  depz_replay_options_init(&o);
  depz_source *src = nullptr;
  if (!c.equal("source", depz_source_create_recording(ctx, path.c_str(), &o, &src), DEPZ_OK)) return;
  depz_pipeline *p = nullptr;
  const depz_status st = depz_pipeline_create(src, nullptr, 0, &cfg, &p);
  if (want.is_null()) {
    if (!c.equal("status", std::string(depz_status_name(st)), std::string("ok")))
      c.fail("refused: " + last_error_json(st).dump());
  } else {
    c.equal("error", last_error_json(st).dump(), want.dump());
    c.truth("no pipeline on a refusal", p == nullptr);
  }
  depz_pipeline_release(p);
  depz_source_release(src);
}

#ifdef DEPZ_PARITY_CLOSED
// The outcome of a C call against the reference's (null: taken).
void compare_outcome(Check &c, const std::string &what, depz_status st, const json &want) {
  if (want.is_null()) {
    if (!c.equal(what + " status", std::string(depz_status_name(st)), std::string("ok")))
      c.fail(what + " refused: " + last_error_json(st).dump());
  } else {
    c.equal(what + " error", last_error_json(st).dump(), want.dump());
  }
}
#endif

}  // namespace

Result run_pipeline_config(const fs::path &contracts) {
  Result r;
  const json doc = load(contracts / "sdk" / "pipeline_config_vectors.json");
  depz_context *ctx = nullptr;
  if (depz_context_create(nullptr, &ctx) != DEPZ_OK) {
    r.failed = doc.at("roi").size() + doc.at("no_frames_after_s").size();
    r.failures.push_back("depz_context_create failed");
    return r;
  }
  const std::string path = (contracts / "recording" / "tiny_stereo.mkv").string();
  for (const json &cs : doc.at("roi")) {
    Check c(r, "roi: " + cs.at("case").get<std::string>());
    const json &v = cs.at("roi");
    depz_roi_t roi{};
    roi.struct_size = sizeof roi;
    roi.x = value_of(v.at(0));
    roi.y = value_of(v.at(1));
    roi.w = value_of(v.at(2));
    roi.h = value_of(v.at(3));
    roi.frame_width = v.at(4).get<int32_t>();
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.roi = &roi;
    create_and_compare(c, ctx, path, cfg, cs.at("error"));
#ifdef DEPZ_PARITY_CLOSED
    depz_replay_options_t o;
    depz_replay_options_init(&o);
    depz_source *src = nullptr;
    if (!c.equal("source", depz_source_create_recording(ctx, path.c_str(), &o, &src), DEPZ_OK)) continue;
    // the depth stage's region on a pipeline that does not run (it is kept for its start)
    depz_pipeline *p = nullptr;
    if (c.equal("pipeline", depz_pipeline_create(src, nullptr, 0, nullptr, &p), DEPZ_OK))
      compare_outcome(c, "depz_pipeline_set_roi", depz_pipeline_set_roi(p, &roi), cs.at("error"));
    depz_pipeline_release(p);
    // a calibration's canvas: 1280 x 736 holds every case's region at its density
    depz_calibration *cal = nullptr, *canvas = nullptr;
    if (c.equal("calibration", depz_source_base_calibration(src, &cal), DEPZ_OK)) {
      depz_canvas_options_t co;
      depz_canvas_options_init(&co);
      co.canvas_width = 1280;
      co.canvas_height = 736;
      co.roi = &roi;
      compare_outcome(c, "depz_calibration_with_canvas", depz_calibration_with_canvas(cal, &co, &canvas),
                      cs.at("error"));
    }
    depz_calibration_release(canvas);
    depz_calibration_release(cal);
    depz_source_release(src);
#endif
  }
  for (const json &cs : doc.at("no_frames_after_s")) {
    Check c(r, "no_frames_after_s: " + cs.at("case").get<std::string>());
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.no_frames_after_s = value_of(cs.at("no_frames_after_s"));
    create_and_compare(c, ctx, path, cfg, cs.at("error"));
  }
  for (const json &cs : doc.at("engine_stall_after_s")) {
    Check c(r, "engine_stall_after_s: " + cs.at("case").get<std::string>());
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    // "the default" holds the reference's default (ENGINE_STALL_AFTER_S): the C config's init is it
    if (cs.at("case") == "the default" && cfg.engine_stall_after_s != value_of(cs.at("engine_stall_after_s")))
      c.fail("depz_pipeline_config_init's engine_stall_after_s " + std::to_string(cfg.engine_stall_after_s) +
             " is not the reference's default");
    cfg.engine_stall_after_s = value_of(cs.at("engine_stall_after_s"));
    create_and_compare(c, ctx, path, cfg, cs.at("error"));
  }
  // the config's other fields and the depth stage's options it carries, one field per case
  for (const char *group : {"config", "depth_stage"}) {
    for (const json &cs : doc.at(group)) {
      Check c(r, std::string(group) + ": " + cs.at("case").get<std::string>());
      depz_pipeline_config_t cfg;
      depz_pipeline_config_init(&cfg);
      const std::string field = cs.at("field");
      const json &v = cs.at("value");
      if (field == "streams") cfg.streams = v.get<uint32_t>();
      else if (field == "max_output_queue") cfg.max_output_queue = v.get<int32_t>();
      else if (field == "pipeline_depth") cfg.pipeline_depth = v.get<int32_t>();
      else if (field == "output_drop_policy") cfg.output_drop_policy = v.get<int32_t>();
      else if (field == "photo_mode") cfg.photo_mode = v.get<int32_t>();
      else if (field == "canvas_size") {
        cfg.canvas_height = v.at(0).get<int32_t>();
        cfg.canvas_width = v.at(1).get<int32_t>();
      } else if (field == "mono_eye") cfg.mono_eye = v.get<int32_t>();
      else if (field == "disparity_offset_px") cfg.disparity_offset_px = v.get<int32_t>();
      else {
        c.fail("a field the runner does not know: " + field);
        continue;
      }
      create_and_compare(c, ctx, path, cfg, cs.at("error"));
    }
  }
  // C's None: a negative no_frames_after_s is taken (never reported), as the header says
  {
    Check c(r, "no_frames_after_s: negative is None");
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.no_frames_after_s = -1.0;
    create_and_compare(c, ctx, path, cfg, nullptr);
  }
  {
    Check c(r, "engine_stall_after_s: negative is None");
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.engine_stall_after_s = -1.0;
    create_and_compare(c, ctx, path, cfg, nullptr);
  }
  depz_context_release(ctx);
  return r;
}

}  // namespace depz::parity
