// SPDX-License-Identifier: Apache-2.0
//
// The pipeline: a source and its stages, run by the pipeline's own worker
// thread (c_api.md section 5). depz_pipeline_start opens the source and
// prepares the stages on the caller's thread, then starts the worker; the
// worker grabs, runs the stages, feeds a recording and puts each frame in the
// output queue (max_output_queue, DEPZ_DROP_OLDEST or DEPZ_DROP_BLOCK; not named: the source's);
// depz_pipeline_get takes them out. depz_pipeline_stop ends the worker, the
// recording and the source. Python: DepthPipeline's worker loop.
#include <depz/depz.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <memory>
#include <limits>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <system_error>
#include <thread>

#include <nlohmann/json.hpp>
#include <opencv2/imgproc.hpp>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include "base/awake_clock.hpp"
#include "base/canvas.hpp"
#include "base/in_flight.hpp"
#include "base/take_time.hpp"
#include "common/stage_geometry.hpp"
#include "base/objects.hpp"
#include "geometry/calibration.hpp"
#include "base/pipeline_recording.hpp"
#include "common/abi.hpp"
#include "common/beside.hpp"
#include "common/c_number.hpp"
#include "common/closed.hpp"
#include "common/log.hpp"
#include "common/pin_library.hpp"
#include "common/progress.hpp"
#include "common/inference_roi.hpp"
#include "recording/recorder.hpp"
#include "recording/replay.hpp"
#include "common/thread_name.hpp"
#include "sources/camera_capture.hpp"

using depz::detail::fail;
using depz::detail::guarded;

namespace {

// The end of an adoption of the source's calibration (p->adopting): the canvas is built on
// it, or its build failed.
struct EndAdoption {
  depz_pipeline *p;
  ~EndAdoption() {
    std::lock_guard<std::mutex> lock(p->calmu);
    p->adopting.reset();
  }
};

constexpr int32_t kGrabSliceMs = 100;     // the worker looks at stop this often
// With frames in flight the worker waits this long for the source and as long for the oldest one's run,
// in turn: a finished frame goes out at once, not after the next one came (Python: _RESULT_WAIT_S).
constexpr int32_t kResultWaitMs = 1;
constexpr int32_t kEofPollMs = 50;        // at the end of a finite source: looks again this often
// A stage's run that has not finished for this many times the measured time of a run (or the
// config's engine_stall_after_s if longer) ends the worker with engine_stalled (Python:
// ENGINE_STALL_LATENCY_FACTOR, _RUN_TIME_EMA: the weight of a run's time in the measured time).
constexpr double kEngineStallLatencyFactor = 20;
constexpr double kRunTimeEma = 0.2;

// The type a stage's failure has in last_error's "<Type>: <message>" (pipeline.md rule 8): a
// C stage's failure is the reference's DepzError; a binding's stage names its language's
// exception in the details' "exception_type" (depz_stage_vtable_t.process), which is taken
// out of the details.
std::string stage_failure_type(StoredError &e) {
  nlohmann::json d = nlohmann::json::parse(e.details, nullptr, false);
  if (!d.is_object()) return "DepzError";
  const auto it = d.find("exception_type");
  if (it == d.end() || !it->is_string() || it->get<std::string>().empty()) return "DepzError";
  std::string type = it->get<std::string>();
  d.erase(it);
  e.details = d.dump();
  return type;
}

int64_t now_ns() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

void roi_init(depz_roi_t *r) {
  *r = depz_roi_t{};
  r->struct_size = sizeof *r;
  r->w = r->h = 1.0;
}

// The reference's InferenceRoi rule (common/inference_roi.hpp), no details.
depz_status check_roi(const depz_roi_t &r) {
  if (const auto m = depz::roi::refusal(r.x, r.y, r.w, r.h, r.frame_width))
    return fail(DEPZ_E_INVALID_ARGUMENT, m->c_str());
  return DEPZ_OK;
}

// The reference's PipelineConfig: no_frames_after_s "positive or None"; in C a negative value
// is None (never reported), so 0 (-0.0 too) and NaN are what is refused. Vectors:
// contracts/sdk/pipeline_config_vectors.json "no_frames_after_s".
depz_status check_no_frames_after_s(double s) {
  if (s < 0 || s > 0) return DEPZ_OK;
  return fail(DEPZ_E_INVALID_ARGUMENT, "no_frames_after_s must be a positive number of seconds or None");
}
// engine_stall_after_s the same way (its group in pipeline_config_vectors.json).
depz_status check_engine_stall_after_s(double s) {
  if (s < 0 || s > 0) return DEPZ_OK;
  return fail(DEPZ_E_INVALID_ARGUMENT, "engine_stall_after_s must be a positive number of seconds or None");
}

void set_last(depz_pipeline *p, StoredError e) {
  std::lock_guard<std::mutex> lock(p->emu);
  p->last = std::move(e);
}

// The metrics as they are now (under mmu). source_drops: the source's own drop count.
depz_pipeline_metrics_t live_metrics(const depz_pipeline *, const PipelineMetrics &m, int64_t source_drops,
                                     int64_t now) {
  depz_pipeline_metrics_t v{};
  v.struct_size = sizeof v;
  const double now_s = static_cast<double>(now) / 1e9;  // now_ns()'s clock: the steady clock
  v.camera_fps = m.camera_rate.rate(now_s);
  v.inference_fps = m.inference_rate.rate(now_s);
  v.camera_drops = source_drops - m.camera_drops_base;
  v.output_drops = m.output_drops;
  v.camera_drops_per_s = m.camera_drops_rate.rate(now_s);
  v.output_drops_per_s = m.output_drops_rate.rate(now_s);
  v.decode_p50_us = m.decode_us.percentile(0.5);
  v.rectify_p50_us = m.rectify_us.percentile(0.5);
  v.inference_p50_us = m.stages_us.percentile(0.5);
  v.inference_p95_us = m.stages_us.percentile(0.95);
  v.postprocess_p50_us = m.postprocess_us.percentile(0.5);  // an asynchronous stage's finish
  v.worker_loop_p50_us = m.loop_us.percentile(0.5);
  v.worker_loop_p95_us = m.loop_us.percentile(0.95);
  // the frames in flight after the worker's last step (Python: set_inflight(len(_inflight)))
  v.inference_in_flight = m.in_flight;
  return v;
}

// The metrics follow the replay's pause, as the reference's worker does each turn
// (pipeline.py _worker_loop_inner: set_frozen(source.is_paused), reset() on the
// paused -> playing edge): pausing keeps the values of that moment (no decay while
// paused), playing again starts every counter, rate and timing from zero. Whoever sees
// the change first makes it (the worker each turn, depz_replay_pause / resume at once,
// a reader); the pause is read under mmu, so a stale look cannot freeze a fresh start.
// Not on a seek (the reference's neither). A source that is not a replay never pauses.
// The reference's MetricsCollector.reset (under mmu): every counter, rate and timing from zero.
// The marks of what the source counted stay where they are (only what it counts from now on is
// noted), its drop count restarts here; the frames in flight stay as they are (the reference's
// reset leaves inference_in_flight).
void reset_metrics(PipelineMetrics &m, const std::optional<std::array<int64_t, 3>> &counted) {
  const int64_t grabbed = std::max(m.source_grabbed, counted ? (*counted)[0] : 0);
  const int64_t dropped = std::max(m.source_dropped, counted ? (*counted)[1] : 0);
  const int32_t in_flight = m.in_flight;
  m = PipelineMetrics{};
  m.in_flight = in_flight;
  m.source_grabbed = grabbed;
  m.source_dropped = dropped;
  m.camera_drops_base = counted ? (*counted)[1] : 0;
}

void sync_paused(depz_pipeline *p, int64_t now) {
  depz::recording::Replay *r = p->source->replay.get();
  if (r == nullptr) return;
  const auto counted = p->source->counts();
  std::lock_guard<std::mutex> lock(p->mmu);
  PipelineMetrics &m = p->metrics;
  const bool paused = r->is_paused();
  if (paused == m.frozen) return;
  if (paused) {
    m.snapshot = live_metrics(p, m, counted ? (*counted)[1] : 0, now);
    m.frozen = true;
    return;
  }
  // reset(): a new play session. The marks of what the source counted stay where they are
  // (only what it counts from now on is noted), its drop count restarts here.
  reset_metrics(m, counted);
}

// What the source counted since the worker last looked (a replay's frames read
// and dropped by drop-to-latest): camera_fps counts every frame the source read,
// camera_drops_per_s the frames it dropped (the reference's pump counters).
void note_source_counts(depz_pipeline *p, int64_t now) {
  sync_paused(p, now);
  const auto counted = p->source->counts();
  if (!counted) return;
  const auto c = *counted;
  std::lock_guard<std::mutex> lock(p->mmu);
  PipelineMetrics &m = p->metrics;
  if (c[0] > m.source_grabbed) m.camera_rate.tick(c[0] - m.source_grabbed);
  m.source_grabbed = std::max(m.source_grabbed, c[0]);
  if (c[1] > m.source_dropped) m.camera_drops_rate.tick(c[1] - m.source_dropped);
  m.source_dropped = std::max(m.source_dropped, c[1]);
}

// depz_pipeline_info's canvas_intrinsics: the canvas's, as built.
void publish_intrinsics(depz_pipeline *p) {
  std::lock_guard<std::mutex> lock(p->mmu);
  p->has_intrinsics = p->canvas->has_intrinsics();
  const depz_stage_geometry_t &g = p->canvas->geometry();
  p->depth_px_m = g.is_stereo != 0 && std::isfinite(g.fx) && std::isfinite(g.baseline_m) ? g.fx * g.baseline_m : 0.0;
  p->intrinsics = p->canvas->intrinsics();
  p->canvas_width = p->canvas->geometry().canvas_width;
  p->canvas_height = p->canvas->geometry().canvas_height;
  p->canvas_from = p->canvas->source();
  p->canvas_cal = p->canvas->prepared();
}

// The frame's region (Python: FramePacket.roi = CanvasLayout.roi): the part of the
// rectified frame the canvas's valid area covers, as fractions, when the canvas is a
// region's (depz_pipeline_set_roi changes it between frames); else none.
void note_region(depz_frame &f, const depz_stage_geometry_t &g) {
  f.info.has_roi = g.has_layout && g.layout_frame_w > 0 && g.layout_frame_h > 0 ? 1 : 0;
  if (f.info.has_roi == 0) return;
  f.info.roi_x = static_cast<double>(g.layout_frame_x) / g.layout_frame_w;
  f.info.roi_y = static_cast<double>(g.layout_frame_y) / g.layout_frame_h;
  f.info.roi_w = static_cast<double>(g.layout_valid_w) / g.layout_frame_w;
  f.info.roi_h = static_cast<double>(g.layout_valid_h) / g.layout_frame_h;
}

// The engine a stage names in its info ("": none).
std::string engine_of(depz_stage &st) {
  size_t needed = 0;
  depz_stage_info(&st, nullptr, 0, &needed);
  std::string text(needed, '\0');
  if (needed == 0 || depz_stage_info(&st, text.data(), text.size(), &needed) != DEPZ_OK) return "";
  const nlohmann::json j = nlohmann::json::parse(text.c_str(), nullptr, false);
  return j.is_object() && j.contains("engine") && j.at("engine").is_string() ? j.at("engine").get<std::string>()
                                                                            : std::string();
}

// PipelineInfo's model fields: the depth stage's (Python: DepthStage._pipeline_info, from its
// Stage.info JSON: model, model_label, variant, engine, input_size [h, w]); the first stage that names a model.
struct ModelFields {
  std::string model, model_label, variant, engine;
  int32_t input_w = 0, input_h = 0;
};
ModelFields model_fields(depz_pipeline *p) {
  ModelFields m;
  for (const auto &st : p->stages) {
    size_t needed = 0;
    depz_stage_info(st.get(), nullptr, 0, &needed);
    if (needed == 0) continue;
    std::string text(needed, '\0');
    if (depz_stage_info(st.get(), text.data(), text.size(), &needed) != DEPZ_OK) continue;
    const nlohmann::json j = nlohmann::json::parse(text.c_str(), nullptr, false);
    if (!j.is_object() || !j.contains("model") || !j.at("model").is_string()) continue;
    auto text_of = [&](const char *k) {
      return j.contains(k) && j.at(k).is_string() ? j.at(k).get<std::string>() : std::string();
    };
    m.model = text_of("model");
    m.model_label = text_of("model_label");
    m.variant = text_of("variant");
    m.engine = text_of("engine");
    if (j.contains("input_size") && j.at("input_size").is_array() && j.at("input_size").size() == 2) {
      m.input_h = j.at("input_size").at(0).get<int32_t>();
      m.input_w = j.at("input_size").at(1).get<int32_t>();
    }
    break;
  }
  return m;
}

// PipelineInfo's depth stage fields beyond its info JSON (Python: DepthStage._pipeline_info):
// the first stage that gives them, as model_fields; none without such a stage.
std::optional<depz::controls::Scopes::PipelineFields> pipeline_fields(depz_pipeline *p) {
  for (const auto &st : p->stages) {
    depz::controls::Scopes::PipelineFields f;
    if (st->scopes != nullptr && st->scopes->pipeline_fields(f)) return f;
  }
  return std::nullopt;
}

// The source's eyes as the pipeline sees them before its canvas is built: the open source's
// info; before the open, what is known without opening it (the reference's FrameSource.is_mono
// at the pipeline's making: a recording's calibration, a camera's mode and base calibration; a
// program's own source: its calibration once taken, else two eyes). Under p->mutex (start
// opens the source under it).
bool source_has_two_eyes(const depz_source &s) {
  if (s.is_open) return s.info.is_stereo != 0;
  if (s.replay) return !s.replay->is_mono();
  if (s.mode) return s.camera_stereo();
  std::lock_guard<std::mutex> own(s.own_mu);
  return !s.own_cal_active || s.own_cal_active->is_stereo();
}

// PipelineInfo.mono_eye_applies (the reference's DepthStage._mono_model_on_stereo): an SDK
// stage runs a mono model (it asks for one eye) on a source with two eyes; on a one-eye source
// mono_eye is ignored. What the last canvas build found; before the first build, the stages'
// requests and the source's eyes as known then.
bool mono_eye_applies(depz_pipeline *p) {
  if (const int32_t built = p->built_mono_eye_applies.load(); built >= 0) return built == 1;
  bool one_eye_stage = false;
  for (const auto &ref : p->stages) {
    const depz_stage &st = *ref.get();
    if (st.scopes == nullptr || st.vt.requested_canvas == nullptr) continue;
    depz_canvas_request_t r{};
    r.struct_size = sizeof r;
    int32_t wanted = 0;
    if (st.vt.requested_canvas(st.vt.user, &r, &wanted) == DEPZ_OK && wanted != 0 && r.eyes == DEPZ_CANVAS_EYE_LEFT)
      one_eye_stage = true;
  }
  return one_eye_stage && source_has_two_eyes(*p->source.get());
}

// PipelineInfo.input_size before the first canvas is built (the reference's _canvas_size): a
// stage's request, else the configuration's canvas size, else one eye as the open source
// delivers it, else (the source not open yet) the active calibration's image size. Under
// p->mutex; false when none of them is known (a program's own source without a calibration).
bool canvas_size_before_build(depz_pipeline *p, int32_t &w, int32_t &h) {
  for (const auto &ref : p->stages) {
    const depz_stage &st = *ref.get();
    if (st.vt.requested_canvas == nullptr) continue;
    depz_canvas_request_t r{};
    r.struct_size = sizeof r;
    int32_t wanted = 0;
    const depz_status s = depz::detail::call_extension(
        "stage.requested_canvas", [&] { return st.vt.requested_canvas(st.vt.user, &r, &wanted); });
    if (s == DEPZ_OK && wanted != 0 && r.width > 0 && r.height > 0) {
      w = r.width;
      h = r.height;
      return true;
    }
  }
  if (p->config.canvas_width > 0 && p->config.canvas_height > 0) {
    w = p->config.canvas_width;
    h = p->config.canvas_height;
    return true;
  }
  const depz_source &s = *p->source.get();
  if (s.is_open && s.info.width > 0 && s.info.height > 0) {
    w = s.info.is_stereo != 0 ? s.info.width / 2 : s.info.width;
    h = s.info.height;
    return true;
  }
  if (const auto c = depz::detail::pipeline_active_calibration(p)) {
    const auto size = c->image_size();
    w = size[0];
    h = size[1];
    return w > 0 && h > 0;
  }
  return false;
}

// Recalibration reports misalignment in pixels of the canvas the stages get
// (_publish_model_geometry): after every build of the canvas.
void publish_model_geometry(depz_pipeline *p) {
  if (!p->recal_session) return;
  if (const auto f = p->canvas->model_focal()) p->recal_session->set_model_geometry(*f);
}

// Every stage's prepare with the canvas's geometry (pipeline.md rule 2).
depz_status prepare_stages(depz_pipeline *p) {
  const depz_stage_geometry_t &g = p->canvas->geometry();
  for (auto &st : p->stages) {
    if (st->vt.prepare == nullptr) continue;
    const depz_status s =
        depz::detail::call_extension("stage.prepare", [&] { return st->vt.prepare(st->vt.user, &g); });
    if (s != DEPZ_OK) return s;
  }
  return DEPZ_OK;
}

// _rebuild_calibration_geometry: the canvas again from cal and what depends on it (the
// published intrinsics and model geometry, the stages' prepare when their geometry
// changed). Under ctlmu (the caller's), the frames in flight already dropped or finished.
// The frame path's (a new calibration at a frame) and depz::base::rebuild_geometry's (a
// calibration control, a correction, set_calibration: rebuilt before the call returns, as
// the reference's command handlers do).
// A canvas was built and the stages prepared for it: what it was built with (the values a
// failed rebuild puts back, build_canvas_locked) and what PipelineInfo.mono_eye_applies says.
void note_built(depz_pipeline *p) {
  p->built_mono_eye_applies = p->recorded_mono_eye.load() >= 0 ? 1 : 0;
  p->has_built_stage_controls = true;
  p->built_mono_eye = p->config.mono_eye;  // the build's: a replay's followed eye included
  p->built_disparity_offset_px = p->config.disparity_offset_px;
}

depz_status build_canvas_once(depz_pipeline *p, std::shared_ptr<const depz::geometry::Calibration> cal) {
  p->canvas_dirty = false;
  // Another calibration object (a replay's packet, recalibration's restored correction):
  // the canvas again; the stages are prepared again only when what they get changed (the
  // reference's epoch of the same calibration: no rebuild).
  const depz_stage_geometry_t before = p->canvas->geometry();
  const int32_t mono_eye_before = p->recorded_mono_eye.load();
  p->canvas->build(p, std::move(cal));
  p->built_mono_eye_applies = p->recorded_mono_eye.load() >= 0 ? 1 : 0;
  publish_intrinsics(p);
  // a recorded setting changed (_change_stage: note_pipeline)
  if (p->recorded_mono_eye.load() != mono_eye_before) depz::base::note_recorded_pipeline(p);
  publish_model_geometry(p);
  if (!depz::detail::same_geometry(before, p->canvas->geometry())) {
    if (const depz_status ps = prepare_stages(p); ps != DEPZ_OK) {
      p->canvas_dirty = true;  // the next frame prepares them again
      return ps;
    }
  }
  return DEPZ_OK;
}

// build_canvas_once, and the reference's _change_stage undo: a build with other values of the
// depth stage's canvas-shaping controls (mono_eye, disparity_offset_px: a set, a replay's
// recorded eye) that fails - the canvas refuses them, or a stage's prepare refuses the new
// geometry - puts the values the canvas in force was built with back and builds it again; the
// failure is still this build's (the frame is dropped with it). A replay's recorded eye that
// was refused is not followed again until the recording's eye changes (_last_recorded_pipeline).
depz_status build_canvas_locked(depz_pipeline *p, std::shared_ptr<const depz::geometry::Calibration> cal) {
  const std::shared_ptr<const depz::geometry::Calibration> asked = cal;
  const depz_status s = guarded([&] { return build_canvas_once(p, std::move(cal)); });
  if (s == DEPZ_OK) {
    note_built(p);
    return DEPZ_OK;
  }
  const bool eye_changed = p->config.mono_eye != p->built_mono_eye ||
                           (!p->mono_eye_pinned && p->followed_mono_eye >= 0 &&
                            p->followed_mono_eye != static_cast<int32_t>(p->built_mono_eye));
  if (!p->has_built_stage_controls ||
      (!eye_changed && p->config.disparity_offset_px == p->built_disparity_offset_px))
    return s;
  const StoredError failed = StoredError::of_thread(s);
  p->config.mono_eye = p->built_mono_eye;
  p->config.disparity_offset_px = p->built_disparity_offset_px;
  if (p->followed_mono_eye >= 0) p->followed_mono_eye = static_cast<int32_t>(p->built_mono_eye);
  if (guarded([&] { return build_canvas_once(p, asked); }) != DEPZ_OK)
    p->canvas_dirty = true;  // not even the canvas in force: the next frame tries again
  return failed.raise();
}

// Runs the commands waiting (on the worker, between two frames). True when one of them
// dropped the queue (a seek): the frame the worker holds is from before it.
bool run_commands(depz_pipeline *p) {
  bool dropped = false;
  const depz::base::RunningCommands between(p);
  while (true) {
    std::shared_ptr<depz_pipeline::Command> c;
    {
      std::lock_guard<std::mutex> lock(p->qmu);
      // a stop: the commands still queued are withdrawn (their callers get "not running"),
      // a caller that queues one after another cannot keep the worker from ending
      if (p->commands.empty() || p->stopping.load()) return dropped;
      c = p->commands.front();
      p->commands.pop_front();
    }
    StoredError result;
    try {
      c->run();
    } catch (const depz::detail::DepzError &e) {
      result = StoredError{static_cast<depz_status>(e.code()), e.what(), e.details()};
    } catch (const std::exception &e) {
      result = StoredError{DEPZ_E_INTERNAL, e.what(), "{}"};
    }
    dropped = dropped || c->drops_queue;
    std::lock_guard<std::mutex> lock(p->qmu);
    c->result = std::move(result);
    c->done = true;
    p->qcv.notify_all();
  }
}

// The worker: until stop or a failure of the source. At the end of a finite
// source it stays (the reference's worker keeps running: is_running holds, and a
// seek or a step brings frames again); get gives DEPZ_E_END_OF_STREAM meanwhile.
namespace L = depz::detail::loggers;

// A worker's record (the pipeline's logger).
void plog(const depz_pipeline *p, depz_log_level level, const std::string &msg) {
  depz::detail::log(p->source->ctx.get(), level, L::pipeline, msg);
}

// A lens model that turns back inside the image is told once, at the pipeline's start (the
// reference's calibrations tell it whenever they are made; a calibration made here has no
// context, so no log handler). A mono pinhole one: nothing, as there.
void note_folded_lens(const depz_pipeline *p, const depz::geometry::Calibration &cal) {
  const double reach = cal.distortion_reach();
  const bool wide_angle = cal.supports_view();
  if (!(reach < 1.0) || (!wide_angle && !cal.is_stereo())) return;
  char percent[16];
  std::snprintf(percent, sizeof percent, "%.0f", 100.0 * reach);
  if (wide_angle)
    depz::detail::log(p->source->ctx.get(), DEPZ_LOG_INFO, L::wide_angle,
                      std::string("the calibration's lens model turns back inside the image (at ") + percent +
                          " % of the way to its edge): the picture is wrong near there");
  else
    depz::detail::log(p->source->ctx.get(), DEPZ_LOG_WARNING, L::opencv_basic,
                      std::string("the calibration's distortion turns back inside the image (at ") + percent +
                          " % of the way to its edge): the rectification's camera matrices are chosen without it");
}

constexpr int64_t kInFlightBudgetMs = 2000;  // _INFLIGHT_DRAIN_BUDGET_S: one deadline for all

// A frame in flight that is a photo's snapshot is counted for other threads (under qmu).
void count_snapshot(depz_pipeline *p, const depz_pipeline::InFlight &e, int32_t delta) {
  if (e.frame->info.is_snapshot == 0) return;
  std::lock_guard<std::mutex> lock(p->qmu);
  p->snapshots_in_flight += delta;
}

// A frame thrown away unread (under qmu): when it was the photo asked for, the next frame is it
// (Python: _ask_photo_again) - depz_pipeline_wait_photo waits for one.
void ask_photo_again(depz_pipeline *p, const depz_frame &dropped) {
  if (dropped.info.is_snapshot != 0 && p->config.photo_mode == DEPZ_SWITCH_ON) p->photo_pending = true;
}

// The oldest frame in flight is dropped unread.
depz_pipeline::InFlight drop_front(depz_pipeline *p) {
  depz_pipeline::InFlight e = std::move(p->in_flight.front());
  p->in_flight.pop_front();
  count_snapshot(p, e, -1);
  std::lock_guard<std::mutex> lock(p->qmu);
  ask_photo_again(p, *e.frame.get());
  return e;
}

void set_in_flight_metric(depz_pipeline *p) {
  std::lock_guard<std::mutex> lock(p->mmu);
  p->metrics.in_flight = static_cast<int32_t>(p->in_flight.size());
}

std::string seconds_1(double s);

// The worker's end (stopped): the runs of the frames in flight cancelled, oldest first (those
// that cannot be interrupted run on), then each waited for, at most kStopRunsDrainS in all (the
// frames themselves are dropped).
void drain_runs_at_stop(depz_pipeline *p) {
  bool any = false;
  for (auto &e : p->in_flight)
    if (e.pending) {
      e.pending->cancel();
      any = true;
    }
  if (!any) return;
  const int64_t deadline = now_ns() + static_cast<int64_t>(depz_pipeline::kStopRunsDrainS * 1e9);
  for (auto &e : p->in_flight) {
    // a stalled run (engine_stalled) and the runs behind it on its engine: not waited for
    if (e.stalled) return;
    if (!e.pending || !e.pending->waited_at_stop()) continue;
    const int64_t left_ms = (deadline - now_ns()) / 1'000'000;
    if (left_ms <= 0 || !e.pending->wait(left_ms)) {
      plog(p, DEPZ_LOG_WARNING,
           "a stage's run did not end within " + seconds_1(depz_pipeline::kStopRunsDrainS) +
               "s of the stop - left to its engine");
      return;
    }
  }
}

// The worker's state between its steps (Python: the worker's _stage_error, THROTTLE,
// _first_packet_logged) and the steps the frames in flight share with it.
struct Worker {
  enum class Out { ok, stopped, seeked, stalled };
  explicit Worker(depz_pipeline *pipeline) : p(pipeline) {}
  depz_pipeline *p;
  bool first_logged = false;
  int64_t stage_log_ns = 0, stage_log_skipped = 0;  // the reference's THROTTLE: a line per 10 s
  bool stage_error = false;  // last_error is a stage's failure (the reference's _stage_error)
  // The measured time of a stage's run (seconds, smoothed; < 0: none), the warmup's until a
  // frame's run has finished (Python: _run_time_s, _run_measured).
  double run_time_s = -1;
  bool run_measured = false;
  // Python: _awake_ns, the clock of InFlight::pending_ns and of the stall's wait.
  depz::base::AwakeClock awake;
  int64_t awake_ns() { return awake.read(now_ns()); }
  // An engine that stopped answering (Out::stalled): the worker's end.
  StoredError stall;
  // When the next picture is taken while the engine is busy (docs/architecture/fresh-depth-frame.md).
  depz::base::TakeTime take;
  int64_t take_now() const { return p->take_clock ? p->take_clock() : now_ns(); }

