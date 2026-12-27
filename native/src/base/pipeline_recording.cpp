// SPDX-License-Identifier: Apache-2.0
//
// A pipeline's recording: depz_recording_* (c_api.md section 9a). Python:
// RecordingController and DepthPipeline._start_recording / _capture_still.
// The pipeline is the only writer: the camera record, the calibration in force,
// the controls, the frame timing and the counters come from the source.
//
// Who feeds the recorder: a source with a thread of its own (a realtime replay)
// gives it every frame it reads, before drop-to-latest (its fan-out); the
// others are fed by the worker, one frame per frame it takes.
#include <depz/depz.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <thread>

#include "base/objects.hpp"
#include "base/pipeline_recording.hpp"
#include "cameras/camera_specs.hpp"
#include "common/abi.hpp"
#include "geometry/calibration.hpp"
#include "recording/recorder.hpp"
#include "recording/replay.hpp"
#include "sources/camera_capture.hpp"

using depz::detail::fail;
using depz::detail::guarded;
namespace rec = depz::recording;

namespace {

std::string upper(std::string s) {  // Python: str.upper() of a fourcc (ASCII)
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return s;
}

rec::ojson correction_json(const std::optional<std::array<double, 4>> &c) {
  if (!c) return nullptr;
  rec::ojson out = rec::ojson::object();
  for (size_t k = 0; k < rec::kCorrectionKeys.size(); k++) out[std::string(rec::kCorrectionKeys[k])] = (*c)[k];
  return out;
}

rec::ojson calibration_json(const depz::geometry::Calibration *c) {
  if (c == nullptr) return nullptr;
  return rec::ojson::parse(c->to_json());  // Python: Calibration._to_dict()
}

// A live camera's camera.json (Python: CameraInfo.to_dict() with the recalibration's
// stored_correction, DepthPipeline._camera_record).
rec::ojson live_camera_record(depz_pipeline *p, depz_source &s) {
  const depz_camera &c = *s.camera.get();
  rec::ojson out = rec::ojson::object();
  out["serial"] = c.serial;
  out["name"] = c.name;
  rec::ojson fields;
  if (c.base && c.base->record) fields = rec::ojson::parse(c.base->record->recording_fields_json());
  for (auto k : {"firmware", "calibration_number", "calibration_scheme", "calibration_crc", "calibration_source"})
    out[k] = fields.is_object() && fields.contains(k) ? fields[k] : rec::ojson(nullptr);
  out["base_calibration"] = calibration_json(s.camera_base().get());
  out["stored_correction"] =
      correction_json(p->recal_session ? p->recal_session->stored_correction() : std::nullopt);
  return out;
}

// The camera.json of the recording: a live camera's record, a replay's own record,
// else one of the source's identity and the pipeline's base calibration (nothing known
// of its firmware or storage).
rec::ojson camera_record(depz_pipeline *p, depz_source &s) {
  if (s.kind == depz_source::Kind::camera && s.camera) return live_camera_record(p, s);
  if (s.replay && s.replay->camera_record()) return *s.replay->camera_record();
  rec::ojson out = rec::ojson::object();
  out["serial"] = std::string(s.info.serial);
  out["name"] = std::string(s.info.name);
  for (auto k : {"firmware", "calibration_number", "calibration_scheme", "calibration_crc", "calibration_source"})
    out[k] = nullptr;
  out["base_calibration"] = calibration_json(depz::detail::pipeline_base_calibration(p).get());
  out["stored_correction"] = nullptr;
  return out;
}

// A calibration packet of cal (Python: DepthPipeline._calibration_packet): the whole
// calibration (the corrected one, the calibration controls applied), its correction
// against the source's (none: not known): the pipeline's own while it has a calibration
// of its own in force, else a replay's in force (_sync_calibration_to_source adopts the
// source's _active_correction).
rec::ojson calibration_packet_of(depz_pipeline *p, const depz::geometry::Calibration &cal, const char *cause) {
  std::optional<std::array<double, 4>> correction;
  {
    std::lock_guard<std::mutex> lock(p->calmu);
    correction = p->correction;
  }
  return rec::ojson{{"cause", cause}, {"calibration", calibration_json(&cal)}, {"correction", correction_json(correction)}};
}

// A calibration packet of the calibration in force now.
std::optional<rec::ojson> pipeline_calibration_packet(depz_pipeline *p, const char *cause) {
  const std::shared_ptr<const depz::geometry::Calibration> cal = depz::detail::pipeline_calibration(p);
  if (!cal) return std::nullopt;  // none known: the recorder's default (the record's base)
  return calibration_packet_of(p, *cal, cause);
}

// The first calibration packet: the calibration in force now (cause start).
std::optional<rec::ojson> calibration_packet(depz_pipeline *p, depz_source &s) {
  if (s.kind == depz_source::Kind::camera) return pipeline_calibration_packet(p, "start");
  if (!s.replay) return std::nullopt;
  const rec::Replay &r = *s.replay;
  // The pipeline's own calibration (Python: _calibration_packet("start") of
  // active_calibration). While it is the base, or a replay's packet adopted whole, and no
  // control of the calibration was set: the JSON it was read from, as the reference's
  // _to_dict() gives it back (exact).
  bool as_read = false;
  int64_t idx = -1;
  std::optional<std::array<double, 4>> correction;
  {
    std::lock_guard<std::mutex> lock(p->calmu);
    correction = p->correction;
    if (p->cal_controls.empty()) {
      if (p->in_force == nullptr) {
        as_read = true;  // the base
      } else if (p->in_force == p->adopted_whole) {
        as_read = true;
        idx = p->adopted_index;
      }
    }
  }
  if (!as_read) return pipeline_calibration_packet(p, "start");
  rec::ojson cal;
  if (idx >= 0) {
    cal = r.calibration_history()[static_cast<size_t>(idx)].second.value("calibration", rec::ojson());
  } else if (r.camera_record()) {
    cal = r.camera_record()->value("base_calibration", rec::ojson());
  }
  if (!cal.is_object()) return pipeline_calibration_packet(p, "start");
  return rec::ojson{{"cause", "start"}, {"calibration", cal}, {"correction", correction_json(correction)}};
}

rec::RecFrame rec_frame(const depz_frame &f) {
  rec::RecFrame r;
  r.payload.assign(f.payload.begin(), f.payload.end());
  r.pts_us = f.info.pts_us;
  r.sequence = f.source_sequence;
  r.timing = f.timing_full;
  r.device = f.device;
  r.record = f.record;
  return r;
}

rec::RecFrame rec_frame(const rec::ReplayFrame &f) {
  rec::RecFrame r;
  r.payload = f.payload;
  r.pts_us = f.pts_us;
  r.sequence = f.sequence;
  r.timing = f.timing;
  r.device = f.device;
  r.record = f.record;
  return r;
}

// Python: RecordingController._feed (under rmu).
void feed_locked(depz_pipeline *p, rec::RecFrame frame) {
  if (!p->recorder || !p->recorder->is_running() || p->recorder->is_paused()) return;
  if (p->still && p->still->load() != 0) return;  // the single frame was taken
  p->recorder->feed(std::move(frame));
  if (p->still) p->still->store(1);
}

depz_status fill_result(depz_recording_result_t &v, const rec::RecordingResult &r) {
  v.struct_size = sizeof v;
  if (depz_status bad = depz::detail::copy_text(v.path, r.path, "path")) return bad;
  v.frames = r.frames;
  v.bytes = r.bytes;
  v.duration_s = r.duration_s;
  v.dropped = r.dropped;
  v.width = r.width;
  v.height = r.height;
  if (depz_status bad = depz::detail::copy_text(v.capture_mode, r.capture_mode, "capture_mode")) return bad;
  v.has_error = r.error ? 1 : 0;
  depz::detail::copy_message(v.error, r.error.value_or(""));
  return DEPZ_OK;
}

depz_status running(depz_pipeline *p) {
  std::lock_guard<std::mutex> lock(p->mutex);
  if (p->state != depz_pipeline::State::running)
    return fail(DEPZ_E_INVALID_STATE, "the pipeline does not run (depz_pipeline_start first)");
  return DEPZ_OK;
}

// The recorder's options for a replay: what the file says of itself.
void replay_options(depz_pipeline *p, depz_source &src, rec::RecorderOptions &o) {
  rec::Replay &r = *src.replay;
  std::tie(o.width, o.height) = r.stream_size();  // the payloads' size
  o.camera = camera_record(p, src);
  rec::Replay *rp = &r;
  o.t0_host = [rp] { return std::optional<int64_t>(rp->t0_monotonic_ns()); };
  o.t0_utc = [rp] { return std::optional<int64_t>(rp->t0_utc_ns()); };
  o.capture_mode = r.mode_slug();
  o.clock_domain = r.clock_domain();
  o.initial_calibration = calibration_packet(p, src);
  o.controls = [rp] { return rp->recorded_camera_controls(); };
  o.stats = [rp] {
    const auto c = rp->counts();
    return std::array<int64_t, 3>{c[0], 0, c[2]};
  };
  o.source_fourcc = r.fourcc();
}

// The recorder's options for a live camera (RecordingController.start on a
// CameraSource). The capture may be reopened while it records (Pipeline.reset_camera_source,
// Windows' retry): a new CameraCapture each time, so the providers ask the source for
// whichever is open (never a CameraCapture*: it would dangle), pts_us and the counters go
// on, and the source gives its fan-out to each new capture (open_camera). The size, the
// mode and the format are the same device's after a reopen: taken once, as the reference.
void camera_options(depz_pipeline *p, depz_source &src, rec::RecorderOptions &o) {
  depz_source *sp = &src;
  {
    std::lock_guard<std::mutex> lock(src.capture_mu);
    const depz::sources::CameraCapture &cap = *src.capture;
    // the payloads' size: what the camera streams (capture_size), not the delivered eyes
    o.width = cap.capture_width();
    o.height = cap.capture_height();
    o.source_fourcc = upper(cap.fourcc());
  }
  o.camera = camera_record(p, src);
  o.t0_host = [sp] { return sp->capture_t0_monotonic_ns(); };
  o.t0_utc = [sp] { return sp->capture_t0_utc_ns(); };
  o.capture_mode = src.mode ? src.mode->slug : "";
  o.clock_domain = src.info.clock_domain;
  o.initial_calibration = calibration_packet(p, src);
  o.controls = [sp] { return depz::base::camera_controls_snapshot(*sp); };
  o.stats = [sp] { return sp->capture_recording_stats(); };
}

// The recorder's options for a program's own source that gives its bytes
// (RecordingController.start on a FrameSource): the payloads at the size the source
// says (its capture_size is None), its fourcc and anchors, the pipeline's calibration;
// no controls, no capture mode, counters all 0 (FrameSource.stats()).
void own_options(depz_pipeline *p, depz_source &src, rec::RecorderOptions &o) {
  depz_source *sp = &src;
  o.width = src.info.width;
  o.height = src.info.height;
  o.source_fourcc = src.own_fourcc;
  o.camera = camera_record(p, src);
  o.t0_host = [sp] { return sp->own_t0_monotonic_ns(); };
  o.t0_utc = [sp] { return sp->own_t0_utc_ns(); };
  o.clock_domain = src.info.clock_domain;
  o.initial_calibration = pipeline_calibration_packet(p, "start");
  o.stats = [] { return std::array<int64_t, 3>{0, 0, 0}; };
}

depz_status start(depz_pipeline *p, const char *path, const std::optional<rec::ojson> &controls) {
  if (depz_status s = running(p)) return s;
  depz_source &src = *p->source.get();
  // what is recorded is the camera's own bytes, which a program's source gives only
  // when it says so (the vtable's payload)
  const bool own = src.kind == depz_source::Kind::custom;
  if (own && !src.own_payload)
    return fail(DEPZ_E_UNAVAILABLE, "the source gives no camera bytes to record (a program's own source)");
  if (own && src.own_fourcc != "MJPG" && src.own_fourcc != "YUYV")
    return fail(DEPZ_E_UNAVAILABLE, "the source's payload is in a format a recording does not keep (MJPG, YUYV)",
                "{\"fourcc\": " + depz::detail::json_string(src.own_fourcc) + "}");
  if (own && !src.own_t0)  // its pts_us = 0 on the host clock: the file's T0_HOST_NS
    return fail(DEPZ_E_UNAVAILABLE, "the source gives no clock anchor to record (the vtable's t0)",
                R"({"missing": "t0"})");
  const bool live = src.kind == depz_source::Kind::camera;
  if (live ? !src.capture || !src.capture->is_open() : !own && !src.replay)
    return fail(DEPZ_E_INVALID_STATE, "pipeline.start() must be called first");
  {
    std::lock_guard<std::mutex> lock(p->rmu);
    if (p->recorder) {
      if (p->recorder->is_running()) return fail(DEPZ_E_INVALID_STATE, "recording already in progress");
      p->recorder->stop();  // a crashed recording nobody stopped: closed out first
      p->recorder.reset();
    }
  }
  rec::RecorderOptions o;
  o.path = path;
  if (live)
    camera_options(p, src, o);
  else if (own)
    own_options(p, src, o);
  else
    replay_options(p, src, o);
  o.pipeline = [p] {  // Python: DepthPipeline._recorded_pipeline_settings
    rec::ojson out = rec::ojson::object();
    const int32_t eye = p->recorded_mono_eye.load();
    if (eye >= 0) out["mono_eye"] = eye == DEPZ_EYE_RIGHT ? "right" : "left";
    return out;
  };
  // Python: DepthPipeline._recalibration_record, for any source (a replay's runs off from
  // the start: no track). Without the closed part: no recalibration, no track.
  if (p->recal_session) {
    o.recalibration = [p]() -> std::optional<std::pair<rec::ojson, rec::ojson>> {
      const auto got = p->recal_session->recording_record();
      if (!got) return std::nullopt;
      return std::make_pair(rec::ojson::parse(got->first), rec::ojson::parse(got->second));
    };
  }
  o.initial_controls = controls;
  if (p->recorder_options) p->recorder_options(o);
  auto recorder = std::make_unique<rec::Recorder>(std::move(o));
  recorder->start();
  {
    std::lock_guard<std::mutex> lock(p->rmu);
    p->recorder = std::move(recorder);
  }
  // Published first, then the fan-out: before it neither thread feeds, after it one
  // does. A live camera's pump and a realtime replay's feed every frame they read.
  bool fans_out = false;
  if (live) {
    src.set_capture_fanout([p](const rec::RecFrame &f) {
      std::lock_guard<std::mutex> lock(p->rmu);
      feed_locked(p, f);
    });
    fans_out = true;
  } else if (src.replay) {
    fans_out = src.set_replay_recorder([p](const rec::ReplayFrame &f) {
      std::lock_guard<std::mutex> lock(p->rmu);
      feed_locked(p, rec_frame(f));
    });
  } else {  // a program's own source: fed by the worker, its bytes asked from now on
    src.set_own_recording(true);
  }
  std::lock_guard<std::mutex> lock(p->rmu);
  p->fans_out = fans_out;
  return DEPZ_OK;
}

// Python: RecordingController.stop. Throws DepzError invalid_state when none.
rec::RecordingResult stop(depz_pipeline *p) {
  // The fan-out first, without rmu (the pump holds its slot lock while it feeds).
  if (p->source->replay) p->source->set_replay_recorder({});
  if (p->source->kind == depz_source::Kind::camera) p->source->set_capture_fanout({});
  if (p->source->kind == depz_source::Kind::custom) p->source->set_own_recording(false);
  std::unique_ptr<rec::Recorder> r;
  {
    std::lock_guard<std::mutex> lock(p->rmu);
    r = std::move(p->recorder);
    p->fans_out = false;
  }
  if (!r) throw depz::detail::DepzError(DEPZ_E_INVALID_STATE, "not recording");
  return r->stop();
}

}  // namespace

