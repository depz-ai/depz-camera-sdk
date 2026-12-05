// SPDX-License-Identifier: Apache-2.0
//
// The family `pipeline-corrections` (contracts/sdk/pipeline_correction_vectors.json,
// tools/native/make_pipeline_correction_vectors.py): the user's calibration and correction on
// a pipeline (depz_pipeline_set_calibration / depz_pipeline_apply_correction; Python:
// Pipeline.set_calibration / apply_correction) as the reference's Pipeline applies them on a
// replay. Each case: the recording (every frame, no pacing, looping with "loop"), the case's
// replay_calibration_mode (default: the pipeline's, "all"), no stage, its steps in order (a
// correction, a calibration from its JSON, a calibration control, a start to the end of the
// recording, frames taken across a loop's wrap, a seek to a frame of the paused replay);
// compared: each step's status (and the failure's message), each frame's pts, intrinsics and
// rectified images, the calibration in force (its JSON, numbers within 1e-9),
// recalibration's status (available, the correction's terms, corrections_applied, storage)
// and its history's length, and with "packet" the first frame's intrinsics and rectified
// images after a start. The calibration is the closed part's: an open build skips the family.
#include <depz/depz.h>

#include <cmath>
#include <limits>
#include <string>

#include "parity.hpp"

namespace fs = std::filesystem;