  // How many ms the worker leaves the source alone; 0: it takes a picture now - a run is free, the
  // engine's times are not known, or the next frame does not go to an engine.
  int64_t hold_ms() {
    const uint32_t wanted = p->streams.load();
    size_t stage = 0;  // the first asynchronous one the frame goes to
    while (stage < p->stages.size() &&
           (p->stages[stage].get()->async == nullptr || (p->stages[stage].get()->vt.streams & wanted) == 0))
      stage++;
    if (stage == p->stages.size()) return 0;
    {
      std::lock_guard<std::mutex> lock(p->qmu);
      if (p->config.photo_mode == DEPZ_SWITCH_ON) return 0;  // previews go on; a photo is of when it was asked for
    }
    const int64_t now = take_now();
    int64_t began = now;  // of the run that ends first (one not begun yet begins now)
    int32_t busy = 0;
    for (auto &e : p->in_flight) {
      if (e.stage != stage || !e.pending || e.pending->done()) continue;
      busy++;
      if (const int64_t b = e.pending->run_times().began_ns; b != 0) began = std::min(began, b);
    }
    if (busy < p->stages[stage].get()->async->parallel_runs()) return 0;
    return std::max<int64_t>(0, take.wait_ns(now, began) / 1'000'000);
  }

  // Python: Pipeline._measure_run.
  void measure_run(double seconds) {
    if (!run_measured) {
      run_time_s = seconds;
      run_measured = true;
    } else {
      run_time_s += kRunTimeEma * (seconds - run_time_s);
    }
  }

  // Python: Pipeline._engine_stall_limit_s; < 0: never.
  double stall_limit_s() const {
    const double floor = p->config.engine_stall_after_s;
    if (floor < 0) return -1;
    return run_time_s >= 0 ? std::max(floor, kEngineStallLatencyFactor * run_time_s) : floor;
  }

  // Python: Pipeline._check_engine_stall (pipeline.md rule 9): the oldest frame in flight
  // waits on a stage's run for longer than the limit - its engine has stopped answering.
  // Out::stalled with `stall` (details stage, engine, seconds, limit_s); the run is marked
  // stalled: the worker's end cancels it and never waits for it.
  Out check_stall() {
    if (p->in_flight.empty()) return Out::ok;
    depz_pipeline::InFlight &e = p->in_flight.front();
    const double limit = stall_limit_s();
    if (!e.pending || limit < 0 || e.pending->done()) return Out::ok;
    const double waited = static_cast<double>(awake_ns() - e.pending_ns) / 1e9;
    if (waited < limit) return Out::ok;
    depz_stage &st = *p->stages[e.stage].get();
    const std::string engine = engine_of(st);
    e.stalled = true;
    const std::string who = engine.empty() ? st.name : engine;
    const auto round1 = [](double v) { return depz::cnum::printf_double("%.1f", v); };
    stall = StoredError{DEPZ_E_ENGINE_STALLED,
                        "the " + who + " engine has not finished a run in " + depz::cnum::printf_double("%.0f", waited) +
                            " s (limit " + depz::cnum::printf_double("%.0f", limit) +
                            " s): the pipeline stopped; stop it and start again",
                        "{\"stage\": " + depz::detail::json_string(st.name) + ", \"engine\": " +
                            (engine.empty() ? std::string("null") : depz::detail::json_string(engine)) +
                            ", \"seconds\": " + round1(waited) + ", \"limit_s\": " + round1(limit) + "}"};
    plog(p, DEPZ_LOG_ERROR,
         "stage " + st.name + ": its engine " + (engine.empty() ? std::string("None") : engine) +
             " has not finished a run in " + round1(waited) + " s (limit " + round1(limit) + " s): the pipeline stops");
    return Out::stalled;
  }

  // An engine that gave up on its own run (its own deadline: DEPZ_E_ENGINE_STALLED from the
  // stage): the worker ends the same way, not a dropped frame (Python: _stage_failed re-raises).
  bool gave_up(depz_status s) {
    if (s != DEPZ_E_ENGINE_STALLED) return false;
    stall = StoredError::of_thread(s);
    return true;
  }

  // pipeline.md rule 8 (_stage_failed): the frame is dropped, the pipeline goes on;
  // aborted (the stop path) quietly, else last_error "<Type>: <message>" (a C stage's
  // failure is the reference's DepzError) until a frame gets through its stages.
  void stage_failed(const depz_stage &st, depz_status s) {
    if (s == DEPZ_E_ABORTED) return;
    StoredError e = StoredError::of_thread(s);
    const std::string message = e.message;
    e.message = stage_failure_type(e) + ": " + e.message;
    set_last(p, std::move(e));
    stage_error = true;
    const int64_t now = now_ns();
    if (stage_log_ns == 0 || now - stage_log_ns >= 10'000'000'000LL) {
      plog(p, DEPZ_LOG_ERROR,
           "stage " + st.name + " failed - frame dropped: " + depz_status_name(s) + ": " + message +
               (stage_log_skipped ? " (repeated " + std::to_string(stage_log_skipped) + " more times)" : ""));
      stage_log_ns = now;
      stage_log_skipped = 0;
    } else {
      stage_log_skipped++;
    }
  }