namespace depz::base {

std::shared_ptr<const depz::geometry::Calibration> take_frame(depz_pipeline *p, const depz_frame &f) {
  std::lock_guard<std::mutex> lock(p->rmu);
  if (p->recorder && !p->fans_out && f.has_payload) feed_locked(p, rec_frame(f));
  if (f.payload_status != DEPZ_OK) {
    // A program's source gave no bytes for this frame: not recorded; the recording stops
    // with that failure (the reference's writer error), and last_error tells it.
    if (p->recorder) p->recorder->fail(f.payload_status, f.payload_message);
    std::lock_guard<std::mutex> elock(p->emu);
    p->last = StoredError{f.payload_status, "DepzError: " + f.payload_message, f.payload_details};
  }
  std::shared_ptr<const depz::geometry::Calibration> cal = depz::detail::pipeline_calibration(p);
  if (cal != p->taken_cal) {
    // The frame at last_pts_us was rectified before the change; a replay adopts an entry
    // for frames at pts >= its own, and Matroska keeps milliseconds: one millisecond later
    // is the first frame after it.
    p->taken_cal = cal;
    p->taken_cal_from_us = p->last_pts_us + 1000;
  }
  p->last_pts_us = f.info.pts_us;
  return cal;
}

void seeked(depz_pipeline *p, int64_t pts_us) {
  std::lock_guard<std::mutex> lock(p->rmu);
  p->last_pts_us = pts_us;
}

void calibration_changed(depz_pipeline *p, const char *cause, const std::optional<rec::ojson> &event) {
  std::lock_guard<std::mutex> lock(p->rmu);
  if (!p->recorder || !p->recorder->is_running()) return;  // nothing recorded
  const std::shared_ptr<const depz::geometry::Calibration> cal = depz::detail::pipeline_calibration(p);
  if (!cal) return;
  rec::ojson packet = calibration_packet_of(p, *cal, cause);
  if (event) packet["event"] = *event;
  // Announced after the worker took a frame that already has it (the change landed
  // between the frame's grab and this call): in force from that frame on.
  const int64_t pts_us = cal == p->taken_cal ? p->taken_cal_from_us : p->last_pts_us + 1000;
  p->recorder->write_calibration(packet, pts_us);
}

void note_recorded_pipeline(depz_pipeline *p) {
  std::lock_guard<std::mutex> lock(p->rmu);
  if (p->recorder && p->recorder->is_running()) p->recorder->note_pipeline();
}

void follow_recorded_pipeline(depz_pipeline *p, const depz_frame &frame) {
  if (!frame.epoch || p->mono_eye_pinned) return;
  const rec::ojson &recorded = frame.epoch->pipeline;
  int32_t eye = -1;
  if (recorded.is_object()) {
    const auto it = recorded.find("mono_eye");
    if (it != recorded.end() && it->is_string()) {
      const std::string v = it->get<std::string>();
      if (v == "left") eye = DEPZ_EYE_LEFT;
      else if (v == "right") eye = DEPZ_EYE_RIGHT;
    }
  }
  if (eye == p->seen_recorded_mono_eye) return;
  p->seen_recorded_mono_eye = eye;
  p->followed_mono_eye = eye;
  // the build takes it when a mono model runs on a stereo source (recorded_mono_eye >= 0
  // once built; the first build, on the first frame, takes it anyway)
  if (eye >= 0 && p->recorded_mono_eye.load() >= 0 && eye != p->recorded_mono_eye.load()) p->canvas_dirty = true;
}

void stop_recording_at_pipeline_stop(depz_pipeline *p) {
  bool active = false;
  {
    std::lock_guard<std::mutex> lock(p->rmu);
    active = p->recorder != nullptr;
  }
  if (!active) return;
  try {
    stop(p);
  } catch (...) {
  }
}

}  // namespace depz::base