namespace depz::parity {

namespace {

double num(const json &v) { return v.is_null() ? std::numeric_limits<double>::quiet_NaN() : v.get<double>(); }

// Two JSON documents: the same keys in the same order, the same strings and booleans,
// numbers within 1e-9 (relative to max(1, |want|)).
void compare_json(Check &c, const std::string &where, const json &got, const json &want) {
  if (want.is_number()) {
    if (!c.truth(where + ": a number", got.is_number())) return;
    c.close(where, got.get<double>(), want.get<double>(), 1e-9, true, "calibration json");
    return;
  }
  if (want.is_object()) {
    if (!c.truth(where + ": an object", got.is_object())) return;
    std::vector<std::string> gk, wk;
    for (auto it = got.begin(); it != got.end(); ++it) gk.push_back(it.key());
    for (auto it = want.begin(); it != want.end(); ++it) wk.push_back(it.key());
    std::sort(gk.begin(), gk.end());
    std::sort(wk.begin(), wk.end());
    if (!c.truth(where + ": the same keys", gk == wk)) return;
    for (auto it = want.begin(); it != want.end(); ++it) compare_json(c, where + "." + it.key(), got.at(it.key()), *it);
    return;
  }
  if (want.is_array()) {
    if (!c.truth(where + ": an array", got.is_array())) return;
    if (!c.equal(where + " size", got.size(), want.size())) return;
    for (size_t i = 0; i < want.size(); i++) compare_json(c, where + "[" + std::to_string(i) + "]", got[i], want[i]);
    return;
  }
  c.equal(where, got.dump(), want.dump());
}

std::string text_of(const depz_calibration *cal) {
  size_t needed = 0;
  depz_calibration_to_json(cal, nullptr, 0, &needed);
  std::string buf(needed, '\0');
  if (depz_calibration_to_json(cal, buf.data(), buf.size(), &needed) != DEPZ_OK) return "";
  return buf.c_str();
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

// A frame's intrinsics and rectified images against the vector's (packet, frames).
void compare_frame(Check &c, const std::string &what, const depz_frame *f, const json &want) {
  depz_frame_info_t fi{};
  fi.struct_size = sizeof fi;
  if (c.equal(what + " frame_info", depz_frame_info(f, &fi), DEPZ_OK)) {
    if (want.contains("pts_us")) c.equal(what + " pts_us", fi.pts_us, want.at("pts_us").get<int64_t>());
    const json &k = want.at("intrinsics");
    if (k.is_null()) {
      c.equal(what + " intrinsics: none", fi.has_intrinsics, 0);
    } else if (c.equal(what + " intrinsics: given", fi.has_intrinsics, 1)) {
      c.close(what + " fx", fi.intrinsics_fx, num(k.at("fx")), 1e-9, true);
      c.close(what + " fy", fi.intrinsics_fy, num(k.at("fy")), 1e-9, true);
      c.close(what + " cx", fi.intrinsics_cx, num(k.at("cx")), 1e-9, true);
      c.close(what + " cy", fi.intrinsics_cy, num(k.at("cy")), 1e-9, true);
    }
  }
  compare_image(c, what + " rectified_left", f, DEPZ_IMAGE_RECTIFIED_LEFT, want.at("rectified_left"));
  compare_image(c, what + " rectified_right", f, DEPZ_IMAGE_RECTIFIED_RIGHT, want.at("rectified_right"));
}

// One step; its status against the vector's result (null: success).
void step(Check &c, depz_pipeline *p, const json &cs, const json &st, const json &want, size_t i, bool &started) {
  const std::string op = st.at("op");
  const std::string what = "step " + std::to_string(i) + " (" + op + ")";
  depz_status s = DEPZ_OK;
  if (op == "start") {
    // every packet up to the end of the recording: the worker waits there
    s = depz_pipeline_start(p, nullptr, nullptr);
    started = s == DEPZ_OK;
    while (s == DEPZ_OK) {
      depz_frame *f = nullptr;
      s = depz_pipeline_get(p, 30000, &f);
      depz_frame_release(f);
    }
    if (s == DEPZ_E_END_OF_STREAM) s = DEPZ_OK;
  } else if (op == "frames") {
    if (!started) {
      s = depz_pipeline_start(p, nullptr, nullptr);
      started = s == DEPZ_OK;
    }
    const json &frames = cs.at("frames");
    if (s == DEPZ_OK && c.equal(what + " count", frames.size(), st.at("count").get<size_t>())) {
      for (size_t k = 0; k < frames.size() && s == DEPZ_OK; k++) {
        depz_frame *f = nullptr;
        s = depz_pipeline_get(p, 30000, &f);
        if (s == DEPZ_OK) compare_frame(c, "frame " + std::to_string(k), f, frames[k]);
        depz_frame_release(f);
      }
    }
  } else if (op == "seek_frame") {
    // the calibration in force at that frame, whatever the worker did before
    s = depz_control_set_text(p, DEPZ_SCOPE_PIPELINE, nullptr, "output_drop_policy", "drop_oldest");
    if (s == DEPZ_OK) s = depz_replay_pause(p);
    if (s == DEPZ_OK) s = depz_replay_seek_frame(p, st.at("frame").get<int64_t>());
  } else if (op == "apply_correction") {
    const json &t = st.at("correction");
    s = depz_pipeline_apply_correction(p, num(t[0]), num(t[1]), num(t[2]), num(t[3]));
  } else if (op == "set_calibration") {
    depz_calibration *cal = nullptr;
    s = depz_calibration_from_json(st.at("calibration").dump().c_str(), &cal);
    if (s == DEPZ_OK) s = depz_pipeline_set_calibration(p, cal);
    depz_calibration_release(cal);
  } else if (op == "control") {
    s = depz_control_set_number(p, DEPZ_SCOPE_CALIBRATION, nullptr, st.at("name").get<std::string>().c_str(),
                                st.at("value").get<double>());
  } else {
    c.fail(what + ": an unknown step");
    return;
  }
  if (want.is_null()) {
    c.equal(what, std::string(depz_status_name(s)), std::string("ok"));
    return;
  }
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  c.equal(what + " status", std::string(depz_status_name(s)), want.at("code").get<std::string>());
  c.equal(what + " message", std::string(e.message), want.at("message").get<std::string>());
}

}  // namespace

Result run_pipeline_corrections(const fs::path &contracts) {
  Result r;
  const json doc = load(contracts / "sdk" / "pipeline_correction_vectors.json");
#ifndef DEPZ_PARITY_CLOSED
  if (true) {
    r.skipped = doc.at("cases").size();
    r.skipped_why = "the calibration is the closed part's: not in this build";
    return r;
  }
#endif
  depz_context *ctx = nullptr;
  if (depz_context_create(nullptr, &ctx) != DEPZ_OK) {
    r.failed = doc.at("cases").size();
    r.failures.push_back("depz_context_create failed");
    return r;
  }
  for (const json &cs : doc.at("cases")) {
    Check c(r, cs.at("case").get<std::string>());
    const std::string path =
        (contracts / "recording" / cs.value("recording", std::string("tiny_stereo.mkv"))).string();
    depz_replay_options_t o;
    depz_replay_options_init(&o);
    o.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
    o.pace_playback = DEPZ_SWITCH_OFF;
    o.loop = cs.value("loop", false) ? DEPZ_SWITCH_ON : DEPZ_SWITCH_OFF;
    depz_source *src = nullptr;
    if (!c.equal("source", depz_source_create_recording(ctx, path.c_str(), &o, &src), DEPZ_OK)) continue;
    depz_recal_config_t rc;
    depz_recal_config_init(&rc);
    rc.mode = cs.value("recalibration_mode", std::string("off")) == "manual" ? DEPZ_RECAL_MANUAL : DEPZ_RECAL_OFF;
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.output_drop_policy =
        cs.value("output_drop_policy", std::string("block")) == "drop_oldest" ? DEPZ_DROP_OLDEST : DEPZ_DROP_BLOCK;
    cfg.streams = DEPZ_STREAM_RECTIFIED;
    cfg.recalibration = &rc;
    depz_pipeline *p = nullptr;
    const std::string mode = cs.value("replay_calibration_mode", std::string());
    if (c.equal("pipeline", depz_pipeline_create(src, nullptr, 0, &cfg, &p), DEPZ_OK) &&
        (mode.empty() ||
         c.equal("replay_calibration_mode",
                 depz_control_set_text(p, DEPZ_SCOPE_PIPELINE, nullptr, "replay_calibration_mode", mode.c_str()),
                 DEPZ_OK))) {
      const json &steps = cs.at("steps");
      bool started = false;
      for (size_t i = 0; i < steps.size(); i++) step(c, p, cs, steps[i], cs.at("results")[i], i, started);
      depz_calibration *cal = nullptr;
      if (c.equal("calibration", depz_pipeline_calibration(p, &cal), DEPZ_OK)) {
        const json got = json::parse(text_of(cal), nullptr, false);
        compare_json(c, "calibration", got, cs.at("calibration"));
      }
      depz_calibration_release(cal);
      const json &rw = cs.at("recalibration");
      depz_recal_status_t rs{};
      rs.struct_size = sizeof rs;
      if (c.equal("recal_status", depz_recal_status(p, &rs), DEPZ_OK)) {
        c.equal("recal available", rs.available != 0, rw.at("available").get<bool>());
        const json &k = rw.at("correction");
        c.close("correction pitch", rs.correction_pitch, k.at("pitch"), 1e-12);
        c.close("correction roll", rs.correction_roll, k.at("roll"), 1e-12);
        c.close("correction yaw", rs.correction_yaw, k.at("yaw"), 1e-12);
        c.close("correction ty", rs.correction_ty, k.at("ty"), 1e-12);
        c.equal("corrections_applied", rs.corrections_applied, rw.at("corrections_applied").get<int64_t>());
        c.equal("storage", std::string(rs.storage), rw.at("storage").get<std::string>());
      }
      depz_recal_history *h = nullptr;
      size_t n = 0;
      if (c.equal("history", depz_recal_history_get(p, 0.0, &h), DEPZ_OK) &&
          c.equal("history count", depz_recal_history_count(h, &n), DEPZ_OK))
        c.equal("history length", n, rw.at("history").get<size_t>());
      depz_recal_history_release(h);
      if (cs.contains("packet")) {
        const json &pk = cs.at("packet");
        depz_frame *f = nullptr;
        if (c.equal("start", depz_pipeline_start(p, nullptr, nullptr), DEPZ_OK) &&
            c.equal("get", depz_pipeline_get(p, 30000, &f), DEPZ_OK))
          compare_frame(c, "packet", f, pk);
        depz_frame_release(f);
      }
      depz_pipeline_stop(p);
    }
    depz_pipeline_release(p);
    depz_source_release(src);
  }
  depz_context_release(ctx);
  return r;
}

}  // namespace depz::parity