  // _run_stages: the stages from `start` on, in order, until one gives a pending (the
  // rest run when it is finished) or all are done. False: one failed (the frame is
  // dropped). Under ctlmu.
  bool run_stages(depz_pipeline::InFlight &e, size_t start) {
    for (size_t i = start; i < p->stages.size(); i++) {
      depz_stage &st = *p->stages[i].get();
      // Pull (the reference's _stage_on): a stage runs when a stream it adds is wanted; one
      // that adds none is never called. A failing stage drops only this frame (R10-6).
      if ((st.vt.streams & e.frame->wanted) == 0) continue;
      std::unique_ptr<depz::base::StagePending> pending;
      const depz_status s =
          st.async != nullptr
              ? depz::detail::call_extension("stage.process", [&] { return st.async->submit(e.frame.get(), &pending); })
              : depz::detail::call_extension("stage.process", [&] { return st.vt.process(st.vt.user, e.frame.get()); });
      if (s != DEPZ_OK) {
        if (!gave_up(s)) stage_failed(st, s);
        return false;
      }
      if (pending) {
        e.pending = std::move(pending);
        e.stage = i;
        e.pending_ns = awake_ns();
        return true;
      }
    }
    e.pending.reset();
    e.stage = p->stages.size();
    if (stage_error) {  // a frame went through again
      stage_error = false;
      std::lock_guard<std::mutex> lock(p->emu);
      if (p->last.code != DEPZ_E_NO_FRAMES) p->last = StoredError{};
    }
    return true;
  }

  // _push_packet: the output queue by the drop policy. seeked: a seek ran while waiting for
  // room (the frame and the frames in flight are from before it: dropped).
  // inferred: it counts in inference_fps (a frame out of the stages; every frame without stages).
  // A command served while a frame waits for room (a view change) may finish later frames: they go
  // out behind the waiting one, not from within the command, which would wait for room that only
  // its caller may make. A seek or a stop drops them with it.
  Out push_out(depz::detail::Ref<depz_frame> f, bool inferred) {
    if (p->pushing) {
      p->behind.push_back({std::move(f), inferred});
      return Out::ok;
    }
    struct Pushing {
      depz_pipeline *p;
      explicit Pushing(depz_pipeline *pipeline) : p(pipeline) { p->pushing = true; }
      ~Pushing() {
        p->behind.clear();
        p->pushing = false;
      }
    } const pushing(p);
    Out out = put_out(std::move(f), inferred);
    while (out == Out::ok && !p->behind.empty()) {
      depz_pipeline::Finished next = std::move(p->behind.front());
      p->behind.pop_front();
      out = put_out(std::move(next.frame), next.inferred);
    }
    return out;
  }

  Out put_out(depz::detail::Ref<depz_frame> f, bool inferred) {
    f->canvas_cal.reset();  // the stages' only
    f->sealed = true;
    int64_t dropped = 0;
    {
      std::unique_lock<std::mutex> lock(p->qmu);
      const auto cap = static_cast<size_t>(std::max<int32_t>(1, p->config.max_output_queue));
      if (p->config.output_drop_policy == DEPZ_DROP_BLOCK) {
        // A command (a seek of the consumer's) is run while waiting for room; the policy is a
        // live control: a switch to drop_oldest ends the wait.
        bool seeked = false;
        while (true) {
          p->qcv.wait(lock, [&] {
            return p->queue.size() < cap || p->stopping.load() || !p->commands.empty() ||
                   p->config.output_drop_policy != DEPZ_DROP_BLOCK;
          });
          if (p->stopping.load() || p->commands.empty()) break;
          lock.unlock();
          seeked = run_commands(p) || seeked;
          lock.lock();
          if (seeked) break;
        }
        if (p->stopping.load()) return Out::stopped;
        if (seeked) return Out::seeked;
      }
      while (p->queue.size() >= cap) {  // drop_oldest (or switched to it while waiting)
        p->queue.pop_front();
        dropped++;  // every packet dropped from the queue counts (R10-5)
      }
      p->queue.push_back(std::move(f));
      p->qcv.notify_all();
    }
    if (!first_logged) {
      first_logged = true;
      plog(p, DEPZ_LOG_INFO,
           "STEP ok: first-frame: ms_after_start=" + std::to_string((now_ns() - p->started_ns) / 1'000'000));
    }
    std::lock_guard<std::mutex> lock(p->mmu);
    if (inferred) p->metrics.inference_rate.tick();
    for (int64_t i = 0; i < dropped; i++) {
      p->metrics.output_drops++;
      p->metrics.output_drops_rate.tick();
    }
    return Out::ok;
  }