extern "C" {

DEPZ_API depz_status depz_recording_start(depz_pipeline *p, const char *path, const depz_recording_options_t *opt) {
  return guarded([&]() -> depz_status {
    if (p == nullptr) return depz::detail::null_argument("p");
    if (path == nullptr || *path == '\0') return depz::detail::null_argument("path");
    if (opt != nullptr && opt->struct_size < sizeof(uint32_t))
      return fail(DEPZ_E_UNSUPPORTED_VERSION, "opt->struct_size is not set (depz_recording_options_init)");
    const depz_recording_options_t o = depz::detail::read_in(opt, depz_recording_options_init);
    std::optional<rec::ojson> controls;
    if (o.camera_controls_json != nullptr) {
      try {
        controls = rec::ojson::parse(o.camera_controls_json);
      } catch (const rec::ojson::exception &) {
        return fail(DEPZ_E_INVALID_ARGUMENT, "camera_controls_json is not JSON");
      }
      if (!controls->is_object()) return fail(DEPZ_E_INVALID_ARGUMENT, "camera_controls_json is not an object");
    }
    return start(p, path, controls);
  });
}

DEPZ_API depz_status depz_recording_stop(depz_pipeline *p, depz_recording_result_t *out) {
  return guarded([&]() -> depz_status {
    if (p == nullptr) return depz::detail::null_argument("p");
    if (out != nullptr)
      if (depz_status bad = depz::detail::check_out(out)) return bad;
    const rec::RecordingResult r = stop(p);
    if (out != nullptr) {
      depz_recording_result_t v{};
      if (depz_status bad = fill_result(v, r)) return bad;
      depz::detail::write_out(out, v);
    }
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_recording_pause(depz_pipeline *p) {
  return guarded([&]() -> depz_status {
    if (p == nullptr) return depz::detail::null_argument("p");
    std::lock_guard<std::mutex> lock(p->rmu);
    if (p->recorder) p->recorder->pause();  // nothing recorded: nothing to do (the reference)
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_recording_resume(depz_pipeline *p) {
  return guarded([&]() -> depz_status {
    if (p == nullptr) return depz::detail::null_argument("p");
    std::lock_guard<std::mutex> lock(p->rmu);
    if (p->recorder) p->recorder->resume();
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_recording_status(depz_pipeline *p, depz_recording_status_t *out) {
  return guarded([&]() -> depz_status {
    if (p == nullptr) return depz::detail::null_argument("p");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    depz_recording_status_t v{};
    v.struct_size = sizeof v;
    {
      std::lock_guard<std::mutex> lock(p->rmu);
      if (p->recorder) {  // idle: all zero, path ""
        const rec::RecordingStatus s = p->recorder->status();
        v.is_recording = s.is_recording ? 1 : 0;
        if (depz_status bad = depz::detail::copy_text(v.path, s.path, "path")) return bad;
        v.frames_written = s.frames_written;
        v.bytes_written = s.bytes_written;
        v.dropped = s.dropped;
        v.duration_s = s.duration_s;
        v.is_paused = s.is_paused ? 1 : 0;
        v.width = s.width;
        v.height = s.height;
        if (depz_status bad = depz::detail::copy_text(v.capture_mode, s.capture_mode, "capture_mode")) return bad;
        v.has_error = s.error ? 1 : 0;
        depz::detail::copy_message(v.error, s.error.value_or(""));
      }
    }
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_recording_capture_still(depz_pipeline *p, const char *path, int32_t timeout_ms,
                                                  depz_recording_result_t *out) {
  return guarded([&]() -> depz_status {
    if (p == nullptr) return depz::detail::null_argument("p");
    if (path == nullptr || *path == '\0') return depz::detail::null_argument("path");
    if (timeout_ms < -1) return fail(DEPZ_E_INVALID_ARGUMENT, "timeout_ms is -1 (no limit) or a time");
    if (out != nullptr)
      if (depz_status bad = depz::detail::check_out(out)) return bad;
    auto taken = std::make_shared<std::atomic<int>>(0);
    {
      std::lock_guard<std::mutex> lock(p->rmu);
      if (p->recorder && p->recorder->is_running()) return fail(DEPZ_E_INVALID_STATE, "recording already in progress");
      p->still = taken;
    }
    // taken off at every end, an exception of start or stop too (the reference's finally): left
    // set, the next recording would keep one frame only
    struct Disarm {
      depz_pipeline *p;
      ~Disarm() {
        std::lock_guard<std::mutex> lock(p->rmu);
        p->still.reset();
      }
    } disarm{p};
    depz_status s = start(p, path, std::nullopt);
    if (s == DEPZ_OK) {
      const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
      // until the frame is taken, the time is up, or no frame can come: the
      // worker ended or the source is at its end
      auto no_frame_can_come = [p] {
        std::lock_guard<std::mutex> lock(p->qmu);
        return p->worker_done || p->at_eof;
      };
      while (taken->load() == 0 && (timeout_ms < 0 || std::chrono::steady_clock::now() < until) &&
             !no_frame_can_come())
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
      rec::RecordingResult r = stop(p);  // no frame in time: the file is finished empty (frames 0)
      if (out != nullptr) {
        depz_recording_result_t v{};
        if (depz_status bad = fill_result(v, r))
          s = bad;
        else
          depz::detail::write_out(out, v);
      }
    }
    return s;
  });
}

DEPZ_API depz_status depz_source_recording_tracks_json(const depz_source *s, char *buf, size_t cap,
                                                       size_t *needed) {
  return guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (!s->replay) return fail(DEPZ_E_INVALID_ARGUMENT, "the source is not a recording");
    if (!s->replay->is_open()) return depz::detail::write_text("{}", buf, cap, needed);  // the reference's {}
    return depz::detail::write_text(rec::recording_json(s->replay->tracks_json()), buf, cap, needed);
  });
}

}  // extern "C"

namespace {

// A recording source's packet in force of a track (Replay::recorded_*), as JSON text
// (inside the caller's guard).
template <class F>
depz_status recorded_json(const depz_source *s, char *buf, size_t cap, size_t *needed, F &&of) {
  if (s == nullptr) return depz::detail::null_argument("s");
  if (!s->replay) return fail(DEPZ_E_INVALID_ARGUMENT, "the source is not a recording");
  return depz::detail::write_text(rec::recording_json(of(*s->replay)), buf, cap, needed);
}

}  // namespace

extern "C" {

DEPZ_API depz_status depz_source_recorded_camera_controls_json(const depz_source *s, char *buf, size_t cap,
                                                               size_t *needed) {
  return guarded([&]() -> depz_status {
    return recorded_json(s, buf, cap, needed, [](const rec::Replay &r) { return r.recorded_camera_controls(); });
  });
}

DEPZ_API depz_status depz_source_recorded_pipeline_json(const depz_source *s, char *buf, size_t cap,
                                                        size_t *needed) {
  return guarded([&]() -> depz_status {
    return recorded_json(s, buf, cap, needed, [](const rec::Replay &r) { return r.recorded_pipeline(); });
  });
}

DEPZ_API depz_status depz_source_embedded_camera_json(const depz_source *s, char *buf, size_t cap,
                                                      size_t *needed) {
  return guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (!s->replay) return fail(DEPZ_E_INVALID_ARGUMENT, "the source is not a recording");
    const auto &cam = s->replay->camera_record();
    return depz::detail::write_text(cam ? rec::recording_json(*cam) : std::string("null"), buf, cap, needed);
  });
}

}  // extern "C"
