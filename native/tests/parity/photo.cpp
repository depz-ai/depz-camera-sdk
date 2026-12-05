// SPDX-License-Identifier: Apache-2.0
//
// The family `photo` (contracts/sdk/photo_vectors.json, tools/native/make_photo_vectors.py): the
// pipeline's photo mode (depz_pipeline_request_photo, depz_pipeline_wait_photo, the pipeline
// control photo_mode) as the reference's Pipeline keeps it, on a replay of the contract's
// recording (every frame, no pacing, output_drop_policy block). Each case: photo_mode as given,
// one stage (`probe`: notes the frame number of each frame it processes) or none, before start
// the requests, the control's values set in order and the requests after them; then
// wait_photo, depz_pipeline_get until the end, wait_photo once more. Compared: the photo, the
// frames after it (number, source index, is_snapshot), the frames the stage processed, the
// second wait_photo's answer (the reference's None: DEPZ_E_END_OF_STREAM here). The
// rectification is the closed part's: an open build skips the family.
#include <depz/depz.h>

#include <string>
#include <vector>

#include "parity.hpp"

namespace fs = std::filesystem;

namespace depz::parity {

namespace {

constexpr int32_t kWaitMs = 30000;  // bounds a hang; the reference waits without a limit

struct Probe {
  std::vector<int64_t> processed;
};

json photo_of(depz_status s, depz_frame *f) {
  if (s != DEPZ_OK) return nullptr;
  depz_frame_info_t fi{};
  fi.struct_size = sizeof fi;
  depz_frame_info(f, &fi);
  return {{"frame_number", fi.frame_number}, {"source_frame_idx", fi.source_frame_index}};
}

}  // namespace

Result run_photo(const fs::path &contracts) {
  Result r;
  const json doc = load(contracts / "sdk" / "photo_vectors.json");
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
    const bool staged = cs.at("stage").get<bool>();
    if (staged) {
      depz_stage_vtable_t tv{};
      tv.struct_size = sizeof tv;
      tv.name = "probe";
      tv.streams = DEPZ_STREAM_DEPTH;
      tv.user = &probe;
      tv.process = [](void *u, depz_frame *f) {
        depz_frame_info_t fi{};
        fi.struct_size = sizeof fi;
        depz_frame_info(f, &fi);
        static_cast<Probe *>(u)->processed.push_back(fi.frame_number);
        return static_cast<depz_status>(DEPZ_OK);
      };
      if (!c.equal("stage", depz_stage_create(&tv, &st), DEPZ_OK)) {
        depz_source_release(src);
        continue;
      }
    }
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.output_drop_policy = DEPZ_DROP_BLOCK;
    cfg.streams = DEPZ_STREAM_RECTIFIED | DEPZ_STREAM_DEPTH;
    cfg.photo_mode = cs.at("photo_mode").get<bool>() ? DEPZ_SWITCH_ON : DEPZ_SWITCH_OFF;
    depz_recal_config_t rc;
    depz_recal_config_init(&rc);
    rc.mode = DEPZ_RECAL_OFF;
    cfg.recalibration = &rc;
    depz_pipeline *p = nullptr;
    if (c.equal("pipeline", depz_pipeline_create(src, staged ? &st : nullptr, staged ? 1 : 0, &cfg, &p), DEPZ_OK)) {
      bool ok = true;
      for (int i = 0; i < cs.at("requests").get<int>(); i++)
        ok = c.equal("request_photo", depz_pipeline_request_photo(p), DEPZ_OK) && ok;
      for (const json &v : cs.at("toggles"))
        ok = c.equal("photo_mode", depz_control_set_number(p, DEPZ_SCOPE_PIPELINE, nullptr, "photo_mode",
                                                           v.get<bool>() ? 1.0 : 0.0),
                     DEPZ_OK) &&
             ok;
      for (int i = 0; i < cs.value("requests_after_toggles", 0); i++)
        ok = c.equal("request_photo", depz_pipeline_request_photo(p), DEPZ_OK) && ok;
      if (ok && c.equal("start", depz_pipeline_start(p, nullptr, nullptr), DEPZ_OK)) {
        depz_frame *f = nullptr;
        depz_status s = depz_pipeline_wait_photo(p, kWaitMs, &f);
        if (s != DEPZ_OK)  // the reference's None: the end of the recording
          c.equal("wait_photo", std::string(depz_status_name(s)), std::string("end_of_stream"));
        c.equal("photo", photo_of(s, f).dump(), cs.at("photo").dump());
        depz_frame_release(f);
        json after = json::array();
        while ((s = depz_pipeline_get(p, kWaitMs, &f)) == DEPZ_OK) {
          depz_frame_info_t fi{};
          fi.struct_size = sizeof fi;
          depz_frame_info(f, &fi);
          after.push_back(json::array({fi.frame_number, fi.source_frame_index, fi.is_snapshot != 0}));
          depz_frame_release(f);
        }
        c.equal("end", std::string(depz_status_name(s)), std::string("end_of_stream"));
        c.equal("after", after.dump(), cs.at("after").dump());
        f = nullptr;
        s = depz_pipeline_wait_photo(p, kWaitMs, &f);
        c.equal("again", std::string(depz_status_name(s)), std::string("end_of_stream"));
        c.equal("again: none", photo_of(s, f).dump(), cs.at("again").dump());
        depz_frame_release(f);
        depz_pipeline_stop(p);
        c.equal("processed", staged ? json(probe.processed).dump() : std::string("null"),
                cs.at("processed").dump());
      }
    }
    depz_pipeline_release(p);
    depz_stage_release(st);
    depz_source_release(src);
  }
  depz_context_release(ctx);
  return r;
}

}  // namespace depz::parity