  // _drain_completed: the frames whose stages are done, in frame order, finished and put out.
  Out drain_completed() {
    while (!p->in_flight.empty()) {
      depz_pipeline::InFlight &e = p->in_flight.front();
      if (e.pending) {
        if (!e.pending->done()) return Out::ok;
        const int64_t t_done = now_ns();
        bool ok;
        {
          std::lock_guard<std::mutex> controls_lock(p->ctlmu);  // as process: controls change between frames
          depz_stage &st = *p->stages[e.stage].get();
          measure_run(static_cast<double>(awake_ns() - e.pending_ns) / 1e9);
          const depz_status s = depz::detail::call_extension("stage.process", [&] { return e.pending->finish(e.frame.get()); });
          if (const auto run = e.pending->run_times(); s == DEPZ_OK && run.began_ns != 0 && run.ended_ns != 0)
            take.run_took(run.ended_ns - run.began_ns);
          e.pending.reset();
          if (gave_up(s)) return Out::stalled;
          if (s != DEPZ_OK) stage_failed(st, s);
          {
            std::lock_guard<std::mutex> lock(p->mmu);
            p->metrics.stages_us.add((t_done - e.submit_ns) / 1000);  // the inference: submit to done
            if (s == DEPZ_OK) p->metrics.postprocess_us.add((now_ns() - t_done) / 1000);
          }
          if (s == DEPZ_OK) {
            // the later stages get the frame's canvases as its first stages did (inside their
            // process only, again)
            depz::base::Canvas::restore_views(*e.frame.get());
            ok = run_stages(e, e.stage + 1);
            depz::base::Canvas::clear_views(*e.frame.get());
            if (!ok && stall.code != DEPZ_OK) return Out::stalled;
          } else {
            ok = false;
          }
        }
        if (!ok) {
          count_snapshot(p, e, -1);
          p->in_flight.pop_front();
          set_in_flight_metric(p);
          continue;
        }
        if (e.pending) continue;  // a later stage is at work on it now
      }
      depz_pipeline::InFlight done = std::move(p->in_flight.front());
      p->in_flight.pop_front();
      count_snapshot(p, done, -1);
      set_in_flight_metric(p);
      const Out out = push_out(std::move(done.frame), true);
      if (out != Out::ok) return out;
    }
    return Out::ok;
  }
};

// A depz_pipeline_reset_camera_source under way (its job not done).
bool reset_under_way(depz_pipeline *p) {
  std::lock_guard<std::mutex> lock(p->reset_mu);
  if (!p->reset_job) return false;
  std::lock_guard<std::mutex> jl(p->reset_job->m);
  return !p->reset_job->done;
}

// The worker ends on an engine that stopped answering (Worker::check_stall, gave_up): said at
// once - last_error, the end a get gives, not running - before the worker's end cancels the
// runs in flight (a hung driver may block that too: nobody waits for it; stop leaves the
// worker after its grace).
StoredError stalled_end(depz_pipeline *p, const Worker &w) {
  set_last(p, w.stall);
  std::lock_guard<std::mutex> lock(p->qmu);
  p->end = w.stall;
  p->worker_done = true;
  p->qcv.notify_all();
  return w.stall;
}

// The pipeline whose worker or stop_thread this thread is, or whose source it closes under the
// pipeline's mutex: a stop and a release in a callback there must not wait for this thread.
thread_local const depz_pipeline *t_worker_of = nullptr;
// The pipeline whose start this thread runs (the caller's, and the stages' warmup thread): start
// holds the pipeline's mutex and waits for the warmup, so a stop from a callback there only asks.
thread_local const depz_pipeline *t_starting = nullptr;
struct Starting {
  const depz_pipeline *before = t_starting;
  explicit Starting(const depz_pipeline *p) { t_starting = p; }
  ~Starting() { t_starting = before; }
  Starting(const Starting &) = delete;
  Starting &operator=(const Starting &) = delete;
};

// The pipeline's mutex is held: the source's close callback may stop the pipeline.
depz_status close_source_of(depz_pipeline *p) {
  struct Mark {
    const depz_pipeline *before = t_worker_of;
    explicit Mark(const depz_pipeline *now) { t_worker_of = now; }
    ~Mark() { t_worker_of = before; }
    Mark(const Mark &) = delete;
    Mark &operator=(const Mark &) = delete;
  } mark(p);
  return depz_source_close(p->source.get());
}

void run_worker(depz_pipeline *p) {
  t_worker_of = p;
  const depz::threads::Named thread_name(depz::threads::kPipeline);
  depz_source *src = p->source.get();
  Worker w{p};
  const bool live = src->info.is_live != 0;
  const bool counted = src->replay != nullptr || src->capture != nullptr;  // the source counts its own frames
  const double no_frames_after_s = p->config.no_frames_after_s;
  w.run_time_s = p->warmup_s;  // the engine stall's measure until a frame's run has finished
  int64_t last_frame_ns = now_ns();
  bool no_frames_reported = false;
  int stall_resets = 0;  // the automatic reopens in this stall (Python: _stall_resets)
  int headerless_restarts = 0;  // of a stream without JPEG headers, in a row (Python: _headerless_restarts)
  bool given_up = false;
  StoredError end;
  // Python: _auto_reopen. False: the reopen failed, the worker ends with its error.
  auto auto_reopen = [&]() -> bool {
    // depz_pipeline_reset_camera_source in short waits: the reopen runs on its own
    // thread under the pipeline's mutex, which a stop holds while it waits for this worker
    // The reopen itself may hang (a camera that sends nothing can block its open): past the
    // limit a get with no limit gives no_frames (Python: _reopen_hangs) while this waits on.
    const int64_t reopen_ns = now_ns();
    bool reopen_given_up = false;
    depz_status r = DEPZ_E_TIMEOUT;
    while (r == DEPZ_E_TIMEOUT && !p->stopping.load()) {
      r = depz_pipeline_reset_camera_source(p, 200, nullptr);
      if (r == DEPZ_E_TIMEOUT && !reopen_given_up && no_frames_after_s >= 0 &&
          static_cast<double>(now_ns() - reopen_ns) / 1e9 >= no_frames_after_s) {
        reopen_given_up = true;
        no_frames_reported = true;
        StoredError e{DEPZ_E_NO_FRAMES,
                      "the camera delivers no frames and the pipeline's reopen of it has not finished in " +
                          depz::cnum::printf_double("%g", no_frames_after_s) +
                          " s: stop and start again, or replug the camera",
                      "{\"seconds\": " + depz::cnum::printf_double("%f", no_frames_after_s) +
                          ", \"camera_resets\": " + std::to_string(stall_resets) + "}"};
        plog(p, DEPZ_LOG_WARNING, "the camera's automatic reopen has not finished: given up");
        set_last(p, e);
        std::lock_guard<std::mutex> lock(p->qmu);
        p->stall_given_up = true;
        p->stall_error = std::move(e);
        p->qcv.notify_all();
      }
    }
    if (r != DEPZ_OK && r != DEPZ_E_TIMEOUT) {
      end = StoredError::of_thread(r);
      set_last(p, end);
      plog(p, DEPZ_LOG_ERROR, std::string("pipeline worker crashed: the camera's reopen failed: ") +
                                  depz_status_name(r) + ": " + end.message);
      return false;
    }
    last_frame_ns = now_ns();
    given_up = reopen_given_up;  // (cleared with the get's state by the next frame)
    return true;
  };
  // A picture is taken late (hold_ms) where a newer one replaces it meanwhile, and not when the
  // program said how many frames it wants in flight. A replay of every frame has nothing newer.
  const bool take_late = p->config.pipeline_depth == 0 && (live || src->has_pump());
  int64_t t0 = 0;
  bool same_wait = false;  // the last turn was a short wait with frames in flight: the frame's wait goes on
  while (!p->stopping.load()) {
    run_commands(p);
    depz_frame *raw = nullptr;
    // the reference's worker_loop: from before grab() (the wait for the frame is in it) to the
    // frame's end (pipeline.py: t0 = time.monotonic_ns() before self._source.grab)
    if (!same_wait) t0 = now_ns();
    same_wait = !p->in_flight.empty();
    if (const int64_t hold = take_late && same_wait ? w.hold_ms() : 0; hold > 0) {
      // Not yet. The oldest frame's end wakes this wait and the frame goes out; in slices, for commands
      // and stop. No look every ms: a thread that only polls is put on a slow core (RK3588), and the
      // frame's finish then runs there.
      if (auto &front = p->in_flight.front(); front.pending) {
        const int64_t slice_ms = std::min<int64_t>(hold, kGrabSliceMs), began = w.take_now();
        const bool ended = front.pending->wait(slice_ms);
        w.take.woke_late(ended ? 0 : w.take_now() - began - slice_ms * 1'000'000);
      }
      Worker::Out held = w.drain_completed();
      if (held == Worker::Out::ok) held = w.check_stall();
      if (held == Worker::Out::stalled) {
        end = stalled_end(p, w);
        break;
      }
      if (held == Worker::Out::stopped) break;
      continue;
    }
    w.take.look(w.take_now());
    const uint64_t resets = p->source_resets.load();
    // A reset under way: no grab (it would hold the source's lock the reset's close
    // waits for); nothing grabbed, as the reference's grab() during the reopen gap. The
    // flag read once: the reset may end before the check below.
    const bool in_reset = p->source_reset.load();
    depz_status s = in_reset ? DEPZ_E_INVALID_STATE : src->grab_frame(same_wait ? kResultWaitMs : kGrabSliceMs, false, &raw);
    // Decoded here, on this thread. One that does not decode is no frame: skipped with a warning (below),
    // after a recording this thread feeds got it, as the reference's feed_worker_rate.
    std::optional<int64_t> undecoded;
    if (s == DEPZ_OK) {
      s = guarded([&]() -> depz_status {
        if (raw->decode()) return DEPZ_OK;
        undecoded = raw->source_sequence;
        const std::lock_guard<std::mutex> controls(p->ctlmu);
        depz::base::take_frame(p, *raw);
        return DEPZ_E_TIMEOUT;
      });
      if (s != DEPZ_OK) depz_frame_release(std::exchange(raw, nullptr));
    }
    note_source_counts(p, now_ns());
    if (s == DEPZ_E_END_OF_STREAM || s == DEPZ_E_TIMEOUT) {
      // Still the frames in flight (Python: _drain_completed on an empty grab): a seek's
      // one frame in a paused replay must reach the consumer.
      if (same_wait && p->in_flight.front().pending) p->in_flight.front().pending->wait(kResultWaitMs);
      Worker::Out drained = w.drain_completed();
      if (drained == Worker::Out::ok) drained = w.check_stall();
      if (drained == Worker::Out::stalled) {
        end = stalled_end(p, w);
        break;
      }
      if (drained == Worker::Out::stopped) break;
      // a seek or a step ran while a frame waited for room: the end the grab told is stale
      if (s == DEPZ_E_END_OF_STREAM && src->replay && !src->replay->at_eof()) continue;
    }
    if (s == DEPZ_E_END_OF_STREAM && !p->in_flight.empty()) continue;  // the end once nothing is in flight
    if (s == DEPZ_E_END_OF_STREAM) {  // every frame is in the queue: the end, once it drains
      {
        std::lock_guard<std::mutex> lock(p->qmu);
        if (!p->at_eof) {
          p->at_eof = true;
          p->qcv.notify_all();
        }
      }
      std::unique_lock<std::mutex> lock(p->qmu);  // poll again (Python: _EOF_POLL_INTERVAL_S)
      p->qcv.wait_for(lock, std::chrono::milliseconds(kEofPollMs),
                      [&] { return p->stopping.load() || !p->commands.empty(); });
      continue;
    }
    if (s == DEPZ_E_INVALID_STATE && (in_reset || p->source_reset.load() || p->source_resets.load() != resets)) {
      // the source closed by a reset (Python: grab() gives None during the reopen gap)
      std::unique_lock<std::mutex> lock(p->qmu);
      p->qcv.wait_for(lock, std::chrono::milliseconds(kEofPollMs),
                      [&] { return p->stopping.load() || !p->commands.empty(); });
      s = DEPZ_E_TIMEOUT;
    }
    if (s == DEPZ_E_TIMEOUT) {
      if (undecoded) plog(p, DEPZ_LOG_WARNING, "decode failed (frame " + std::to_string(*undecoded) + ")");
      // Python: _check_no_frames - reported, the source reopened once, then given up on (a
      // get with no limit gives no_frames). A reopen that fails ends the worker with its error.
      if (reset_under_way(p)) last_frame_ns = now_ns();  // a reopen is no stall (also a program's)
      const double idle_s = static_cast<double>(now_ns() - last_frame_ns) / 1e9;
      // Python: _check_headerless - at once, without the wait
      if (live && !in_reset && src->take_headerless() && headerless_restarts < depz::sources::kHeaderlessRestarts) {
        src->note_headerless_restart(++headerless_restarts);
        if (!auto_reopen()) break;
        continue;
      }
      if (live && no_frames_after_s >= 0 && !given_up && idle_s >= no_frames_after_s) {
        const std::string seconds = depz::cnum::printf_double("%f", no_frames_after_s);
        no_frames_reported = true;
        if (stall_resets < depz_pipeline::kNoFramesCameraResets) {
          stall_resets++;
          plog(p, DEPZ_LOG_WARNING,
               "no frames from the source for " + depz::cnum::printf_double("%.1f", idle_s) +
                   " s: reopening the camera (automatic reset " + std::to_string(stall_resets) + " of " +
                   std::to_string(depz_pipeline::kNoFramesCameraResets) + ")");
          set_last(p, StoredError{DEPZ_E_NO_FRAMES,
                                  "the camera has delivered no frame for " + depz::cnum::printf_double("%.0f", idle_s) +
                                      " s (the stream is open): the pipeline reopens it",
                                  "{\"seconds\": " + seconds + "}"});
          if (!auto_reopen()) break;
          continue;
        }
        given_up = true;
        StoredError e{DEPZ_E_NO_FRAMES,
                      "the camera has delivered no frame for " + depz::cnum::printf_double("%.0f", idle_s) +
                          " s, also after the pipeline reopened it " + std::to_string(stall_resets) +
                          " time(s): stop and start again, or replug the camera",
                      "{\"seconds\": " + seconds + ", \"camera_resets\": " + std::to_string(stall_resets) + "}"};
        plog(p, DEPZ_LOG_WARNING,
             "no frames from the source for " + depz::cnum::printf_double("%.1f", idle_s) + " s after " +
                 std::to_string(stall_resets) + " automatic reset(s): given up");
        set_last(p, e);
        {
          std::lock_guard<std::mutex> lock(p->qmu);
          p->stall_given_up = true;
          p->stall_error = std::move(e);
          p->qcv.notify_all();  // a get with no limit gives it now
        }
      }
      continue;
    }
    if (s != DEPZ_OK) {
      end = StoredError::of_thread(s);
      set_last(p, end);
      plog(p, DEPZ_LOG_ERROR,
           std::string("pipeline worker crashed: ") + depz_status_name(s) + ": " + end.message);
      break;
    }
    {
      std::lock_guard<std::mutex> lock(p->qmu);
      p->at_eof = false;  // frames again (a source repositioned)
    }
    same_wait = false;
    depz::detail::Ref<depz_frame> f = depz::detail::Ref<depz_frame>::adopt(raw);
    if (run_commands(p)) continue;  // a seek while the frame was grabbed: it is from before it
    const int64_t t1 = now_ns();
    last_frame_ns = t1;
    if (given_up) {
      std::lock_guard<std::mutex> lock(p->qmu);
      p->stall_given_up = false;
    }
    stall_resets = headerless_restarts = 0;
    given_up = false;
    if (no_frames_reported) {
      no_frames_reported = false;
      plog(p, DEPZ_LOG_INFO, "frames again after a stall");
      std::lock_guard<std::mutex> lock(p->emu);
      if (p->last.code == DEPZ_E_NO_FRAMES) p->last = StoredError{};
    }
    // the stages' controls (and the depth stage's offset and eye below) change between frames
    std::unique_lock<std::mutex> controls_lock(p->ctlmu);
    f->info.frame_number = p->frames++;  // from 0, as the reference's _frame_number
    f->info.sequence = -1;
    f->info.right_shift_px = p->config.disparity_offset_px;
    if (p->recal_session) p->recal_session->offer(*f.get());  // the raw frame; never blocks
    depz::base::follow_recorded_pipeline(p, *f.get());  // a replay: the recorded mono_eye, unless chosen
    int64_t rectify_us = 0;
    bool rectified = false;  // step 5 ran (its latency is noted, clamped to >= 1 us as the reference's)
    bool layout_changed = false;  // the source's calibration changed its eye layout (step 5's sync)
    bool moved = false;           // a seek or a step ran in that sync: this frame is from before it
    bool ok = true;
    // The calibration changed (recalibration's correction, the user's calibration or its
    // controls, a recording's calibration packet): the canvas again, and every stage's
    // prepare (_rebuild_calibration_geometry). Then step 5: rectify onto the canvas.
    s = guarded([&]() -> depz_status {
      // An adoption below is the active calibration only once the canvas is built on it (or
      // its build failed): p->adopting ends with this step, however it ends.
      const EndAdoption end_adoption{p};
      // the source's calibration at this frame, when it changed (a replay's calibration
      // packet, a program's source's latest), as replay_calibration_mode says. A new epoch
      // finishes the frames in flight first (_complete_inflight), and finishing takes ctlmu
      // itself: released for the sync, held again after it (also when it throws).
      {
        struct Relock {
          std::unique_lock<std::mutex> &lock;
          ~Relock() {
            if (!lock.owns_lock()) lock.lock();
          }
        } relock{controls_lock};
        controls_lock.unlock();
        try {
          moved = depz::detail::sync_calibration_to_source(p, true, f->epoch.get());
        } catch (const depz::detail::DepzError &e) {
          // a calibration of the other eye layout (calibration.cpp: details "is_stereo"): the
          // worker stops on it (below); any other failure drops that frame as before
          if (e.code() == DEPZ_E_CALIBRATION_MALFORMED &&
              e.details().find("\"calibration\": \"is_stereo\"") != std::string::npos)
            layout_changed = true;
          throw;
        }
      }
      if (moved) return DEPZ_OK;
      // recorded (a source that does not feed the recorder itself), and the calibration
      // it is rectified with, in one step with the recording's calibration packets
      if (auto cal = depz::base::take_frame(p, *f.get());
          cal.get() != p->canvas->source_calibration() || p->canvas_dirty) {
        // N5: the frames in flight were made with the old canvas. The source's own
        // calibration change has finished them already (sync_calibration_to_source above:
        // _complete_inflight); any other change drops them (_patch_calibration,
        // _change_stage: _drain_inflight_for_rebuild). Finishing takes ctlmu itself.
        if (!p->in_flight.empty()) {
          // left in flight: made before a correction, a calibration control or a stage's
          // change of the canvas (a source's new epoch finished them in the sync above)
          controls_lock.unlock();
          depz::base::drop_in_flight(p);
          controls_lock.lock();
          cal = depz::detail::pipeline_calibration(p);
        }
        if (const depz_status bs = build_canvas_locked(p, std::move(cal)); bs != DEPZ_OK) return bs;
      }
      f->wanted = p->streams.load();
      // the reference's rectify latency: every frame's remap onto the canvas, with stages
      // or without (pipeline.py: add_latency("rectify") around _canvas_remap)
      rectify_us = p->canvas->rectify(*f.get(), (f->wanted & DEPZ_STREAM_RECTIFIED) != 0);
      rectified = true;
      note_region(*f.get(), p->canvas->geometry());
      // the eye the canvas is of (Python: FramePacket.eye = CanvasLayout.eye): mono_eye only
      // for a mono model on a stereo source; a stereo model's canvas is the left eye's
      f->info.eye = p->canvas->geometry().eye;
      return DEPZ_OK;
    });
    if (moved) continue;
    if (s != DEPZ_OK && layout_changed) {  // the source's eye layout changed: the worker ends
      end = StoredError::of_thread(s);
      set_last(p, end);
      plog(p, DEPZ_LOG_ERROR, std::string("pipeline worker crashed: ") + depz_status_name(s) + ": " + end.message);
      break;
    }
    if (s != DEPZ_OK) {  // the frame is dropped, as a stage's failure
      StoredError e = StoredError::of_thread(s);
      e.message = "DepzError: " + e.message;
      set_last(p, std::move(e));
      w.stage_error = true;
      ok = false;
    }
    // Step 6: the stages, or bypass - no stage adds a stream this frame wants (pull, the
    // reference's _any_stage_on), or photo mode without a photo asked for: the frame goes out
    // with its images only (the live preview). In photo mode the frame the stages run on is
    // the photo (is_snapshot; depz_pipeline_wait_photo finds it) and the request is used up
    // at submit, as the reference's.
    bool run_stages = false;
    for (auto &st : p->stages) run_stages = run_stages || (st->vt.streams & f->wanted) != 0;
    if (ok && run_stages) {
      std::lock_guard<std::mutex> lock(p->qmu);  // photo_mode and the request change under it
      if (p->config.photo_mode == DEPZ_SWITCH_ON) {
        if (p->photo_pending) {
          f->info.is_snapshot = 1;
          p->photo_pending = false;
        } else {
          run_stages = false;
        }
      }
    }
    // once a second, while the canvas views are there; a monocular model needs one eye only
    if (ok && run_stages && p->eyes_watch && p->eyes_watch->wants() && p->built_mono_eye_applies.load() != 1)
      if (const auto fields = pipeline_fields(p))
        p->eyes_watch->offer(*f.get(), p->canvas->geometry(), fields->max_disparity_px, f->info.right_shift_px);
    depz_pipeline::InFlight e;
    e.frame = std::move(f);
    e.submit_ns = now_ns();
    if (ok && run_stages) ok = w.run_stages(e, 0);
    if (ok && e.pending) w.take.handed_over(w.take_now());
    else w.take.forget_look();
    controls_lock.unlock();
    if (!ok && w.stall.code != DEPZ_OK) {  // an engine that gave up on its own run
      depz::base::Canvas::clear_views(*e.frame.get());
      end = stalled_end(p, w);
      break;
    }
    depz::base::Canvas::clear_views(*e.frame.get());  // the canvases are the stages' inside process only
    const int64_t t2 = now_ns();
    // bypass: out at once, past the frames in flight (the reference's _push_packet in step 6)
    const bool done_now = ok && (!run_stages || (!e.pending && p->in_flight.empty()));
    {
      std::lock_guard<std::mutex> lock(p->mmu);
      if (!counted) p->metrics.camera_rate.tick();  // a program's source: each frame it gave
      // every frame's decode (the reference's add_latency("decode") after decode_to_bgr, also
      // of a program's source that gives decoded frames: clamped to >= 1 us)
      p->metrics.decode_us.add(e.frame->decode_us());
      if (rectified) p->metrics.rectify_us.add(rectify_us);
      // the inference (the reference's): submit to done, only when stages ran and the frame
      // did not fail; a bypassed frame or a pipeline without stages notes nothing
      if (done_now && run_stages) p->metrics.stages_us.add((t2 - e.submit_ns) / 1000);
    }
    Worker::Out out = Worker::Out::ok;
    if (done_now) {
      out = w.push_out(std::move(e.frame), run_stages || p->stages.empty());
    } else if (ok) {  // in flight (a pending, or frames before it still are): finished in order
      count_snapshot(p, e, +1);
      p->in_flight.push_back(std::move(e));
      set_in_flight_metric(p);
    }
    // 7. the frames done, in order; 8. backpressure: the pipeline's depth filled, wait for the
    // oldest, serving commands meanwhile (those that need the frames in flight gone drop them).
    if (out == Worker::Out::ok) out = w.drain_completed();
    while (out == Worker::Out::ok && static_cast<int32_t>(p->in_flight.size()) >= p->pipeline_depth &&
           !p->stopping.load()) {
      if (auto &front = p->in_flight.front(); front.pending) front.pending->wait(kGrabSliceMs);
      out = w.drain_completed();
      if (out == Worker::Out::ok) out = w.check_stall();
      if (out == Worker::Out::ok && run_commands(p)) out = Worker::Out::seeked;
    }
    if (out == Worker::Out::stalled) {
      end = stalled_end(p, w);
      break;
    }
    if (out == Worker::Out::stopped) break;
    const int64_t t3 = now_ns();
    std::lock_guard<std::mutex> lock(p->mmu);
    p->metrics.loop_us.add((t3 - t0) / 1000);
  }
  // Stopped: the frames in flight are dropped quietly, once their runs are over (B3: a run left
  // going touched the stage and its engine after stop returned). Each run is cancelled first,
  // then the ones still going in the SDK (an engine's) are waited for, within one shared bound;
  // an own model's run is not (its callbacks may need the thread that called stop).
  drain_runs_at_stop(p);
  while (!p->in_flight.empty()) {
    count_snapshot(p, p->in_flight.front(), -1);
    p->in_flight.pop_front();
  }
  set_in_flight_metric(p);
  bool detached;
  {
    std::lock_guard<std::mutex> lock(p->qmu);
    p->end = end;
    p->worker_done = true;  // the commands still queued: their callers withdraw them (submit)
    p->worker_exited = true;
    detached = p->worker_detached;
    p->qcv.notify_all();
  }
  if (detached) {
    // stop() gave up on this worker: what it left to the worker's end, then the reference it
    // took (the last thing this thread touches of the pipeline: it may be the last one).
    depz_source_close(src);
    src->owned_by_pipeline = false;
    plog(p, DEPZ_LOG_INFO, "the worker stop() gave up on has ended; the source is closed");
    depz::detail::release(p);
  }
}

std::string seconds_1(double s) {  // Python's f"{s:.1f}"
  char buf[32];
  std::snprintf(buf, sizeof buf, "%.1f", s);
  return buf;
}

// Runs fn on the worker between two frames and waits for it (Python: Pipeline._submit with
// needs_worker; not running: DEPZ_E_INVALID_STATE). A command the worker has not taken
// within timeout_s is withdrawn (never applied later): DEPZ_E_TIMEOUT; one it took at the
// last moment keeps its outcome, DEPZ_E_TIMEOUT "still executing" only after another
// timeout_s; a worker that ended first: DEPZ_E_INVALID_STATE, withdrawn. The reference's
// messages and details ({"command", "timeout_s"}).
// own_thread: called on a thread the pipeline runs itself (the recalibration's), which a stop
// joins while it holds p->mutex: the state is read from the worker's own flags under qmu, never
// under p->mutex (that wait was a deadlock with depz_pipeline_stop: F-m2-hang-01).
depz_status submit(depz_pipeline *p, const char *command, double timeout_s, std::function<void()> fn,
                   bool drops_queue, bool own_thread = false) {
  if (own_thread) {
    std::lock_guard<std::mutex> lock(p->qmu);
    if (!p->worker_started || p->worker_done) return fail(DEPZ_E_INVALID_STATE, "pipeline is not running");
  } else {
    std::lock_guard<std::mutex> lock(p->mutex);
    if (p->state != depz_pipeline::State::running) return fail(DEPZ_E_INVALID_STATE, "pipeline is not running");
  }
  if (std::this_thread::get_id() == p->worker.get_id()) {  // a command's own call: no queue to wait on
    fn();
    return DEPZ_OK;
  }
  auto c = std::make_shared<depz_pipeline::Command>();
  c->run = std::move(fn);
  c->drops_queue = drops_queue;
  const std::string name_json = depz::detail::json_string(command);
  const std::string details = "{\"command\": " + name_json + ", \"timeout_s\": " + seconds_1(timeout_s) + "}";
  const auto span = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
      std::chrono::duration<double>(timeout_s));
  std::unique_lock<std::mutex> lock(p->qmu);
  if (p->worker_done) return fail(DEPZ_E_INVALID_STATE, "pipeline is not running");
  p->commands.push_back(c);
  p->qcv.notify_all();
  p->qcv.wait_until(lock, std::chrono::steady_clock::now() + span, [&] { return c->done || p->worker_done; });
  if (!c->done) {
    const auto queued = std::find(p->commands.begin(), p->commands.end(), c);
    if (queued != p->commands.end()) {  // cancel(): not taken - withdrawn, never applied
      p->commands.erase(queued);
      if (p->worker_done)
        return fail(DEPZ_E_INVALID_STATE,
                    "pipeline worker stopped before the command was applied; the command was withdrawn",
                    "{\"command\": " + name_json + "}");
      const std::string message = std::string("pipeline worker did not pick up ") + command + " within " +
                                  seconds_1(timeout_s) + "s; the command was withdrawn";
      return fail(DEPZ_E_TIMEOUT, message.c_str(), details);
    }
    // The worker took it at the last moment: it is executing, its outcome is the answer.
    if (!p->qcv.wait_until(lock, std::chrono::steady_clock::now() + span, [&] { return c->done; })) {
      const std::string message = std::string(command) + " is still executing after " + seconds_1(timeout_s) + "s";
      return fail(DEPZ_E_TIMEOUT, message.c_str(), details);
    }
  }
  if (c->result.code != DEPZ_OK) return c->result.raise();
  return DEPZ_OK;
}

}  // namespace

depz_status depz::base::run_on_worker(depz_pipeline *p, const char *command, double timeout_s,
                                      std::function<void()> fn) {
  return submit(p, command, timeout_s, std::move(fn), false);
}

depz_status depz::base::run_on_worker_from_own_thread(depz_pipeline *p, const char *command, double timeout_s,
                                                      std::function<void()> fn) {
  return submit(p, command, timeout_s, std::move(fn), false, true);
}

namespace {

// The pipeline's replay, or a failure: a live source has none (invalid_argument).
depz_status replay_of(depz_pipeline *p, depz::recording::Replay **out) {
  if (p == nullptr) return depz::detail::null_argument("p");
  if (!p->source->replay) return fail(DEPZ_E_INVALID_ARGUMENT, "the pipeline's source is not a recording");
  *out = p->source->replay.get();
  return DEPZ_OK;
}

// A seek on the worker (Python: _handle_seek): the queue emptied, the stages told the
// frames lost their continuity, the source moved, the frames numbered from 0 again.
// A seek's calibration (Python: _handle_seek's _sync_calibration_to_source, which adopts and
// rebuilds the canvas in one step): the calibration in force at the target adopted and the
// canvas built on it before the command returns, so that info and the calibration read right
// after a seek (also a paused one, when no frame follows) have its layout. A build that fails
// fails the seek.
void adopt_at_seek(depz_pipeline *p) {
  const EndAdoption end_adoption{p};
  depz::detail::sync_calibration_to_source(p, true);
  const std::shared_ptr<const depz::geometry::Calibration> cal = depz::detail::pipeline_calibration(p);
  if (!cal || !p->canvas || cal.get() == p->canvas->source_calibration()) return;
  if (const depz_status s = depz::base::rebuild_geometry(p); s != DEPZ_OK) {
    const StoredError e = StoredError::of_thread(s);
    throw depz::detail::DepzError(e.code, e.message, e.details);
  }
}

void seek_on_worker(depz_pipeline *p, const std::function<void(depz::recording::Replay &)> &move) {
  depz::base::drop_in_flight(p);  // _handle_seek / _handle_step_replay: _drain_inflight_for_rebuild
  {
    std::lock_guard<std::mutex> lock(p->qmu);
    for (const auto &queued : p->queue) ask_photo_again(p, *queued.get());
    p->queue.clear();
    p->qcv.notify_all();
  }
  {
    std::lock_guard<std::mutex> lock(p->ctlmu);  // as process: a control's change is between frames
    for (auto &st : p->stages)
      if (st->vt.reset != nullptr) st->vt.reset(st->vt.user);
  }
  move(*p->source->replay);
  p->frames = 0;
  std::lock_guard<std::mutex> lock(p->qmu);
  p->at_eof = false;  // repositioned: the end the worker saw is stale
}

// close_source false: a reset's open under way closes it when the open returns (depz_pipeline_stop).
// may_detach: a stop() gives up on a wedged worker after the grace period (Python:
// Pipeline.stop, _WORKER_STOP_GRACE_S); the pipeline's release waits for it (the pipeline
// is going away under the worker).
depz_status stop_locked(depz_pipeline *p, bool may_detach, bool close_source = true) {
  if (p->state != depz_pipeline::State::running) {
    p->state = depz_pipeline::State::stopped;
    return DEPZ_OK;
  }
  p->stopping = true;
  bool detached = false;
  {
    std::unique_lock<std::mutex> lock(p->qmu);
    p->qcv.notify_all();
    if (p->worker.joinable() && may_detach &&
        !p->qcv.wait_for(lock, std::chrono::duration<double>(depz_pipeline::kWorkerStopGraceS),
                         [&] { return p->worker_exited; })) {
      p->worker_detached = true;  // decided under qmu: the worker reads it there at its end
      depz::detail::retain(p);    // the worker's: released when it ends
      detached = true;
    }
  }
  if (detached) {
    p->worker.detach();
    depz::detail::pin_library();
    plog(p, DEPZ_LOG_WARNING,
         "worker did not exit in " + seconds_1(depz_pipeline::kWorkerStopGraceS) +
             "s - releasing resources under it (the source closes when it ends)");
  } else if (p->worker.joinable()) {
    p->worker.join();
  }
  if (p->recal_session) p->recal_session->stop();  // its thread ends before the source closes
  if (p->eyes_watch) p->eyes_watch->stop();
  depz::base::stop_recording_at_pipeline_stop(p);
  p->state = depz_pipeline::State::stopped;
  {
    std::lock_guard<std::mutex> lock(p->qmu);
    p->worker_done = true;
    p->queue.clear();  // not handed out: gone with the run (frames held stay valid)
    p->qcv.notify_all();
  }
  // A detached worker is in the source's grab, under the source's lock: it closes the source
  // when it comes back (a close here would wait for it).
  if (detached) return DEPZ_OK;
  // A reset's open under way (depz_pipeline_stop): the reset closes the source when its open
  // returns; a close here would race the open.
  if (!close_source) return DEPZ_OK;
  p->source->owned_by_pipeline = false;
  return close_source_of(p);
}

// depz_pipeline_stop with the pipeline's mutex held.
depz_status stop_under_mutex(depz_pipeline *p) {
  // A reset's open under way (depz_pipeline_reset_camera_source, also the worker's automatic
  // one) can hang (a camera that sends nothing): the stop does not wait for it (Python: the
  // same, _release_resources). The stop is done now (the worker, the recording, the
  // recalibration, the queue) save the source's close, which the reset does when its open
  // returns; the last release still waits for that open.
  if (p->reopening) {
    std::shared_ptr<depz_pipeline::ResetJob> job;
    {
      std::lock_guard<std::mutex> rl(p->reset_mu);
      job = p->reset_job;
    }
    bool pending = false;
    if (job) {
      std::lock_guard<std::mutex> jl(job->m);
      if (!job->done) job->stop_pending = pending = true;
    }
    // everything a stop does now (the worker, the recording, the recalibration, the
    // queue), save the source's close: the reset does it when its open returns
    if (pending) return stop_locked(p, true, false);
  }
  return stop_locked(p, true);
}

// stop_thread: the stop asked for in a callback on the worker, once the worker has ended. It waits
// without the pipeline's mutex, which that callback may need, and with no limit: to give the worker
// up here would take a reference for it, perhaps after the last one is gone. Another thread's stop
// and the last release give it up after its grace (release_pipeline), while they hold a reference.
void finish_stop(depz_pipeline *p) {
  const depz::threads::Named thread_name(depz::threads::kStop);
  t_worker_of = p;
  {
    std::unique_lock<std::mutex> lock(p->qmu);
    const auto exited = [&] { return p->worker_exited; };
    if (!p->qcv.wait_for(lock, std::chrono::duration<double>(depz_pipeline::kWorkerStopGraceS), exited)) {
      p->worker_done = true;  // nothing comes any more: a get with no limit ends
      p->qcv.notify_all();
      lock.unlock();
      plog(p, DEPZ_LOG_WARNING,
           "a callback that asked for the stop has not returned in " + seconds_1(depz_pipeline::kWorkerStopGraceS) +
               "s: the pipeline ends when it returns");
      lock.lock();
      p->qcv.wait(lock, exited);
    }
  }
  guarded([&] {
    std::lock_guard<std::mutex> lock(p->mutex);
    return stop_under_mutex(p);
  });
}

// One reference less. The last one, after a stop asked for in a callback that has not returned yet,
// waits for that callback at most the worker's grace, as a stop does, and gives the worker up here,
// where the reference is still there: the worker then holds the pipeline until the callback returns
// (never freed when it never does). In the destructor it could only wait without a limit.
void release_pipeline(depz_pipeline *p) {
  if (p == nullptr) return;
  uint32_t n = p->refs.load(std::memory_order_acquire);
  while (n > 1)
    if (p->refs.compare_exchange_weak(n, n - 1, std::memory_order_acq_rel, std::memory_order_acquire)) return;
  bool in_callback;
  {
    std::lock_guard<std::mutex> lock(p->qmu);
    in_callback = p->stop_thread.joinable() && !p->worker_exited;
  }
  if (in_callback)
    guarded([&] {
      std::lock_guard<std::mutex> lock(p->mutex);
      return stop_under_mutex(p);
    });
  depz::detail::release(p);
}

// _STREAM_DEPS of the reference: depth needs disparity, the cloud depth and disparity.
uint32_t stream_deps(uint32_t bit) {
  switch (bit) {
    case DEPZ_STREAM_DEPTH: return DEPZ_STREAM_DISPARITY;
    case DEPZ_STREAM_CLOUD: return DEPZ_STREAM_DISPARITY | DEPZ_STREAM_DEPTH;
    default: return 0;
  }
}
constexpr uint32_t kAllStreams =
    DEPZ_STREAM_RAW | DEPZ_STREAM_RECTIFIED | DEPZ_STREAM_DISPARITY | DEPZ_STREAM_DEPTH | DEPZ_STREAM_CLOUD;

// What the reference refuses where the records are made, in its order, with its messages and
// no details (contracts/sdk/pipeline_config_vectors.json): the region (InferenceRoi, made
// first), PipelineConfig.__post_init__ (streams, max_output_queue, pipeline_depth,
// output_drop_policy, photo_mode, no_frames_after_s, canvas_size), then the options of the
// depth stage the C config carries (DepthStage: mono_eye, disparity_offset_px). A C value is
// refused as the reference refuses that number (a bit set or an enum value out of range); the
// C encodings of None (pipeline_depth 0, a 0 x 0 canvas, the *_DEFAULT values) are taken.
depz_status check_config(const depz_pipeline_config_t &c) {
  const auto refuse = [](const std::string &m) { return fail(DEPZ_E_INVALID_ARGUMENT, m.c_str()); };
  if (c.roi != nullptr) {
    if (const depz_status bad = check_roi(depz::detail::read_in(c.roi, roi_init))) return bad;
  }
  if ((c.streams & ~kAllStreams) != 0)
    return refuse("streams must be Stream values (raw, rectified, disparity, depth, cloud), got " +
                  std::to_string(c.streams));
  if (c.max_output_queue < 1)
    return refuse("max_output_queue must be a whole number >= 1, got " + std::to_string(c.max_output_queue));
  if (c.pipeline_depth < 0)
    return refuse("pipeline_depth must be a whole number >= 1, got " + std::to_string(c.pipeline_depth));
  if (c.output_drop_policy != DEPZ_DROP_OLDEST && c.output_drop_policy != DEPZ_DROP_BLOCK &&
      c.output_drop_policy != DEPZ_DROP_SOURCE_DEFAULT)
    return refuse("output_drop_policy must be one of ('drop_oldest', 'block') or None, got " +
                  std::to_string(c.output_drop_policy));
  if (c.photo_mode != DEPZ_SWITCH_DEFAULT && c.photo_mode != DEPZ_SWITCH_ON && c.photo_mode != DEPZ_SWITCH_OFF)
    return refuse("photo_mode must be a bool");
  if (const depz_status bad = check_no_frames_after_s(c.no_frames_after_s)) return bad;
  if (const depz_status bad = check_engine_stall_after_s(c.engine_stall_after_s)) return bad;
  if ((c.canvas_width != 0 || c.canvas_height != 0) && (c.canvas_width < 1 || c.canvas_height < 1))
    return refuse("canvas_size must be (height, width), whole numbers >= 1, or None; got (" +
                  std::to_string(c.canvas_height) + ", " + std::to_string(c.canvas_width) + ")");
  if (c.mono_eye != DEPZ_EYE_DEFAULT && c.mono_eye != DEPZ_EYE_LEFT && c.mono_eye != DEPZ_EYE_RIGHT)
    return refuse("mono_eye must be one of ('left', 'right') or None, got " + std::to_string(c.mono_eye));
  if (c.disparity_offset_px < 0)
    return refuse("disparity_offset_px must be a whole number >= 0, got " + std::to_string(c.disparity_offset_px));
  return DEPZ_OK;
}


}  // namespace

namespace depz::base {

void drop_in_flight(depz_pipeline *p) {
  // one deadline for all: a stuck engine does not compound into N x 2 s
  const int64_t deadline = now_ns() + kInFlightBudgetMs * 1'000'000;
  while (!p->in_flight.empty()) {
    const depz_pipeline::InFlight e = drop_front(p);
    // wait() only reports completion; a failed run's error is dropped unread
    if (e.pending) e.pending->wait(std::max<int64_t>(0, (deadline - now_ns()) / 1'000'000));
  }
  set_in_flight_metric(p);
}

depz_status rebuild_geometry(depz_pipeline *p) {
  if (!p->canvas || !p->canvas->source()) return DEPZ_OK;  // not built yet: start builds it
  if (std::this_thread::get_id() == p->worker.get_id() && !p->running_commands) {
    p->canvas_dirty = true;  // asked from inside a frame (a stage's call): at the next frame
    return DEPZ_OK;
  }
  if (std::this_thread::get_id() == p->worker.get_id()) {
    drop_in_flight(p);  // _drain_inflight_for_rebuild: made with the calibration this replaces
    std::lock_guard<std::mutex> lock(p->ctlmu);  // as process: between frames
    return build_canvas_locked(p, depz::detail::pipeline_calibration(p));
  }
  {
    // a stop that gave up on a wedged worker (detached after kWorkerStopGraceS): it may still
    // run, holding ctlmu in a stage's process; stop is final, nothing is built after it
    std::lock_guard<std::mutex> q(p->qmu);
    if (p->worker_detached) return DEPZ_OK;
  }
  // a stopped pipeline: callers on several threads, one at a time
  std::lock_guard<std::mutex> lock(p->ctlmu);
  drop_in_flight(p);
  return build_canvas_locked(p, depz::detail::pipeline_calibration(p));
}

bool complete_in_flight(depz_pipeline *p) {
  // Python _complete_inflight: the stage state is the worker's (a command's Worker is not
  // the loop's: a failure here is logged without the loop's throttle).
  Worker w{p};
  w.first_logged = true;
  bool moved = false;
  const int64_t deadline = now_ns() + kInFlightBudgetMs * 1'000'000;
  while (!p->in_flight.empty() && now_ns() < deadline) {
    const size_t n = p->in_flight.size();
    depz::base::StagePending *pending = p->in_flight.front().pending.get();
    if (pending != nullptr) pending->wait(std::max<int64_t>(0, (deadline - now_ns()) / 1'000'000));
    if (const Worker::Out out = w.drain_completed(); out != Worker::Out::ok) {
      moved = out == Worker::Out::seeked;
      break;
    }
    if (p->in_flight.size() == n && (pending == nullptr || !pending->done())) break;
  }
  while (!p->in_flight.empty()) drop_front(p);
  set_in_flight_metric(p);
  return moved;
}

}  // namespace depz::base

namespace {

// The region stored (under ctlmu, where the canvas reads it, and mmu, where
// depz_pipeline_info reads it).
void put_region(depz_pipeline *p, const depz_roi_t &r, bool has) {
  std::lock_guard<std::mutex> lock(p->mmu);
  p->roi = r;
  p->has_roi = has;
  p->config.roi = has ? &p->roi : nullptr;
}

// On the worker, between frames (Python: Pipeline._change_stage): the frames in flight
// dropped unread (_drain_inflight_for_rebuild: made with the old geometry), the region
// stored, the canvas built again for it (the rectification maps; the closed planning checks
// the region and that it fits the stages' canvas: invalid_argument), the stages prepared
// again. A refusal puts the previous region and canvas back and throws.
void change_region(depz_pipeline *p, const depz_roi_t &next, bool has) {
  depz::base::drop_in_flight(p);
  std::lock_guard<std::mutex> controls(p->ctlmu);  // as process: a control's change is between frames
  const depz_roi_t old_roi = p->roi;
  const bool had_roi = p->has_roi;
  put_region(p, next, has);
  auto canvas = std::make_unique<depz::base::Canvas>();
  try {
    canvas->build(p, depz::detail::pipeline_calibration(p));
  } catch (...) {
    put_region(p, old_roi, had_roi);  // the canvas in force was not touched
    throw;
  }
  std::swap(p->canvas, canvas);
  publish_intrinsics(p);
  publish_model_geometry(p);
  if (const depz_status s = prepare_stages(p); s != DEPZ_OK) {
    const StoredError e = StoredError::of_thread(s);
    put_region(p, old_roi, had_roi);
    std::swap(p->canvas, canvas);
    publish_intrinsics(p);
    publish_model_geometry(p);
    prepare_stages(p);  // they had it before: the old geometry again
    throw depz::detail::DepzError(e.code, e.message, e.details);
  }
  note_built(p);
}

}  // namespace

namespace depz::base {

// canvas.hpp. Python: DepthStage.set_region (Pipeline._reconfigure_stage): a running
// pipeline changes it on its worker between frames (change_region); one that does not run
// stores it, and depz_pipeline_start builds the canvas (and checks the region) for it.
depz_status set_region(depz_pipeline *p, const depz_roi_t *roi) {
  return guarded([&]() -> depz_status {
    if (p == nullptr) return depz::detail::null_argument("p");
    const depz_roi_t next = depz::detail::read_in(roi, roi_init);
    const bool has = roi != nullptr;
    {
      std::lock_guard<std::mutex> lock(p->mutex);  // not during a start's warmup
      if (p->state != depz_pipeline::State::running) {
        std::lock_guard<std::mutex> controls(p->ctlmu);
        put_region(p, next, has);
        return DEPZ_OK;
      }
    }
    // Python: Pipeline._reconfigure_stage (_ReconfigureStageCommand, _CMD_TIMEOUT_SLOW_S)
    return submit(
        p, "ReconfigureStageCommand", depz_pipeline::kCommandTimeoutSlowS,
        [p, next, has] { change_region(p, next, has); }, false);
  });
}

}  // namespace depz::base

namespace depz::detail {

depz_status run_between_frames(depz_pipeline *p, const std::function<void()> &change,
                               const std::function<void()> &undo, const std::function<void()> &done) {
  // the geometry of the change, before the call returns: the calibration and info read right
  // after it have the new canvas (not at the next frame)
  auto rebuild = [p, undo, done] {
    if (const depz_status s = depz::base::rebuild_geometry(p); s != DEPZ_OK) {
      const StoredError e = StoredError::of_thread(s);
      undo();
      if (const depz_status old = depz::base::rebuild_geometry(p); old != DEPZ_OK)
        plog(p, DEPZ_LOG_ERROR, "the geometry before a refused calibration could not be built again: " +
                                    StoredError::of_thread(old).message);
      throw depz::detail::DepzError(e.code, e.message, e.details);
    }
    done();
  };
  bool here = false, stopped = false;
  {
    std::lock_guard<std::mutex> lock(p->mutex);  // no start meanwhile
    if (p->state != depz_pipeline::State::running) {
      change();  // no worker to race with: here (throws: the caller's guarded)
      here = true;
      stopped = p->state == depz_pipeline::State::stopped;
      if (!stopped) done();  // before start: start builds the geometry
    }
  }
  // stop is final (no start or worker after it): the canvas rebuilt here, p->mutex released (the
  // rebuild takes ctlmu for long). Where both are held: p->mutex first, never under ctlmu
  // (depz_control_set in controls.cpp says why)
  if (here) {
    if (stopped) rebuild();
    return DEPZ_OK;
  }
  // On the worker, the frames in flight first: they were made with the calibration this
  // replaces (_patch_calibration: _drain_inflight_for_rebuild before the patch). Python:
  // set_calibration / apply_correction (_UpdateCalibrationCommand, the slow timeout); the
  // functions are copied (a command still executing outlives a call that timed out).
  return submit(
      p, "UpdateCalibrationCommand", depz_pipeline::kCommandTimeoutSlowS,
      [p, change, rebuild] {
        depz::base::drop_in_flight(p);
        change();
        rebuild();
      },
      false);
}

}  // namespace depz::detail

StoredError StoredError::of_thread(depz_status code) {
  StoredError e;
  e.code = code;
  depz_error_t err{};
  err.struct_size = sizeof err;
  depz_last_error(&err);
  e.message = err.code == code ? err.message : depz_status_name(code);
  size_t needed = 0;
  if (err.code == code && depz_last_error_details(nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT && needed > 0) {
    std::string buf(needed, '\0');
    if (depz_last_error_details(buf.data(), buf.size(), &needed) == DEPZ_OK) {
      buf.resize(std::strlen(buf.c_str()));
      e.details = buf;
    }
  }
  return e;
}

depz_status StoredError::raise() const noexcept { return fail(code, message.c_str(), details); }

depz_pipeline::~depz_pipeline() {
  // a reset with a time limit still opening the source: waited for (bounded by the open's
  // own time), never left running past the release
  if (reset_thread.joinable()) reset_thread.join();
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (state == State::running) stop_locked(this, false);
  }
  // Only a callback makes it (the worker's, a reset's close), and those have ended. Never this thread: a release in a
  // callback there is handed to another one (depz_pipeline_release).
  if (stop_thread.joinable()) stop_thread.join();
}

depz_status start_cancelled() { return fail(DEPZ_E_ABORTED, "start was cancelled"); }

// The source's open. A camera's beside start's thread when somebody listens (a driver can take seconds); a
// program's own source always on it: its callbacks come from there (c_api.md section 8).
depz_status open_source(depz_pipeline *p, depz::progress::Teller &tell) {
  if (p->source->kind != depz_source::Kind::camera || !tell.listens()) return depz_source_open(p->source.get());
  StoredError error;
  // The open starts the stream again for its right eye: told by this thread, which alone calls the program.
  std::atomic<bool> again{false}, cancelled{false};
  struct Set {
    depz_source &s;
    explicit Set(depz_source &of, std::function<bool()> fn) : s(of) { put(std::move(fn)); }
    ~Set() { put(nullptr); }
    void put(std::function<bool()> fn) {
      const std::lock_guard<std::mutex> lock(s.capture_mu);
      s.starting_again = std::move(fn);
    }
  };
  depz::progress::beside(
      tell, depz::threads::kOpenCamera,
      [&](const auto &wake) {
        const Set set(*p->source.get(), [&] {
          again = true;
          wake();
          return !cancelled.load();
        });
        const Starting starting(p);
        if (const depz_status s = depz_source_open(p->source.get()); s != DEPZ_OK) error = StoredError::of_thread(s);
      },
      [&] {
        const bool on = again.exchange(false) ? tell.detail(DEPZ_PROGRESS_DETAIL_STARTING_AGAIN) : tell.going();
        if (!on) cancelled = true;
        return on;
      });
  if (again && !cancelled) tell.detail(DEPZ_PROGRESS_DETAIL_STARTING_AGAIN);  // the open was over before it could be told
  if (tell.cancelled()) return start_cancelled();
  return error.code != DEPZ_OK ? error.raise() : DEPZ_OK;
}

// Python: Pipeline._open_and_spawn up to the worker. The stages' warmup runs on a
// thread of its own while the source opens and the canvas is built on start's
// thread; a failed open waits the warmup out and tries once more; start waits for
// the warmup and fails with its first error. Told: DEPZ_PROGRESS_STEP_CAMERA around the open
// (a recording's: none), then DEPZ_PROGRESS_STEP_PREPARE until the warmup is over (no stage has one: none).
// A cancel waits for what runs: the stages and the source are the program's.
depz_status open_and_prepare(depz_pipeline *p, depz::progress::Teller &tell) {
  depz::progress::Step camera_step(tell);
  if (p->source->kind != depz_source::Kind::recording &&
      !tell.begin(DEPZ_PROGRESS_STEP_CAMERA, p->source->camera ? p->source->camera->serial : std::string()))
    return start_cancelled();
  StoredError warmup_error;
  std::mutex warm_mutex;
  std::condition_variable warm_changed;
  bool warm = false;
  p->warmup_s = -1;
  std::thread warmup([&, p] {
    const depz::threads::Named thread_name(depz::threads::kWarmup);
    struct Tell {  // the last thing the thread does
      std::mutex &mutex;
      std::condition_variable &changed;
      bool &warm;
      ~Tell() {
        const std::lock_guard<std::mutex> lock(mutex);
        warm = true;
        changed.notify_all();
      }
    } const at_the_end{warm_mutex, warm_changed, warm};
    const Starting starting(p);
    const int64_t t0 = now_ns();
    bool ran = false;
    for (auto &st : p->stages) {
      if (st->vt.warmup == nullptr) continue;
      ran = true;
      const depz_status s = depz::detail::call_extension("stage.warmup", [&] { return st->vt.warmup(st->vt.user); });
      if (s != DEPZ_OK) {
        warmup_error = StoredError::of_thread(s);
        return;
      }
    }
    // the engine stall's measure until a frame's run has finished: a warmup runs the model
    // once (and compiles it: generous, never too short)
    if (ran) p->warmup_s = static_cast<double>(now_ns() - t0) / 1e9;
  });
  struct JoinThread {  // an exception on the way: a joinable thread's end is std::terminate
    std::thread &t;
    ~JoinThread() {
      if (t.joinable()) t.join();
    }
  };
  const JoinThread join_warmup{warmup};
  auto join = [&]() -> depz_status {  // _join_warmup
    if (tell.listens() && warmup.joinable()) {
      std::unique_lock<std::mutex> lock(warm_mutex);
      while (!warm_changed.wait_for(lock, depz::progress::kSlice, [&] { return warm; })) {
        lock.unlock();
        if (!tell.going()) break;
        lock.lock();
      }
    }
    if (warmup.joinable()) warmup.join();
    if (tell.cancelled()) return start_cancelled();
    if (p->stop_requested.load()) return fail(DEPZ_E_ABORTED, "the pipeline was stopped during warmup");
    return warmup_error.code != DEPZ_OK ? warmup_error.raise() : DEPZ_OK;
  };
  // Python: _warm_view_tables. A wide-angle calibration's direction tables (most of the
  // canvas's first build: ~0.2 s) are made while the source opens, at the calibration's own
  // eye size; the canvas then takes them from the table cache when the source delivers that
  // size, and waits for them only then (another size: its own tables, the thread's lost).
  std::thread tables;
  std::array<int32_t, 2> tables_size{0, 0};
  if (const auto cal = depz::detail::pipeline_calibration(p); cal && cal->supports_view()) {
    tables_size = cal->image_size();
    tables = std::thread([cal] {
      const depz::threads::Named thread_name(depz::threads::kViewTables);
      try {
        cal->warm_view_tables();
      } catch (...) {  // only a head start: the canvas makes them itself
      }
    });
  }
  const JoinThread join_tables{tables};
  depz_status s = open_source(p, tell);
  if (s != DEPZ_OK) {
    // A warmup that starves the host can fail the device's open: wait it out, try once more.
    // (not for a right eye that stayed without rows over all its restarts)
    if (const depz_status w = join(); w != DEPZ_OK) return w;
    if (const bool given_up = p->source->right_eye_given_up; !given_up) s = open_source(p, tell);
    else return s;
  }
  if (s == DEPZ_OK) camera_step.end();
  depz::progress::Step prepare_step(tell);
  if (s == DEPZ_OK && tell.listens())
    for (const auto &st : p->stages)
      if (st->vt.warmup != nullptr) {
        if (!tell.begin(DEPZ_PROGRESS_STEP_PREPARE, engine_of(*st.get()), 1, 1, DEPZ_PROGRESS_DETAIL_WARMUP))
          s = start_cancelled();
        break;
      }
  if (s == DEPZ_OK && p->source->kind == depz_source::Kind::custom) {
    // A program's own source gives its calibration at its open (the reference's pipeline
    // has it from the FrameSource at its making): recalibration is made again on it, its
    // configuration (p->recal) kept. No worker runs yet.
    if (const auto *h = depz::closed::base_hooks(); h != nullptr && h->recal_session != nullptr)
      p->recal_session.reset(h->recal_session(p));
  }
  // Python: self._recal._prepare() before the first geometry: the camera's stored
  // correction goes into the calibration now, so the canvas below is built once, on it
  // (prepared after the canvas, the restore built it a second time: ~0.1-0.2 s of a start).
  if (s == DEPZ_OK && p->recal_session) p->recal_session->prepare();
  if (s == DEPZ_OK && tables.joinable()) {
    const depz_source_info_t &si = p->source->info;
    const std::array<int32_t, 2> eye{si.is_stereo != 0 ? si.width / 2 : si.width, si.height};
    if (eye == tables_size) tables.join();  // the tables of this size are being made: not twice
  }
  if (s == DEPZ_OK) {
    s = guarded([&]() -> depz_status {  // _rebuild_calibration_geometry
      auto canvas = std::make_unique<depz::base::Canvas>();
      const auto cal = depz::detail::pipeline_calibration(p);
      if (cal) note_folded_lens(p, *cal);
      canvas->build(p, cal);
      p->canvas = std::move(canvas);
      publish_intrinsics(p);
      publish_model_geometry(p);
      const depz_status ps = prepare_stages(p);
      if (ps == DEPZ_OK) note_built(p);
      return ps;
    });
  }
  if (s != DEPZ_OK) {
    depz::detail::CallbackScope keep;  // the warmup's end must not replace the failure
    join();
    keep.finish(DEPZ_OK, "stage.warmup");
    return s;
  }
  if (const depz_status w = join(); w != DEPZ_OK) return w;
  prepare_step.end();
  return join();  // the function may have called stop
}

extern "C" {

DEPZ_API depz_status depz_pipeline_create(depz_source *s, depz_stage *const *stages, size_t n_stages,
                                          const depz_pipeline_config_t *cfg, depz_pipeline **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (s == nullptr) return depz::detail::null_argument("s");
    if (n_stages > 0 && stages == nullptr) return depz::detail::null_argument("stages");
    if (cfg != nullptr && cfg->struct_size < sizeof(uint32_t))
      return fail(DEPZ_E_UNSUPPORTED_VERSION, "cfg->struct_size is not set (depz_pipeline_config_init)");
    std::set<std::string> names;
    for (size_t i = 0; i < n_stages; i++) {
      if (stages[i] == nullptr) return depz::detail::null_argument("stages[i]");
      if (!names.insert(stages[i]->name).second)
        return fail(DEPZ_E_INVALID_ARGUMENT, "two stages of one name",
                    "{\"stage\": " + depz::detail::json_string(stages[i]->name) + "}");
    }
    depz_pipeline_config_t c = depz::detail::read_in(cfg, depz_pipeline_config_init);
    if (const depz_status bad = check_config(c)) return bad;
    // A recording whose camera record carries no base calibration cannot be rectified
    // (the reference's Pipeline: DepzError no_calibration, {"source"}).
    if (s->replay) {
      const auto &record = s->replay->camera_record();
      // a file that cannot be opened says so first, not as a missing calibration (the reference's
      // Pipeline asks MkvSource._check_readable)
      if (!record) s->replay->check_readable();
      if (!record || !record->contains("base_calibration") || !(*record)["base_calibration"].is_object())
        return fail(DEPZ_E_NO_CALIBRATION,
                    "MkvSource carries no calibration (for a recording: the file has no embedded camera "
                    "info), so it cannot be rectified",
                    "{\"source\": \"MkvSource\"}");
    }
    // A program's own source: its calibration is asked now, as the reference's Pipeline
    // reads FrameSource.active_calibration when it is made (pipeline.py:303), so that the
    // recalibration, the canvas and the calibration getters have it before start. Not while
    // another pipeline runs on the source (its calibration is then known, and the callback
    // never runs beside the source's grab).
    if (s->kind == depz_source::Kind::custom && !s->owned_by_pipeline.load())
      if (const depz_status st = s->take_own_calibration(false); st != DEPZ_OK) return st;
    auto *p = new depz_pipeline();
    p->source = depz::detail::Ref<depz_source>::share(s);
    for (size_t i = 0; i < n_stages; i++) p->stages.push_back(depz::detail::Ref<depz_stage>::share(stages[i]));
    p->config = c;
    p->mono_eye_pinned = p->config.mono_eye != DEPZ_EYE_DEFAULT;
    p->recal_given = p->config.recalibration != nullptr;
    p->recal = depz::detail::read_in(p->config.recalibration, depz_recal_config_init);
    if (p->recal.profile == DEPZ_PROFILE_DEFAULT) p->recal.profile = depz_default_recal_profile();
    p->config.recalibration = &p->recal;
    if (p->config.roi != nullptr) {
      p->roi = depz::detail::read_in(p->config.roi, roi_init);
      p->has_roi = true;
      p->config.roi = &p->roi;
    }
    // as given (the reference's _stream_enabled); 0: depth with stages, rectified without (R10-5)
    if (c.streams == 0) p->config.streams = n_stages > 0 ? DEPZ_STREAM_DEPTH : DEPZ_STREAM_RECTIFIED;
    p->streams = p->config.streams;
    // The frames in flight (PipelineConfig.pipeline_depth): as given, else one more than the
    // stages compute at once (2 for most engines; 4 on an RK3588's three NPU cores), so every
    // run has a frame and the next one is ready.
    if (c.pipeline_depth > 0) {
      p->pipeline_depth = c.pipeline_depth;
    } else {
      int32_t runs = 1;
      for (const auto &st : p->stages) {  // the reference reads every stage's info()["parallel_runs"]
        if (st->async != nullptr) runs = std::max(runs, st->async->parallel_runs());
        runs = std::max(runs, st->vt.parallel_runs);
      }
      p->pipeline_depth = runs + 1;
    }
    // No policy named (the config's default): the source's. An every-frame replay blocks,
    // so a consumer slower than the worker loses no frame; a camera and a realtime replay
    // drop the oldest (the reference's default_output_drop_policy). A named policy is kept.
    if (c.output_drop_policy == DEPZ_DROP_SOURCE_DEFAULT)
      p->config.output_drop_policy =
          p->source->replay && p->source->replay_mode == DEPZ_REPLAY_EVERY_FRAME ? DEPZ_DROP_BLOCK : DEPZ_DROP_OLDEST;
    // Recalibration, with the pipeline (the reference's Recalibration(pipeline)): none
    // without the closed part, which then answers unavailable.
    if (const auto *h = depz::closed::base_hooks(); h != nullptr && h->recal_session != nullptr)
      p->recal_session.reset(h->recal_session(p));
    if (const auto *h = depz::closed::base_hooks(); h != nullptr && h->eyes_watch != nullptr && pipeline_fields(p))
      p->eyes_watch.reset(h->eyes_watch());
    // The source's calibration the pipeline's own is of (Python: _last_source_cal, the
    // instance base_calibration was cloned from): its first frame is then in sync.
    p->last_source_cal = p->source->active_calibration();
    *out = p;
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_pipeline_start(depz_pipeline *p, depz_progress_event_fn progress, void *user) {
  return guarded([&]() -> depz_status {
    if (p == nullptr) return depz::detail::null_argument("p");
    std::lock_guard<std::mutex> lock(p->mutex);
    if (p->state != depz_pipeline::State::created) {  // Python: Pipeline.start's refusals
      std::lock_guard<std::mutex> q(p->qmu);
      if (p->worker_detached && !p->worker_exited)
        return fail(DEPZ_E_INVALID_STATE,
                    "the previous worker thread is still shutting down (stop() timed out on it); a second worker "
                    "cannot be started next to it");
      if (p->state == depz_pipeline::State::running && !p->worker_exited)
        return fail(DEPZ_E_INVALID_STATE, "pipeline already running");
      return fail(DEPZ_E_INVALID_STATE, "a stopped pipeline cannot be started again",
                  std::string("{\"resources_held\": ") +
                      (p->state == depz_pipeline::State::running ? "true" : "false") + "}");
    }
    if (p->source->owned_by_pipeline.exchange(true))
      return fail(DEPZ_E_BUSY, "another pipeline runs on this source");
    p->started_ns = now_ns();
    p->stop_requested = false;
    const uint32_t printed = p->source->ctx->printed.load();
    bool shown_by_program = false;
    const depz_status s = [&] {
      const Starting starting(p);
      depz::progress::Teller tell(progress != nullptr ? depz::progress::Listener{progress, user}
                                                      : p->source->ctx->progress_listener());
      const depz_status opened = open_and_prepare(p, tell);
      shown_by_program = progress != nullptr && tell.has_told() && p->source->ctx->printed.load() == printed;
      return opened;
    }();
    if (s != DEPZ_OK) {
      p->source->owned_by_pipeline = false;
      depz::detail::CallbackScope keep;  // closing must not replace the failure
      p->stopping = true;  // it has ended: a stop in the close has nothing to do
      close_source_of(p);
      keep.finish(DEPZ_OK, "source.close");
      p->state = depz_pipeline::State::stopped;
      return s;
    }
    // A program that shows the start itself gets no line of the SDK's into it afterwards; one whose function handed
    // the events on to depz_progress_print (to be able to cancel), or had none (a recording without models), does.
    if (shown_by_program && p->source->ctx->progress_listener().fn == &depz_progress_print) p->first_picture = false;
    p->state = depz_pipeline::State::running;
    if (p->recal_session) p->recal_session->start();  // the stored correction first, then its thread
    {
      std::string names;
      for (auto &st : p->stages) names += (names.empty() ? "" : ",") + st->name;
      const char *kind = p->source->kind == depz_source::Kind::recording ? "MkvSource"
                         : p->source->kind == depz_source::Kind::camera  ? "CameraSource"
                                                                         : "FrameSource";
      plog(p, DEPZ_LOG_INFO,
           "STEP ok: pipeline-start: stages=" + (names.empty() ? std::string("-") : names) + " source=" + kind +
               " ms=" + std::to_string((now_ns() - p->started_ns) / 1'000'000));
    }
    {
      // The rates count from the worker's start (the reference's start(): _metrics.reset()):
      // the time between the pipeline's creation and its start is not in camera_fps.
      const auto counted = p->source->counts();
      std::lock_guard<std::mutex> mlock(p->mmu);
      reset_metrics(p->metrics, counted);
    }
    {
      std::lock_guard<std::mutex> q(p->qmu);
      p->worker_started = true;
    }
    p->worker = std::thread(run_worker, p);
    return DEPZ_OK;
  });
}

}  // extern "C"

namespace {

// Tells of the wait for the first picture (DEPZ_PROGRESS_STEP_PICTURE), a step that goes on over the gets, also
// over two at once: one of them tells, and whichever takes the frame, the step is ended once.
class FirstPicture {
 public:
  explicit FirstPicture(depz_pipeline *p) : p_(p) { claim(); }
  ~FirstPicture() { release(); }
  FirstPicture(const FirstPicture &) = delete;
  FirstPicture &operator=(const FirstPicture &) = delete;

  bool begin() {
    if (!listens() || p_->picture_over) return true;
    if (p_->picture_begun) return !p_->first_picture || tell_->going();
    // Also when another get has just taken the first frame: that one could not tell, and the step is told once.
    p_->picture_begun = true;
    return tell_->begin(DEPZ_PROGRESS_STEP_PICTURE, "");
  }
  bool listens() const { return tell_ && tell_->listens(); }
  bool going() { return tell_->going(); }
  // The get is over, and with it the step unless it only ran out of time.
  depz_status over(depz_status s) {
    if (s != DEPZ_E_TIMEOUT) p_->first_picture = false;
    const bool good = s == DEPZ_OK || s == DEPZ_E_TIMEOUT;
    if (tell_) end_step(good);
    release();
    // The get that told is gone and could not know of this frame, or the other way round: who comes last ends it.
    if (!p_->first_picture && claim()) {
      end_step(good);
      release();
    }
    return s;
  }

 private:
  bool claim() {
    if (p_->picture_telling.exchange(true)) return false;
    tell_.emplace(p_->source->ctx->progress_listener());
    if (p_->picture_begun && !p_->picture_over)
      tell_->go_on(DEPZ_PROGRESS_STEP_PICTURE, p_->picture_began, p_->picture_told);
    return true;
  }
  void release() {
    if (!tell_) return;
    p_->picture_began = tell_->began();
    p_->picture_told = tell_->told();
    tell_.reset();
    p_->picture_telling = false;
  }
  void end_step(bool good) {
    if (p_->first_picture || !p_->picture_begun || p_->picture_over) return;
    p_->picture_over = true;
    if (good) tell_->end();
    else tell_->stopped();
  }

  depz_pipeline *const p_;
  std::optional<depz::progress::Teller> tell_;  // while this get is the one that tells
};

// asked: NULL (after the first picture, or nobody listens), else told of the wait every progress::kSlice.
depz_status take_frame(depz_pipeline *p, int32_t timeout_ms, depz_frame **out, FirstPicture *asked) {
  std::unique_lock<std::mutex> lock(p->qmu);
  bool cancelled = false;
  using Clock = std::chrono::steady_clock;
  // qcv.wait_for, in slices when somebody is to be asked; no `ms`: without a limit
  const auto wait = [&](std::optional<int32_t> ms, const auto &over) {
    if (asked == nullptr) {
      if (ms) return p->qcv.wait_for(lock, std::chrono::milliseconds(*ms), over);
      p->qcv.wait(lock, over);
      return true;
    }
    const auto until = Clock::now() + std::chrono::milliseconds(ms.value_or(0));
    while (true) {
      Clock::duration slice = depz::progress::kSlice;
      if (ms) slice = std::min(slice, until - Clock::now());
      if (p->qcv.wait_for(lock, std::max(slice, Clock::duration::zero()), over)) return true;
      if (ms && Clock::now() >= until) return false;
      lock.unlock();
      cancelled = !asked->going();
      lock.lock();
      if (cancelled) return true;
    }
  };
  auto ready = [&] { return !p->queue.empty() || p->worker_done || p->at_eof; };
  // no limit: also a source the worker has given up on (no frames, also after a reopen)
  // - then a frame still has 0.5 s to come before no_frames (Python: _GET_POLL_INTERVAL_S)
  if (timeout_ms < 0) {
    do wait(std::nullopt, [&] { return ready() || p->stall_given_up; });
    while (!cancelled && !wait(500, ready) && !p->stall_given_up);
  } else {
    wait(timeout_ms, ready);
  }
  if (cancelled) return fail(DEPZ_E_ABORTED, "the wait for the first picture was cancelled");
  if (!p->queue.empty()) {
    depz::detail::Ref<depz_frame> f = std::move(p->queue.front());
    p->queue.pop_front();
    p->qcv.notify_all();  // room for a blocked worker
    *out = f.give();
    return DEPZ_OK;
  }
  if (p->worker_done) {
    if (p->end.code != DEPZ_OK) return p->end.raise();
    return fail(DEPZ_E_INVALID_STATE, "the pipeline does not run");
  }
  if (p->at_eof) return fail(DEPZ_E_END_OF_STREAM, "the end of the source: every frame was taken");
  if (timeout_ms < 0 && p->stall_given_up) return p->stall_error.raise();
  return fail(DEPZ_E_TIMEOUT, "no frame within the time");
}

}  // namespace

extern "C" {

DEPZ_API depz_status depz_pipeline_get(depz_pipeline *p, int32_t timeout_ms, depz_frame **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (p == nullptr) return depz::detail::null_argument("p");
    {
      std::lock_guard<std::mutex> lock(p->mutex);
      if (p->state != depz_pipeline::State::running) return fail(DEPZ_E_INVALID_STATE, "the pipeline does not run");
    }
    if (!p->first_picture.load(std::memory_order_relaxed)) return take_frame(p, timeout_ms, out, nullptr);
    FirstPicture picture(p);
    if (!picture.begin()) return picture.over(fail(DEPZ_E_ABORTED, "the wait for the first picture was cancelled"));
    return picture.over(take_frame(p, timeout_ms, out, picture.listens() ? &picture : nullptr));
  });
}

// Python: Pipeline.request_photo. The reference's worker command (_handle_trigger_snapshot) sets
// the request between two frames, and so does this flag: the worker reads it, under qmu, when it
// decides whether a frame runs the stages. A boolean: requests before the photo is taken ask for
// one. Not running: the request waits for the first frame (the reference sets it directly).
DEPZ_API depz_status depz_pipeline_request_photo(depz_pipeline *p) {
  return guarded([&]() -> depz_status {
    if (p == nullptr) return depz::detail::null_argument("p");
    std::lock_guard<std::mutex> lock(p->qmu);
    if (p->config.photo_mode == DEPZ_SWITCH_ON) p->photo_pending = true;  // outside photo mode: nothing
    return DEPZ_OK;
  });
}

// Python: Pipeline.wait_photo - depz_pipeline_get until a frame with is_snapshot, the preview
// frames before it dropped. The time left is the reference's: none left (also a timeout of 0)
// gives DEPZ_E_TIMEOUT before another frame is taken.
DEPZ_API depz_status depz_pipeline_wait_photo(depz_pipeline *p, int32_t timeout_ms, depz_frame **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (p == nullptr) return depz::detail::null_argument("p");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(0, timeout_ms));
    while (true) {
      int32_t left = -1;
      if (timeout_ms >= 0) {
        const auto ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (ms <= 0) return fail(DEPZ_E_TIMEOUT, "no photo within the time");
        left = static_cast<int32_t>(ms);
      }
      depz_frame *f = nullptr;
      if (const depz_status s = depz_pipeline_get(p, left, &f); s != DEPZ_OK) {
        if (s == DEPZ_E_TIMEOUT) return fail(DEPZ_E_TIMEOUT, "no photo within the time");
        return s;  // get's own error: the end, not running, the source's failure
      }
      if (f->info.is_snapshot != 0) {
        *out = f;
        return DEPZ_OK;
      }
      depz_frame_release(f);  // a preview
    }
  });
}

DEPZ_API depz_status depz_pipeline_stop(depz_pipeline *p) {
  return guarded([&]() -> depz_status {
    if (p == nullptr) return depz::detail::null_argument("p");
    if (t_worker_of == p) {
      // from a stage's or a source's callback: the stop would wait for this thread, so the pipeline's
      // stop_thread does it. Another thread's stop meanwhile does the whole stop itself or waits
      // for this one (mutex), and the last release joins it: neither returns before the end.
      std::lock_guard<std::mutex> lock(p->qmu);
      if (p->stopping.exchange(true)) return DEPZ_OK;  // asked for already
      p->qcv.notify_all();
      p->stop_thread = std::thread(finish_stop, p);
      return DEPZ_OK;
    }
    if (p->source->in_own_fanout())
      return fail(DEPZ_E_INVALID_STATE,
                  "a pipeline cannot be stopped inside a fan-out callback of its source: the stop waits for it");
    p->stop_requested = true;  // a start in its warmup ends with aborted (it holds mutex)
    if (t_starting == p) return DEPZ_OK;  // from a callback of that start: it cannot wait for its end
    std::lock_guard<std::mutex> lock(p->mutex);
    return stop_under_mutex(p);
  });
}

DEPZ_API void depz_pipeline_release(depz_pipeline *p) {
  depz::detail::guarded_void([&] {
    // (one never started has nothing to wait for: it goes here, and its source with it, which then calls nobody)
    const auto was_started = [p] {
      std::lock_guard<std::mutex> q(p->qmu);
      return p->worker_started;
    };
    if (p != nullptr && (t_worker_of == p || (p->source->in_own_fanout() && was_started()))) {
      // from a stage's or a source's callback, or its source's fan-out: the last release joins this thread, so another
      // thread does it, and the callback returns
      depz::detail::pin_library();
      std::thread([p] { depz::detail::guarded_void([p] { release_pipeline(p); }); }).detach();
      return;
    }
    release_pipeline(p);
  });
}

}  // extern "C"

namespace {

// Pipeline.reset_camera_source: the live source closed and opened again while the
// worker runs; the reopen tried once more after 0.5 s. The caller holds the pipeline's mutex
// (pl), which is let go for the open (reopening): an open can hang.
depz_status reset_source_locked(depz_pipeline *p, bool &reopened, std::unique_lock<std::mutex> &pl) {
  reopened = false;
  if (p->state != depz_pipeline::State::running) return DEPZ_OK;  // before start, after stop
  depz_source *src = p->source.get();
  if (src->info.is_live == 0) return DEPZ_OK;  // a replay, a program's source that is not live
  // the flag, then the count: a worker that read the count after it sees the flag and
  // does not grab; one that read it before finds the count moved
  p->source_reset = true;
  p->source_resets++;
  {
    depz::detail::CallbackScope keep;  // a failed close is not the call's failure
    const depz_status closed = close_source_of(p);
    if (closed != DEPZ_OK)
      plog(p, DEPZ_LOG_ERROR,
           "source close during reset failed (non-fatal): " + StoredError::of_thread(closed).message);
    keep.finish(DEPZ_OK, "source.close");
  }
  // the open without the pipeline's mutex: it can hang (a camera that sends nothing), and
  // the pipeline answers meanwhile (info, get, stop: see depz_pipeline_stop)
  p->reopening = true;
  pl.unlock();
  depz_status s = depz_source_open(src);
  if (s != DEPZ_OK) {
    plog(p, DEPZ_LOG_WARNING, "reopen after camera reset failed - retrying once: " + StoredError::of_thread(s).message);
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    s = depz_source_open(src);
  }
  pl.lock();
  p->reopening = false;
  if (s != DEPZ_OK) return s;  // its failure as it is; the source stays closed
  p->source_reset = false;
  plog(p, DEPZ_LOG_INFO, "camera source reset (reopened device)");
  reopened = true;
  return DEPZ_OK;
}

// The worker's _handle_set_stream (a set of streams): on, with what each needs; off,
// refused while a stream that stays on needs it, unless cascade (those go off with it).
void set_streams_now(depz_pipeline *p, uint32_t streams, int32_t cascade) {
  uint32_t now = p->streams.load();
  uint32_t on = 0;
  for (uint32_t bit = 1; bit <= DEPZ_STREAM_CLOUD; bit <<= 1)
    if ((streams & bit) && !(now & bit)) on |= bit | stream_deps(bit);
  const uint32_t off = now & ~streams & ~on;
  uint32_t cascaded = 0;
  for (uint32_t bit = 1; bit <= DEPZ_STREAM_CLOUD; bit <<= 1) {
    if (!(off & bit)) continue;
    uint32_t downstream = 0;
    for (uint32_t d = 1; d <= DEPZ_STREAM_CLOUD; d <<= 1)
      if ((stream_deps(d) & bit) && ((now | on) & d) && !(off & d)) downstream |= d;
    if (downstream != 0 && !cascade)
      throw depz::detail::DepzError(DEPZ_E_INVALID_ARGUMENT, "a stream that stays on depends on it",
                                    "{\"stream\": " + std::to_string(bit) +
                                        ", \"depended_on_by\": " + std::to_string(downstream) + "}");
    cascaded |= downstream;
  }
  p->streams = ((now | on) & ~off) & ~cascaded;
}

}  // namespace

extern "C" {

DEPZ_API depz_status depz_pipeline_reset_camera_source(depz_pipeline *p, int32_t timeout_ms, int32_t *reopened) {
  return guarded([&]() -> depz_status {
    if (reopened != nullptr) *reopened = 0;
    if (p == nullptr) return depz::detail::null_argument("p");
    using Job = depz_pipeline::ResetJob;
    // the reset under way, or a new one this call runs
    std::shared_ptr<Job> job;
    bool runs = false;
    {
      std::lock_guard<std::mutex> lock(p->reset_mu);
      if (p->reset_job) {
        std::lock_guard<std::mutex> jl(p->reset_job->m);
        if (!p->reset_job->done) job = p->reset_job;
      }
      if (!job) {
        job = std::make_shared<Job>();
        p->reset_job = job;
        runs = true;
        // the previous reset's thread, done (its job was): ended before another starts
        if (p->reset_thread.joinable()) p->reset_thread.join();
      }
    }
    if (runs) {
      // The pipeline lives until the reset ends: its end joins the reset's thread
      // (reset_thread), so the thread holds no reference of it.
      auto run = [job, held = p]() {
        bool r = false;
        StoredError e;
        // The job ends under the pipeline's mutex: a stop (or start) that follows the reset
        // finds it done, so a call after a stop starts a new one (nothing, stopped) instead
        // of taking this one's result.
        std::unique_lock<std::mutex> pl(held->mutex);
        try {
          const depz_status s = reset_source_locked(held, r, pl);
          if (s != DEPZ_OK) e = StoredError::of_thread(s);
        } catch (const std::exception &x) {
          e = StoredError{DEPZ_E_INTERNAL, x.what(), "{}"};
          if (!pl.owns_lock()) pl.lock();  // (thrown during the open)
          held->reopening = false;
        }
        bool stopped = false;
        {
          std::lock_guard<std::mutex> lock(job->m);  // (a stop sets it under the pipeline's mutex, held here)
          stopped = job->stop_pending;
        }
        // Stopped while the open hung (depz_pipeline_stop): its close, here, before the call
        // returns; the source is not reopened then.
        if (stopped) {
          r = false;
          held->source->owned_by_pipeline = false;
          const depz_status closed = close_source_of(held);
          if (closed != DEPZ_OK)
            plog(held, DEPZ_LOG_ERROR, "source close after the reopen (stopped meanwhile) failed: " +
                                            StoredError::of_thread(closed).message);
        }
        std::lock_guard<std::mutex> lock(job->m);
        job->done = true;
        job->reopened = r;
        job->result = std::move(e);
        job->cv.notify_all();
      };
      if (timeout_ms < 0) {
        run();  // no limit: on this thread
      } else {  // an open cannot be interrupted: it goes on past the limit
        std::lock_guard<std::mutex> lock(p->reset_mu);
        try {
          p->reset_thread = std::thread([run = std::move(run)] {
            const depz::threads::Named thread_name(depz::threads::kReopen);
            run();
          });
        } catch (const std::system_error &x) {  // no thread (the system's limit): the job ends here, failed
          std::lock_guard<std::mutex> jl(job->m);
          job->done = true;
          job->result = StoredError{DEPZ_E_INTERNAL, std::string("the reopen's thread did not start: ") + x.what(), "{}"};
          job->cv.notify_all();
        }
      }
    }
    std::unique_lock<std::mutex> lock(job->m);
    auto done = [&] { return job->done; };
    if (timeout_ms < 0) job->cv.wait(lock, done);
    else if (!job->cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), done))
      return fail(DEPZ_E_TIMEOUT, "the camera source's reopen did not end within the time",
                  "{\"timeout_ms\": " + std::to_string(timeout_ms) + "}");
    if (job->result.code != DEPZ_OK) return job->result.raise();
    if (reopened != nullptr) *reopened = job->reopened ? 1 : 0;
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_pipeline_last_error(depz_pipeline *p, depz_error_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (p == nullptr) return depz::detail::null_argument("p");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    depz_error_t v{};
    v.struct_size = sizeof v;
    {
      std::lock_guard<std::mutex> lock(p->emu);
      v.code = p->last.code;
      depz::detail::copy_message(v.message, p->last.message);
    }
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_pipeline_info(depz_pipeline *p, depz_pipeline_info_t *out) {
  return guarded([&]() -> depz_status {
    if (p == nullptr) return depz::detail::null_argument("p");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    std::lock_guard<std::mutex> lock(p->mutex);
    depz_pipeline_info_t v{};
    v.struct_size = sizeof v;
    // the reference's is_running (its worker thread alive): not after a failure of the
    // source ended the worker, though stop() must still release the source
    bool worker_done = false, worker_detached_running = false;
    {
      std::lock_guard<std::mutex> qlock(p->qmu);
      worker_done = p->worker_done;
      worker_detached_running = p->worker_detached && !p->worker_exited;
    }
    // a worker stop() left detached still runs (N5; Python: is_alive)
    v.is_running = (p->state == depz_pipeline::State::running && !worker_done) || worker_detached_running ? 1 : 0;
    v.streams = p->streams.load();
    // the model, its engine and input: the depth stage's; without a model (or one of any
    // size: a classical matcher) the input is the canvas (Python: PipelineInfo.input_size)
    const ModelFields m = model_fields(p);
    if (depz_status bad = depz::detail::copy_text(v.model, m.model, "model")) return bad;
    if (depz_status bad = depz::detail::copy_text(v.variant, m.variant, "variant")) return bad;
    if (depz_status bad = depz::detail::copy_text(v.engine, m.engine, "engine")) return bad;
    depz::detail::copy_message(v.model_label, m.model_label);  // a display name: cut to fit
    v.mono_eye_applies = mono_eye_applies(p) ? 1 : 0;
    // the depth stage's (Python: DepthStage._pipeline_info); "metric" without one
    v.depth_scale_kind = DEPZ_DEPTH_SCALE_METRIC;
    for (const auto &st : p->stages)
      if (st->scopes != nullptr)
        if (const int32_t k = st->scopes->depth_scale_kind(); k >= 0) {
          v.depth_scale_kind = k;
          break;
        }
    v.input_width = m.input_w;
    v.input_height = m.input_h;
    // the depth stage's model facts and filters (Python: DepthStage._pipeline_info); the first
    // stage that gives them, as the model's fields above
    if (const auto f = pipeline_fields(p)) {
      v.max_disparity_px = f->max_disparity_px;
      v.disparity_offset_verified = f->disparity_offset_verified ? 1 : 0;
      v.filter_count = static_cast<int32_t>(f->filters.size());
    }
    // the active calibration's (Python: active_calibration.canvas_fit_mode, ._canvas_layout)
    {
      std::string fit_mode;
      std::optional<depz_canvas_layout_t> layout;
      depz::detail::pipeline_active_calibration_fields(p, fit_mode, layout);
      if (depz_status bad = depz::detail::copy_text(v.canvas_fit_mode, fit_mode, "canvas_fit_mode")) return bad;
      v.has_canvas_layout = layout ? 1 : 0;
      if (layout) {
        const depz_canvas_layout_t &l = *layout;
        v.canvas_layout_scale = l.scale;
        v.canvas_layout_valid_w = l.valid_w;
        v.canvas_layout_valid_h = l.valid_h;
        v.canvas_layout_pad_x = l.pad_x;
        v.canvas_layout_pad_y = l.pad_y;
        v.canvas_layout_eye_w = l.eye_w;
        v.canvas_layout_eye_h = l.eye_h;
        v.canvas_layout_frame_x = l.frame_x;
        v.canvas_layout_frame_y = l.frame_y;
        v.canvas_layout_frame_w = l.frame_w;
        v.canvas_layout_frame_h = l.frame_h;
        v.canvas_layout_right_shift_px = l.right_shift_px;
        v.canvas_layout_eye = l.eye;
        v.canvas_layout_canvas_width = l.canvas_width;
        v.canvas_layout_canvas_height = l.canvas_height;
        v.canvas_layout_is_view = l.is_view;
        v.canvas_layout_is_border_replicate = l.is_border_replicate;
      }
    }
    {
      std::lock_guard<std::mutex> mlock(p->mmu);  // the region: depz_pipeline_set_roi on the worker
      v.has_roi = p->has_roi ? 1 : 0;
      if (p->has_roi) {
        v.roi_x = p->roi.x;
        v.roi_y = p->roi.y;
        v.roi_w = p->roi.w;
        v.roi_h = p->roi.h;
        v.roi_frame_width = p->roi.frame_width;
      }
      v.has_canvas_intrinsics = p->has_intrinsics ? 1 : 0;
      if (p->has_intrinsics) {
        v.canvas_intrinsics_fx = p->intrinsics.fx;
        v.canvas_intrinsics_fy = p->intrinsics.fy;
        v.canvas_intrinsics_cx = p->intrinsics.cx;
        v.canvas_intrinsics_cy = p->intrinsics.cy;
      }
      if ((v.input_width <= 0 || v.input_height <= 0) && p->canvas_width > 0 && p->canvas_height > 0) {
        v.input_width = p->canvas_width;
        v.input_height = p->canvas_height;
      }
    }
    // what the depth stage's search reaches at this geometry; a monocular model has no such limit
    if (v.max_disparity_px > 0.0 && v.mono_eye_applies == 0) {
      const int32_t shift = v.has_canvas_layout != 0 ? v.canvas_layout_right_shift_px : 0;
      std::lock_guard<std::mutex> mlock(p->mmu);
      v.nearest_m = p->depth_px_m / (v.max_disparity_px + shift);
    }
    if (p->eyes_watch) v.eyes_view = p->eyes_watch->view();
    // no canvas built yet: the size it will have (outside mmu: the active calibration takes it)
    if (v.input_width <= 0 || v.input_height <= 0) {
      int32_t w = 0, h = 0;
      if (canvas_size_before_build(p, w, h)) {
        v.input_width = w;
        v.input_height = h;
      }
    }
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_pipeline_filter_at(depz_pipeline *p, int32_t i, depz_pipeline_filter_t *out) {
  return guarded([&]() -> depz_status {
    if (p == nullptr) return depz::detail::null_argument("p");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    std::lock_guard<std::mutex> lock(p->mutex);
    const auto f = pipeline_fields(p);
    const int32_t n = f ? static_cast<int32_t>(f->filters.size()) : 0;
    if (i < 0 || i >= n)
      return fail(DEPZ_E_INVALID_ARGUMENT, ("no filter " + std::to_string(i) + " in the chain").c_str(),
                  "{\"index\": " + std::to_string(i) + ", \"filter_count\": " + std::to_string(n) + "}");
    const auto &x = f->filters[static_cast<size_t>(i)];
    depz_pipeline_filter_t v{};
    v.struct_size = sizeof v;
    if (depz_status bad = depz::detail::copy_text(v.slug, x.slug, "slug")) return bad;
    depz::detail::copy_message(v.label, x.label);  // a display name: cut to fit
    if (depz_status bad = depz::detail::copy_text(v.operates_on, x.operates_on, "operates_on")) return bad;
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_pipeline_source_info(depz_pipeline *p, depz_source_info_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (p == nullptr) return depz::detail::null_argument("p");
    return depz_source_info(p->source.get(), out);
  });
}

DEPZ_API depz_status depz_pipeline_metrics(depz_pipeline *p, depz_pipeline_metrics_t *out) {
  return guarded([&]() -> depz_status {
    if (p == nullptr) return depz::detail::null_argument("p");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    const int64_t now = now_ns();
    sync_paused(p, now);
    // the source's drop-to-latest (a replay's, a camera's): the frames the consumer was too slow for
    int64_t source_drops = 0;
    if (const auto counted = p->source->counts()) source_drops = (*counted)[1];
    std::lock_guard<std::mutex> lock(p->mmu);
    const PipelineMetrics &m = p->metrics;
    const depz_pipeline_metrics_t v = m.frozen ? m.snapshot : live_metrics(p, m, source_drops, now);
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_replay_pause(depz_pipeline *p) {
  return guarded([&]() -> depz_status {
    depz::recording::Replay *r = nullptr;
    if (depz_status bad = replay_of(p, &r)) return bad;
    r->pause();
    sync_paused(p, now_ns());  // the values of this moment hold
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_replay_resume(depz_pipeline *p) {
  return guarded([&]() -> depz_status {
    depz::recording::Replay *r = nullptr;
    if (depz_status bad = replay_of(p, &r)) return bad;
    r->resume();
    sync_paused(p, now_ns());  // a new play session: from zero
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_replay_seek_us(depz_pipeline *p, int64_t pts_us) {
  return guarded([&]() -> depz_status {
    depz::recording::Replay *r = nullptr;
    if (depz_status bad = replay_of(p, &r)) return bad;
    const int64_t target = std::max<int64_t>(0, pts_us);
    return submit(
        p, "SeekCommand", depz_pipeline::kCommandTimeoutSlowS,
        [p, target] {
          seek_on_worker(p, [target](depz::recording::Replay &rp) { rp.seek_relative_us(target); });
          depz::base::seeked(p, target);  // Python: _last_pts_us = int(cmd.target_us)
          adopt_at_seek(p);  // the calibration in force at the target
        },
        true);
  });
}

DEPZ_API depz_status depz_replay_seek_frame(depz_pipeline *p, int64_t frame) {
  return guarded([&]() -> depz_status {
    depz::recording::Replay *r = nullptr;
    if (depz_status bad = replay_of(p, &r)) return bad;
    const auto count = static_cast<int64_t>(r->frame_count());
    if (frame < 0 || frame >= count)  // the reference's ValueError, before the worker
      return fail(DEPZ_E_INVALID_ARGUMENT, "the frame is outside the recording",
                  "{\"frame\": " + std::to_string(frame) + ", \"frame_count\": " + std::to_string(count) + "}");
    return submit(
        p, "SeekCommand", depz_pipeline::kCommandTimeoutSlowS,
        [p, frame] {
          seek_on_worker(p, [frame](depz::recording::Replay &rp) { rp.seek_frame(frame); });
          // Python: _last_pts_us = int(self._source._frame_pts[cmd.frame])
          depz::base::seeked(p, p->source->replay->frame_pts()[static_cast<size_t>(frame)]);
          adopt_at_seek(p);  // the calibration in force at the frame
        },
        true);
  });
}

DEPZ_API depz_status depz_replay_step(depz_pipeline *p, int32_t direction) {
  return guarded([&]() -> depz_status {
    depz::recording::Replay *r = nullptr;
    if (depz_status bad = replay_of(p, &r)) return bad;
    if (direction != 1 && direction != -1)
      return fail(DEPZ_E_INVALID_ARGUMENT, "a step is +1 or -1", "{\"direction\": " + std::to_string(direction) + "}");
    // Python: _handle_step_replay: the queue and the stages' state stay.
    return submit(
        p, "StepReplayCommand", depz_pipeline::kCommandTimeoutSlowS,
        [p, direction] {
          depz::base::drop_in_flight(p);  // _drain_inflight_for_rebuild: the frames from before the step
          p->source->replay->step(direction);
          std::lock_guard<std::mutex> lock(p->qmu);
          p->at_eof = false;
        },
        false);
  });
}

DEPZ_API depz_status depz_replay_status(depz_pipeline *p, depz_replay_status_t *out) {
  return guarded([&]() -> depz_status {
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    depz::recording::Replay *r = nullptr;
    if (depz_status bad = replay_of(p, &r)) return bad;
    depz_replay_status_t v{};
    v.struct_size = sizeof v;
    v.is_paused = r->is_paused() ? 1 : 0;
    {
      std::lock_guard<std::mutex> lock(p->qmu);
      v.at_eof = (p->at_eof && p->queue.empty()) ? 1 : 0;
    }
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_pipeline_set_streams(depz_pipeline *p, uint32_t streams, int32_t cascade) {
  return guarded([&]() -> depz_status {
    if (p == nullptr) return depz::detail::null_argument("p");
    if ((streams & ~kAllStreams) != 0) return fail(DEPZ_E_INVALID_ARGUMENT, "streams has bits of no stream");
    bool running;
    {
      std::lock_guard<std::mutex> lock(p->mutex);
      running = p->state == depz_pipeline::State::running;
    }
    if (!running) {  // no worker to race with: here
      set_streams_now(p, streams, cascade);
      return DEPZ_OK;
    }
    // Python: set_stream_enabled through _submit (_SetStreamEnabledCommand, the fast timeout)
    return submit(p, "SetStreamEnabledCommand", depz_pipeline::kCommandTimeoutFastS,
                  [p, streams, cascade] { set_streams_now(p, streams, cascade); }, false);
  });
}

}  // extern "C"
