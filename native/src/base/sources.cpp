// SPDX-License-Identifier: Apache-2.0
//
// Sources: a program's own (depz_source_create_custom), a recording
// (depz_source_create_recording: recording/replay.hpp), a live camera
// (depz_source_create_camera: sources/camera_capture.hpp).
#include <depz/depz.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <thread>
#include <cstring>
#include <string>
#include <string_view>
#include <tuple>
#include <limits>
#include <memory>
#include <utility>

#include <nlohmann/json.hpp>

#include "base/objects.hpp"
#include "cameras/camera_models.hpp"
#include "cameras/camera_specs.hpp"
#include "cameras/name_rule.hpp"
#include "common/abi.hpp"
#include "common/log.hpp"
#include "common/pin_library.hpp"
#include "geometry/calibration.hpp"
#include "platform/camera_controls.hpp"
#include "platform/camera_link.hpp"
#include "platform/camera_listing.hpp"
#include "platform/stand_in_camera.hpp"
#include "recording/replay.hpp"
#include "sources/camera_capture.hpp"
#include "sources/camera_scope.hpp"
#include "sources/decode.hpp"
#include "sources/picture_mark.hpp"
#include "sources/exposure_control.hpp"
#include "sources/frame_pictures.hpp"
#include "sources/white_balance.hpp"
#include "timing/timing_data.hpp"

using depz::detail::fail;
using depz::detail::guarded;

namespace {

depz_clock_domain clock_domain_code(const std::string &d) {
  if (d == "linux_monotonic") return DEPZ_CLOCK_LINUX_MONOTONIC;
  if (d == "windows_qpc") return DEPZ_CLOCK_WINDOWS_QPC;
  if (d == "macos_mach") return DEPZ_CLOCK_MACOS_MACH;
  return 0;
}


depz_frame_timing_t c_timing(const depz::timing::FrameTiming &t) {
  depz_frame_timing_t c{};
  c.struct_size = sizeof c;
  c.exposure_start_ns = t.exposure_start_ns;
  c.exposure_end_ns = t.exposure_end_ns;
  c.mid_exposure_ns = (t.exposure_start_ns + t.exposure_end_ns) / 2;
  c.exposure_ns = t.exposure_ns;
  c.row_time_ns = t.row_time_ns;
  c.timestamp_uncertainty_ns = t.timestamp_uncertainty_ns;
  c.exposure_uncertainty_ns = t.exposure_uncertainty_ns;
  c.clock_domain = clock_domain_code(t.clock_domain);
  c.time_source = t.time_source == "device_clock" ? DEPZ_TIME_DEVICE_CLOCK : DEPZ_TIME_ARRIVAL;
  c.has_utc_offset = t.utc_offset_ns.has_value() ? 1 : 0;
  c.utc_offset_ns = t.utc_offset_ns.value_or(0);
  c.rows = t.rows;
  c.has_gain = t.gain.has_value() ? 1 : 0;
  c.gain = t.gain.value_or(0.0);
  return c;
}

depz_status open_recording(depz_source &s, depz_source_info_t &out) {
  const depz::recording::ReplayInfo i = s.replay->open();
  out.struct_size = sizeof out;
  if (depz_status bad = depz::detail::copy_text(out.serial, i.serial, "serial")) return bad;
  if (depz_status bad = depz::detail::copy_text(out.name, i.name, "name")) return bad;
  if (depz_status bad = depz::detail::copy_text(out.camera_family, i.camera_family.value_or(""), "camera_family"))
    return bad;
  s.replay_family = i.camera_family.value_or("");
  out.width = i.width;
  out.height = i.height;
  out.fps = i.fps;
  out.is_live = 0;
  out.is_stereo = s.replay->is_mono() ? 0 : 1;
  if (depz_status bad = depz::detail::copy_text(out.clock_domain, i.clock_domain, "clock_domain")) return bad;
  if (depz_status bad = depz::detail::copy_text(out.fourcc, s.replay->fourcc(), "fourcc")) return bad;  // the recorded
  // At the start of a recording: the frame index, then the STEP line.
  namespace L = depz::detail::loggers;
  const depz_context *ctx = s.ctx.get();
  if (depz::detail::log_enabled(ctx, DEPZ_LOG_INFO)) {
    const size_t frames = s.replay->frame_count();
    if (frames > 0)
      depz::detail::log(ctx, DEPZ_LOG_INFO, L::mkv_source,
                        "indexed " + std::to_string(frames) + " frames in " + s.replay_path);
    depz::detail::log(ctx, DEPZ_LOG_INFO, L::mkv_source,
                      "STEP ok: replay-open: file=" + s.replay_path + " frames=" + std::to_string(frames) +
                          " size=" + std::to_string(i.width) + "x" + std::to_string(i.height) +
                          " sku=" + i.camera_family.value_or("-"));
  }
  return DEPZ_OK;
}

// What a source read of a frame: its bytes, moved in, and its timing.
void take_bytes(depz_frame &f, std::string &&payload, const std::optional<depz::timing::FrameTiming> &timing) {
  f.payload = std::move(payload);
  f.has_payload = true;
  if (timing) {
    f.timing = c_timing(*timing);
    f.has_timing = true;
  }
}

// A recording's next frame: its bytes and timing, its pictures to be decoded when asked for (the
// eyes turned for a Varius V).
depz_status grab_recording(depz_source &s, int32_t timeout_ms, depz::detail::Ref<depz_frame> &f) {
  depz::recording::Replay &r = *s.replay;
  std::optional<depz::recording::ReplayFrame> got = r.grab(timeout_ms);
  if (!got) {
    if (r.at_eof()) return fail(DEPZ_E_END_OF_STREAM, "the end of the recording");
    return fail(DEPZ_E_TIMEOUT, "no frame within the time");
  }
  depz::sources::FramePictures::Geometry g;
  g.fourcc = r.fourcc();
  std::tie(g.width, g.height) = r.stream_size();
  g.eyes = r.eye_layout();
  g.stereo = !r.is_mono();
  g.right_alone = r.right_eye_alone();
  f->pictures = std::make_unique<depz::sources::FramePictures>(std::move(g), s.info.is_stereo != 0,
                                                               depz::sources::FramePictures::Hooks{});
  take_bytes(*f.get(), std::move(got->payload), got->timing);
  f->timing_full = got->timing;
  f->device = got->device;
  f->record = got->record;
  f->source_sequence = got->sequence;
  f->info.pts_us = got->pts_us;
  f->info.source_frame_index = got->source_frame_idx;
  f->epoch = std::make_shared<const depz::recording::ReplayEpoch>(std::move(got->epoch));
  return DEPZ_OK;
}

// What goes with every write to this camera while `cap` streams.
depz::sources::ObservedWrites observed_writes(const depz_camera &c, depz::sources::CameraCapture &cap,
                                              const std::shared_ptr<depz::platform::CameraControls> &controls,
                                              const std::function<void(depz_log_level, const std::string &)> &log) {
  const depz::closed::BaseHooks *hooks = depz::closed::base_hooks();
  return {[&cap, controls](const std::string &name, double value) {
            return depz::sources::note_write(cap, *controls, name, value);
          },
          hooks != nullptr && hooks->exposure_after_automatic != nullptr
              ? hooks->exposure_after_automatic(c.camera_family) : nullptr,
          log};
}

// The SDK's automatic exposure in front of the control handle where the closed part offers it for this
// camera (CameraSource._open_auto_exposure): it runs unless the camera is in manual exposure. Else
// the camera's own automatic runs. The capture ends it before its stream closes.
void open_auto_exposure(depz_source &s, const std::shared_ptr<depz::platform::CameraControls> &controls,
                        const std::function<void(depz_log_level, const std::string &)> &log) {
  const depz::closed::BaseHooks *hooks = depz::closed::base_hooks();
  depz::sources::CameraCapture *cap = s.capture.get();
  const std::optional<depz::timing::TimingModel> model = cap->timing_model();
  if (hooks == nullptr || hooks->exposure_open == nullptr || !controls || !model || cap->anti_banding() == nullptr)
    return;
  if (s.stand_in && !s.stand_in_sdk_exposure) return;  // (tests: the stand-in's own switch decides)
  const depz_camera &c = *s.camera.get();
  depz::sources::ExposureOpen o;
  o.controls = controls;
  o.serial = c.serial;
  o.camera_family = c.camera_family;
  if (const depz::cameras::CameraModel *m = depz::cameras::camera_model_of_serial(c.serial)) o.lens_class = m->lens_class;
  o.cache_root = s.ctx->cache_root;
  o.model = &*model;
  o.anti_banding = cap->anti_banding();
  o.period_ns = static_cast<int64_t>(1e9 / s.mode->fps);
  o.stereo = s.mode->stereo;
  o.base = s.camera_base();
  o.right_alone = s.right_eye_alone();
  o.settings = s.exposure_settings;
  o.unproven = s.stand_in_sdk_exposure;
  o.writes = observed_writes(c, *cap, controls, log);
  o.decode_small = [cap, eyes = c.eyes, stereo = s.mode->stereo](std::string_view payload, std::vector<unsigned char> &luma,
                                                               int32_t &width, int32_t &height) {
    depz::sources::Gray g = depz::sources::decode_to_gray(payload, cap->fourcc(), cap->capture_width(),
                                                          cap->capture_height(), eyes, stereo, 8);
    luma = std::move(g.data);
    width = g.width;
    height = g.height;
    return !luma.empty();
  };
  o.log = log;
  try {
    cap->set_exposure(hooks->exposure_open(o));
  } catch (const std::exception &e) {
    log(DEPZ_LOG_WARNING, std::string("the camera's own automatic exposure stays: ") + e.what());
  }
}

// A live camera: its mode opened (CameraSource.open). The delivered frame:
// the capture's, or the output eye size asked for; each eye turned for a Varius V.
depz_status open_camera(depz_source &s, depz_source_info_t &out) {
  const depz_camera &c = *s.camera.get();
  const depz::cameras::ModeData &m = *s.mode;
  // pts_us goes on across a reopen of the source (R10-15), and so do the frames'
  // sequence and the counters a recording's stats say (CameraSource counts since it was made)
  const std::optional<int64_t> t0 = s.capture ? s.capture->t0_monotonic_ns() : std::nullopt;
  const std::array<int64_t, 3> before = s.capture ? s.capture->recording_stats() : std::array<int64_t, 3>{};
  const int64_t skipped_before = s.capture ? s.capture->skipped_at_start()[1] : 0;
  // the source holds its context as long as its capture
  auto log = [ctx = s.ctx.get()](depz_log_level level, const std::string &msg) {
    depz::detail::log(ctx, level, depz::detail::loggers::camera_source, msg);
  };
  // The control handle beside the stream (CameraSource.open: open_controls), opened once
  // the stream runs: its camera_not_found fails the open (closing the stream) or, while
  // the camera settles (Windows), is tried again with it; any other failure: the stream
  // runs without (the correction is then not kept in the camera).
  std::shared_ptr<depz::platform::CameraControls> controls;
  auto open_controls = [&](const std::string &node,
                           const depz::platform::ControlsDegraded &degraded) -> std::shared_ptr<depz::platform::CameraControls> {
    if (s.stand_in) return s.stand_in_open_controls ? s.stand_in_open_controls() : s.stand_in_controls;
    return depz::platform::open_camera_controls(node, c.serial, degraded);
  };
  // A family whose eyes get different colours from a stream that starts in manual white balance: every
  // try of the stream starts in automatic (CameraSource.open: started_unlocked). locked: the camera
  // was found locked, at any of the tries.
  const auto *hooks = depz::closed::base_hooks();
  const int32_t settle_frames = hooks != nullptr && hooks->white_balance_lock != nullptr ? c.spec->white_balance_settle_frames : 0;
  // a control of the family on this system (Windows: not one, a lock writes a temperature with it)
  size_t n_controls = 0;
  const depz::cameras::ControlData *const rows = depz::cameras::platform_controls(*c.spec, &n_controls);
  const bool lock_offered = std::any_of(rows, rows + n_controls, [](const depz::cameras::ControlData &row) {
    return std::string_view(row.name) == "white_balance_auto";
  });
  bool locked = false;
  std::string locked_node;
  auto unlock = [&](const std::string &node) {
    try {
      if (const auto handle = open_controls(node, {}); handle && hooks->white_balance_unlock(*handle)) {
        locked = true;
        locked_node = node;
      }
    } catch (const std::exception &e) {
      log(DEPZ_LOG_INFO, std::string("the white balance could not be read before the stream: ") + e.what());
    }
  };
  auto attach = [&](depz::sources::CameraCapture &cap) {
    controls.reset();
    controls = depz::sources::controls_or_none([&]() -> std::shared_ptr<depz::platform::CameraControls> {
      // macOS: a handle that opened degraded is said once per open (log_events.json camera-controls-degraded)
      return open_controls(cap.options().node, [&](const std::string &why) {
        depz::detail::log(s.ctx.get(), DEPZ_LOG_WARNING, depz::detail::loggers::darwin,
                          "native UVC controls unavailable: " + why);
      });
    }, [&](const std::string &why) {
      // CameraSource.open's warning: capture goes on, the camera's controls are not there
      log(DEPZ_LOG_WARNING, "camera-controls open failed for " + cap.options().node +
                                " - exposure/gain/etc. sliders will be unavailable (" + why + ")");
    });
    if (controls && settle_frames > 0) {
      const std::shared_ptr<depz::sources::WhiteBalanceLock> lock =
          hooks->white_balance_lock(controls, settle_frames, locked, lock_offered, log);
      controls = lock;
      cap.set_white_balance(lock);
    }
    if (const auto *h = depz::closed::base_hooks(); controls && h != nullptr && h->exposure_repair != nullptr)
      h->exposure_repair(*controls, observed_writes(c, cap, controls, log), c.serial, s.ctx->cache_root, log);
    cap.set_controls(controls);  // the frame timer follows the timing controls
  };
  auto options = [&]() {
    depz::sources::CaptureOptions o;
    // the USB port of the device that is opened: a camera found again may be on another one, and
    // another camera on its old one
    std::optional<std::string> usb_port = s.stand_in || c.usb_hold || c.by_port ? c.usb_port : std::nullopt;
    // found again by its serial at every open, and at every try of it (CameraSource.open; R10-20)
    // a descriptor's camera is the descriptor's (its handle keeps it); one of the usbfs
    // backend is found again by that backend's listing
    // a camera opened by its USB port (depz_camera_on_usb_port): the device on the port now
    o.node = s.stand_in || c.usb_hold
                 ? c.os_id
             : c.by_port ? depz::sources::resolve_port_os_id(
                               c.usb_port.value_or(""),
                               [usbfs = c.usbfs, port = c.usb_port.value_or("")]() -> std::optional<std::string> {
                                 if (auto d = depz::platform::video_device_on_port(port, usbfs)) return d->os_id;
                                 return std::nullopt;
                               })
                         : depz::sources::resolve_camera_os_id(
                               c.serial, c.os_id, [usbfs = c.usbfs, &usb_port, &c] {
                                 auto listed = attached_camera_handles(usbfs);
                                 usb_port = depz::sources::usb_port_of(c.serial, listed);
                                 return listed;
                               });
    o.t0_monotonic_ns = t0;
    o.frames_read_before = before[0];
    o.frames_skipped_before = skipped_before;
    o.without_time_before = before[2];
    {
      // a recording's fan-out from the new stream's first frame on (a reopen mid-recording)
      std::lock_guard<std::mutex> lock(s.capture_mu);
      o.fanout = s.capture_fanout;
    }
    o.serial = c.serial;
    o.mode_slug = m.slug;
    o.camera_family = c.camera_family;
    o.fourcc = m.fourcc;
    o.width = m.width;
    o.height = m.height;
    o.fps = m.fps;
    o.stereo = m.stereo;
    const std::optional<int> firmware =
        c.by_port ? c.port_firmware : depz::cameras::record_firmware(c.label, c.usb_serial);
    o.sends_strip = depz::cameras::sends_calibration_strip(*c.spec, firmware);
    o.check_right_eye = m.check_right_eye;
    o.frame_block = depz::cameras::frame_block::family_of(
        c.camera_family, c.eyes.rotations[0] != 0 || c.eyes.rotations[1] != 0, firmware);
    o.log = log;
    o.exposure_poll_ns = s.exposure_poll_ns;  // CameraSource(exposure_poll_s=...)
    // the camera's own frame records (an Odin's, Linux): the closed part's
    if (const auto *h = depz::closed::base_hooks(); h != nullptr && h->frame_records != nullptr) {
      auto open_records = h->frame_records;
      o.open_frame_records = [open_records](const std::string &node) {
        return open_records(node, [] { return depz::sources::host_clock_ns(); });
      };
    }
    // depz_config_t.camera_clock: the clock beside the stream unless it is off; the one read by
    // command (the closed part's) when it is on, or by default for the families the contract names
    const depz_switch clock = s.ctx->config.camera_clock;
    o.camera_clock = clock != DEPZ_SWITCH_OFF;
    const bool turned = c.eyes.rotations[0] != 0 || c.eyes.rotations[1] != 0;
    const bool by_default = depz::sources::command_clock_by_default(c.camera_family, turned);
    if (const auto *h = depz::closed::base_hooks();
        (clock == DEPZ_SWITCH_ON || (clock == DEPZ_SWITCH_DEFAULT && by_default)) &&
        h != nullptr && h->command_clock != nullptr && usb_port) {
      auto open_clock = h->command_clock;
      o.hold_command_clock = true;  // released at the end of this open
      const int64_t period = m.fps > 0 ? static_cast<int64_t>(1e9 / m.fps) : 0;
      o.open_command_clock = [open_clock, port = *usb_port, period](int64_t hz,
                                                                    std::function<void(const std::string &)> gave_up) {
        return open_clock(port, hz, period, std::move(gave_up));
      };
    }
    if (s.stand_in) s.stand_in(o);
    if (settle_frames > 0)
      o.open_stream = [&, open = o.open_stream](const depz::platform::StreamRequest &r) {
        unlock(r.os_id);
        return open ? open(r) : depz::platform::open_capture_stream(r);
      };
    return o;
  };
  // Windows: tried again while the camera settles after a close (platform_open_retry)
  std::unique_ptr<depz::sources::CameraCapture> opened;
  s.right_eye_given_up = false;
  try {
    opened = depz::sources::open_capture(
        options, s.stand_in_open_retry ? *s.stand_in_open_retry : depz::sources::platform_open_retry(), log, attach,
        [&](int restart) {
          s.right_eye_given_up = restart == depz::sources::kRightEyeRestarts;
          std::lock_guard<std::mutex> lock(s.capture_mu);
          return !s.starting_again || s.starting_again();
        });
    s.right_eye_given_up = false;  // (the last restart was good)
  } catch (...) {
    if (locked && lock_offered) {  // the camera keeps the lock it had; the start's own error is the one to tell
      try {
        if (const auto handle = open_controls(locked_node, {})) handle->set("white_balance_auto", 0);
      } catch (const std::exception &) {
      }
    }
    throw;
  }
  std::unique_ptr<depz::sources::CameraCapture> previous;  // closed already: let go outside the lock
  {
    std::lock_guard<std::mutex> lock(s.capture_mu);
    previous = std::exchange(s.capture, std::move(opened));
    // the fan-out as it is now: a recording that stopped or started during the open
    s.capture->set_fanout(s.capture_fanout);
  }
  previous.reset();
  {
    std::lock_guard<std::mutex> lock(s.controls_mu);
    s.controls = controls;
  }
  // CameraSource.open: the initial controls right after the control handle opened
  // (best effort: what fails is warned of and skipped; none without a handle)
  const depz::closed::BaseHooks *closed = depz::closed::base_hooks();
  if (!s.exposure_settings && closed != nullptr && closed->exposure_settings != nullptr)
    s.exposure_settings = closed->exposure_settings();
  using Values = depz::recording::ojson;
  const auto initial = [&](depz::platform::CameraControls &handle, depz::sources::ExposureSettings *own, const Values &values,
                           const depz::sources::ObservedWrites &with) {
    depz::sources::apply_initial_controls(handle, own, values,
                                          [&](const std::string &msg) { log(DEPZ_LOG_WARNING, msg); }, with);
  };
  // exposure_ms is the automatic exposure's own: written once that is there, in place of `exposure`
  Values later = Values::object();
  if (controls && !s.initial_controls_json.empty()) {
    Values values = Values::parse(s.initial_controls_json);
    if (values.contains("exposure_ms"))
      for (const char *name : {"exposure", "exposure_ms"})
        if (values.contains(name)) {
          later[name] = values[name];
          values.erase(name);
        }
    initial(*controls, s.exposure_settings.get(), values, observed_writes(c, *s.capture, controls, log));
  }
  open_auto_exposure(s, controls, log);
  if (!later.empty()) {
    const std::shared_ptr<depz::sources::ExposureControl> exposure = s.capture->exposure();
    if (exposure && exposure->owns("exposure_ms")) {
      later.erase("exposure");
      struct Row final : depz::sources::ExposureSettings {
        explicit Row(depz::sources::ExposureControl &t) : to(t) {}
        bool has(std::string_view name) const override { return name == "exposure_ms"; }
        void set(std::string_view name, double value) override {
          if (!to.set(std::string(name), value)) throw depz::detail::DepzError(DEPZ_E_UNAVAILABLE, "refused");
        }
        depz::sources::ExposureControl &to;
      } row(*exposure);
      initial(*controls, &row, later, {});
    } else {
      initial(*controls, nullptr, later, observed_writes(c, *s.capture, controls, log));
    }
  }
  s.capture->release_command_clock();
  int32_t w = s.capture->capture_width(), h = s.capture->capture_height();
  if (s.out_eye_w > 0) {
    w = m.stereo ? 2 * s.out_eye_w : s.out_eye_w;
    h = s.out_eye_h;
  }
  const auto [rw, rh] = depz::sources::rotated_size(w, h, c.eyes, m.stereo);
  out.struct_size = sizeof out;
  if (depz_status bad = depz::detail::copy_text(out.serial, c.serial, "serial")) return bad;
  if (depz_status bad = depz::detail::copy_text(out.name, c.name, "name")) return bad;
  if (depz_status bad = depz::detail::copy_text(out.camera_family, c.camera_family, "camera_family")) return bad;
  out.width = rw;
  out.height = rh;
  out.fps = m.fps;
  out.is_live = 1;
  out.is_stereo = s.camera_stereo() ? 1 : 0;
  // the clock of the capture library's frame times (Python: SourceInfo.clock_domain =
  // the backend's clock_domain: linux_monotonic, windows_dshow, macos_avfoundation), not
  // the timing's host clock (TIMING_CLOCK_DOMAIN)
  if (depz_status bad = depz::detail::copy_text(out.clock_domain, s.capture->clock_domain(), "clock_domain"))
    return bad;
  // the payload's format as the camera sends it (CameraSource.fourcc)
  if (depz_status bad = depz::detail::copy_text(out.fourcc, s.capture->fourcc(), "fourcc")) return bad;
  depz::detail::log(s.ctx.get(), DEPZ_LOG_INFO, depz::detail::loggers::camera_source,
                    "STEP ok: camera-open: os_id=" + c.os_id + " serial=" + c.serial + " mode=" + m.slug +
                        " size=" + std::to_string(rw) + "x" + std::to_string(rh));
  return DEPZ_OK;
}

// A live camera's latest frame: its bytes and timing, its pictures to be decoded when asked for
// (resized to the output eye, turned). A decode knows nothing of the source, which may be closed by then.
depz_status grab_camera(depz_source &s, int32_t timeout_ms, depz::detail::Ref<depz_frame> &f) {
  depz::sources::CameraCapture &cap = *s.capture;
  // the pump's failure (the stream stopped) is a status, never an exception out of the
  // caller's thread (the pipeline's worker would end the process)
  depz::sources::GrabResult r = depz::sources::grab_status(cap, timeout_ms);
  if (r.status != DEPZ_OK) return fail(r.status, r.message.c_str(), r.details);
  std::optional<depz::recording::RecFrame> &got = r.frame;
  const depz::cameras::ModeData &m = *s.mode;
  depz::sources::FramePictures::Geometry g;
  g.fourcc = cap.fourcc();
  g.width = cap.capture_width();
  g.height = cap.capture_height();
  if (s.out_eye_w > 0) {
    g.out_width = m.stereo ? 2 * s.out_eye_w : s.out_eye_w;
    g.out_height = s.out_eye_h;
  }
  g.eyes = s.camera->eyes;
  g.stereo = s.camera_stereo();
  g.right_alone = s.right_eye_alone();
  depz::sources::FramePictures::Hooks hooks;
  if (g.fourcc == "MJPG") hooks.damaged = cap.damage_counter();  // lost all the same
  if (got->setting)  // CameraSource._meter: the picture as delivered, in place
    if (const std::shared_ptr<depz::sources::ExposureControl> e = cap.exposure())
      hooks.decoded = [exposure = std::weak_ptr<depz::sources::ExposureControl>(e), t_ns = got->pts_us * 1000,
                       used = depz::sources::ExposureUsed{got->setting->first, got->setting->second},
                       rows = g.eyes.turned() ? 0 : depz::sources::marked_rows(got->payload), of = g.height](
                          const depz::sources::Bgr &img) {
        // rows the camera only fills up are not measured
        const int32_t seen = rows > 0 && rows < of ? img.height * rows / of : img.height;
        if (const auto on = exposure.lock())  // (one that was closed looks at nothing)
          on->observe({img.data.data(), img.width, seen, static_cast<ptrdiff_t>(img.width) * 3, 3}, t_ns, used);
      };
  f->pictures =
      std::make_unique<depz::sources::FramePictures>(std::move(g), s.info.is_stereo != 0, std::move(hooks));
  take_bytes(*f.get(), std::move(got->payload), got->timing);
  f->timing_full = got->timing;
  f->device = got->device;
  f->record = got->record;
  f->source_sequence = got->sequence;
  f->info.pts_us = got->pts_us;
  f->info.source_frame_index = -1;
  return DEPZ_OK;
}

}  // namespace

void depz_source::set_capture_fanout(std::function<void(const depz::recording::RecFrame &)> fn) {
  std::lock_guard<std::mutex> lock(capture_mu);
  capture_recorder = std::move(fn);
  install_fanouts_locked();
}

std::optional<int64_t> depz_source::capture_t0_monotonic_ns() const {
  std::lock_guard<std::mutex> lock(capture_mu);
  return capture ? capture->t0_monotonic_ns() : std::nullopt;
}

std::optional<int64_t> depz_source::capture_t0_utc_ns() const {
  std::lock_guard<std::mutex> lock(capture_mu);
  return capture ? capture->t0_utc_ns() : std::nullopt;
}

std::shared_ptr<const depz::geometry::Calibration> depz_source::base_calibration() const {
  if (replay) return replay->base_calibration();
  if (camera) return camera_base();  // the program's given base, else the camera's own
  std::lock_guard<std::mutex> lock(own_mu);
  return own_cal_base;
}

std::shared_ptr<const depz::geometry::Calibration> depz_source::active_calibration() const {
  if (replay) {
    if (auto c = replay->active_calibration()) return c;
    return replay->base_calibration();
  }
  if (kind == Kind::custom) {
    std::lock_guard<std::mutex> lock(own_mu);
    return own_cal_active;
  }
  return base_calibration();
}

depz_status depz_source::take_own_calibration(bool at_grab) {
  if (!own_calibration) return DEPZ_OK;
  std::shared_ptr<const depz::geometry::Calibration> cal;
  const depz_status s = own_calibration(cal);
  if (s == DEPZ_E_NOT_FOUND) return DEPZ_OK;  // unchanged
  if (s != DEPZ_OK) return s;
  if (!cal) return DEPZ_OK;  // unchanged
  // The eye layout is the open's while the source is open: a calibration of the other layout
  // is not adopted, and the pipeline's worker stops on it (calibration_malformed; porting.md "Its
  // calibration").
  if (at_grab && cal->is_stereo() != (info.is_stereo != 0)) {
    const bool was = info.is_stereo != 0, now = cal->is_stereo();
    return depz::detail::fail(DEPZ_E_CALIBRATION_MALFORMED,
                              (std::string("the source's calibration changed its eye layout (") +
                               (was ? "two eyes" : "one eye") + " -> " + (now ? "two eyes" : "one eye") + ")")
                                  .c_str(),
                              std::string("{\"calibration\": \"is_stereo\", \"was\": ") + (was ? "true" : "false") +
                                  ", \"now\": " + (now ? "true" : "false") + "}");
  }
  std::lock_guard<std::mutex> lock(own_mu);
  if (!own_cal_base) own_cal_base = cal;
  own_cal_active = std::move(cal);
  return DEPZ_OK;
}

void depz_source::set_own_recording(bool on) {
  if (on) {  // a new recording: its anchors asked again after its first frame's grab
    std::lock_guard<std::mutex> lock(own_mu);
    own_t0_known = {};
    own_t0_asked = false;
  }
  own_recording = on;
}

std::optional<int64_t> depz_source::own_t0_monotonic_ns() const {
  std::lock_guard<std::mutex> lock(own_mu);
  return own_t0_known[0];
}

std::optional<int64_t> depz_source::own_t0_utc_ns() const {
  std::lock_guard<std::mutex> lock(own_mu);
  return own_t0_known[1];
}

std::array<int64_t, 3> depz_source::capture_recording_stats() const {
  std::lock_guard<std::mutex> lock(capture_mu);
  return capture ? capture->recording_stats() : std::array<int64_t, 3>{};
}

int64_t depz_source::capture_skipped_at_start() const {
  std::lock_guard<std::mutex> lock(capture_mu);
  return capture ? capture->skipped_at_start()[0] : 0;
}

std::optional<depz_source::CaptureDamage> depz_source::capture_damage() const {
  std::lock_guard<std::mutex> lock(capture_mu);
  if (!capture || !capture->is_open()) return std::nullopt;
  const std::optional<depz::sources::Damage> d = capture->damage();
  if (!d) return std::nullopt;
  CaptureDamage out{d->words(), std::nullopt};
  if (d->starved()) {
    const depz::sources::CaptureOptions &o = capture->options();
    const depz::detail::DepzError e = d->error(o.serial, o.node, o.mode_slug);
    out.starved = StoredError{e.code(), e.what(), e.details()};
  }
  return out;
}

std::optional<std::array<int64_t, 3>> depz_source::counts() const {
  if (replay && replay->is_open()) return replay->counts();
  std::lock_guard<std::mutex> lock(capture_mu);  // a reopen replaces the capture
  if (capture && capture->is_open()) return capture->counts();
  return std::nullopt;
}

depz::sources::EyeLayout depz_source::eye_layout() const {
  if (replay) return replay->eye_layout();
  if (camera) return camera->eyes;
  return {};
}

int32_t depz_source::captured_rows() const {
  if (replay) return replay->stream_size().second;
  std::lock_guard<std::mutex> lock(capture_mu);
  return capture ? capture->capture_height() : 0;
}

std::shared_ptr<const depz::geometry::Calibration> depz_source::camera_base() const {
  if (!camera) return nullptr;
  {
    std::lock_guard<std::mutex> lock(base_mu);
    if (base_given) return base_given;
  }
  return camera->base ? camera->base->cal : nullptr;
}

// Whether the source has two eyes (Python: is_mono, inverted): the mode's
// eyes, and mono when the base calibration is (a mono one given to a stereo camera: the
// frame as it comes is the one eye; the sizes stay the mode's).
bool depz_source::camera_stereo() const {
  if (!mode || !mode->stereo) return false;
  const std::shared_ptr<const depz::geometry::Calibration> cal = camera_base();
  return !cal || cal->is_stereo();
}

bool depz_source::right_eye_alone() const {
  if (replay) return replay->right_eye_alone();
  if (!camera || !mode || mode->stereo) return false;
  const std::shared_ptr<const depz::geometry::Calibration> cal = camera_base();
  return (!cal || cal->is_stereo()) && depz::cameras::shows_right_eye(*mode, camera->eyes);
}

std::shared_ptr<depz::platform::CameraControls> open_own_camera_controls(const depz_camera &c) {
  if (depz::platform::is_stand_in(c.os_id)) {  // TESTS ONLY: the stand-in's, as its source's open takes it
    const std::optional<depz::platform::StandInCamera> st = depz::platform::stand_in_camera();
    if (!st || st->listed.serial != c.serial)
      throw depz::detail::DepzError(DEPZ_E_CAMERA_NOT_FOUND, "camera " + c.serial + " is not attached",
                                    nlohmann::json{{"serial", c.serial}}.dump());
    return depz::platform::open_stand_in_controls(*st, c.camera_family);
  }
  const std::string os_id =
      c.usb_hold ? c.os_id
                 : depz::sources::resolve_camera_os_id(c.serial, c.os_id,
                                                       [usbfs = c.usbfs] { return attached_camera_handles(usbfs); });
  return depz::platform::open_camera_controls(os_id, c.serial, [&](const std::string &why) {
    depz::detail::log(c.ctx.get(), DEPZ_LOG_WARNING, depz::detail::loggers::darwin,
                      "native UVC controls unavailable: " + why);
  });
}

bool depz_source::keeps_correction_store() const {
  if (camera && camera->read_only) return false;  // a usbfs camera: read only (no correction store)
  std::lock_guard<std::mutex> lock(base_mu);
  return correction_store;
}

std::shared_ptr<depz::platform::CameraControls> depz_source::camera_controls() const {
  std::lock_guard<std::mutex> lock(controls_mu);
  return controls;
}

void depz_source::close_controls() {
  std::shared_ptr<depz::platform::CameraControls> c;
  {
    std::lock_guard<std::mutex> lock(controls_mu);
    c = std::exchange(controls, nullptr);
  }
  if (c) c->close();  // a holder of it (a correction store) then reads none
}

namespace {
// The source whose fan-out callbacks this thread, its pump, is in.
thread_local const depz_source *t_in_fanout_of = nullptr;
struct InFanout {
  explicit InFanout(const depz_source *s) { t_in_fanout_of = s; }
  ~InFanout() { t_in_fanout_of = nullptr; }
  InFanout(const InFanout &) = delete;
  InFanout &operator=(const InFanout &) = delete;
};
}  // namespace

bool depz_source::in_own_fanout() const noexcept { return t_in_fanout_of == this; }

// Released in its own fan-out callback: the destructor waits for this very thread, the pump, which
// still uses the source after the callback. Another thread ends it: it waits for the callbacks
// (fanout_mu), then for the pump. The list is emptied here: nobody is called after the release.
void depz_source::last_release() noexcept {
  if (!in_own_fanout()) {
    delete this;
    return;
  }
  user_fanouts.clear();  // under fanout_mu, this thread's
  has_user_fanouts = false;
  depz::detail::guarded_void([this] {
    depz::detail::pin_library();
    std::thread([this] { delete this; }).detach();
  });
}

depz_source::~depz_source() {
  {  // no program's fan-out is called once the release began (a call in progress ends first)
    std::lock_guard<std::recursive_mutex> lock(fanout_mu);
    user_fanouts.clear();
    has_user_fanouts = false;
  }
  if (replay) {
    replay->close();
    return;
  }
  if (capture) {
    capture->close();
    close_controls();  // after the stream, as CameraSource.close
    return;
  }
  if (is_open && vt.close) depz::detail::call_extension("source.close", [&] { return vt.close(vt.user); });
  if (vt.release) vt.release(vt.user);
}

namespace {
// The source whose open, grab or close this thread is in, under its lock: a program's own source
// may close it from there (its callback), which must not wait for that lock.
thread_local const depz_source *t_in_source = nullptr;
struct InSource {
  const depz_source *before = t_in_source;
  explicit InSource(const depz_source *s) { t_in_source = s; }
  ~InSource() { t_in_source = before; }
  InSource(const InSource &) = delete;
  InSource &operator=(const InSource &) = delete;
};

// The source's lock for an open or a close: announced first, so a grab in a loop lets it in.
// Held already by this thread (a call from the source's own callback): nothing to take.
struct SourceLock {
  // lock_waiters raised while it waits, lowered however the wait ends (a throw included:
  // left raised, every later grab would wait for ever)
  struct Waiting {
    std::atomic<int> &n;
    explicit Waiting(std::atomic<int> &c) : n(c) { n++; }
    ~Waiting() { n--; }
    Waiting(const Waiting &) = delete;
    Waiting &operator=(const Waiting &) = delete;
  };
  std::unique_lock<std::mutex> lock;
  InSource in;  // after the lock: ended before it
  explicit SourceLock(depz_source &s) : in(&s) {
    if (in.before == &s) return;
    const Waiting waiting(s.lock_waiters);
    lock = std::unique_lock<std::mutex>(s.mutex);
  }
};
}  // namespace

bool depz_source::take_headerless() {
  std::lock_guard<std::mutex> lock(capture_mu);
  return capture && capture->take_headerless();
}

void depz_source::note_headerless_restart(int number) {
  depz::detail::log(ctx.get(), DEPZ_LOG_WARNING, depz::detail::loggers::camera_source,
                    "camera " + (camera->serial.empty() ? camera->os_id : camera->serial) +
                        ": the stream started without JPEG headers (its first " +
                        std::to_string(depz::sources::kHeaderlessFrames) + " frames): stopped and started again (" +
                        std::to_string(number) + " of " + std::to_string(depz::sources::kHeaderlessRestarts) + ")");
}

depz_status depz_source::grab_frame(int32_t timeout_ms, bool seal, depz_frame **out) {
  // an open or a close that waits for the lock goes first (lock_waiters): otherwise a
  // worker grabbing in a loop re-takes it at once, and the close waits for its turn
  // for as long as the scheduler likes (seen: 2 minutes)
  while (lock_waiters.load() > 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  std::lock_guard<std::mutex> lock(mutex);
  const InSource in(this);
  if (!is_open) {
    // CameraSource.grab: None between a close and a reopen (Pipeline.reset_camera_source
    // rides through it); a camera never opened is the caller's mistake
    if (kind == Kind::camera && was_opened)
      return fail(DEPZ_E_TIMEOUT, "the camera is closed: no frame until it is opened again");
    return fail(DEPZ_E_INVALID_STATE, "the source is not open");
  }
  depz::detail::Ref<depz_frame> f = depz::detail::Ref<depz_frame>::adopt(new depz_frame());
  depz_status s = DEPZ_OK;
  if (kind == Kind::recording) {
    if ((s = grab_recording(*this, timeout_ms, f)) != DEPZ_OK) return s;
  } else if (kind == Kind::camera) {
    while ((s = grab_camera(*this, timeout_ms, f)) != DEPZ_OK) {
      // CameraSource.grab: a stream without JPEG headers is closed and opened here (a pipeline
      // that runs on the source asks for it, and does it itself)
      if (s == DEPZ_E_TIMEOUT && !owned_by_pipeline.load())  // (a pipeline asks for it itself)
        if (const std::optional<CaptureDamage> d = capture_damage(); d && d->starved) return d->starved->raise();
      if (s != DEPZ_E_TIMEOUT || owned_by_pipeline.load() || !take_headerless() ||
          headerless_restarts >= depz::sources::kHeaderlessRestarts)
        return s;
      note_headerless_restart(++headerless_restarts);
      is_open = false;
      capture->close();
      close_controls();
      depz_source_info_t again{};
      if ((s = open_camera(*this, again)) != DEPZ_OK) return s;
      {
        std::lock_guard<std::mutex> info_lock(capture_mu);
        info = again;
      }
      is_open = true;
    }
    headerless_restarts = 0;
  } else {
    depz_image_t img{};
    img.struct_size = sizeof img;
    int64_t pts_us = 0;
    s = depz::detail::call_extension("source.grab", [&] { return vt.grab(vt.user, timeout_ms, &img, &pts_us); });
    if (s != DEPZ_OK) return s;
    if (img.format != DEPZ_PIX_BGR8) return fail(DEPZ_E_INVALID_ARGUMENT, "a source gives BGR8 pictures");
    if (img.data == nullptr || img.width <= 0 || img.height <= 0)
      return fail(DEPZ_E_INVALID_ARGUMENT, "an empty image");
    if (img.stride_bytes < static_cast<int64_t>(img.width) * 3)
      return fail(DEPZ_E_INVALID_ARGUMENT, "stride_bytes is less than a row");
    if (info.is_stereo && img.width % 2 != 0)
      return fail(DEPZ_E_INVALID_ARGUMENT, "a stereo picture of odd width");
    depz::sources::Bgr given;  // the source's buffer is its own again after this
    given.width = img.width;
    given.height = img.height;
    const size_t row = static_cast<size_t>(img.width) * 3;
    given.data.resize(row * static_cast<size_t>(img.height));
    for (int32_t y = 0; y < img.height; y++)
      std::memcpy(given.data.data() + row * static_cast<size_t>(y),
                  static_cast<const unsigned char *>(img.data) +
                      static_cast<size_t>(img.stride_bytes) * static_cast<size_t>(y),
                  row);
    f->pictures = std::make_unique<depz::sources::FramePictures>(std::move(given), info.is_stereo != 0);
    f->info.pts_us = pts_us;
    f->info.source_frame_index = -1;
    // its calibration at this frame; none: unchanged
    if ((s = take_own_calibration(true)) != DEPZ_OK) return s;
    if (own_payload && own_recording.load()) {  // the frame's own bytes (RawFrame.payload), recorded as they are
      // A failure: the frame is not recorded, the recording stops with it (the picture goes on)
      auto failed = [&](StoredError e) {
        if (f->payload_status != DEPZ_OK) return;  // the first one
        f->payload.clear();
        f->has_payload = false;
        f->payload_status = e.code;
        f->payload_message = std::move(e.message);
        f->payload_details = std::move(e.details);
      };
      const depz_status ps = own_payload(f->payload);
      if (ps != DEPZ_OK)
        failed(StoredError::of_thread(ps));
      else if (f->payload.empty())
        failed(StoredError{DEPZ_E_INVALID_ARGUMENT, "a source's payload gave no bytes", "{}"});
      else
        f->has_payload = true;
      bool ask = false;
      {
        std::lock_guard<std::mutex> own(own_mu);
        ask = own_t0 && !own_t0_asked;
        own_t0_asked = true;
      }
      if (ask) {  // the recording's first frame: its anchors, the monotonic one required
        std::array<std::optional<int64_t>, 2> known{};
        const depz_status ts = own_t0(known);
        if (ts != DEPZ_OK) {
          failed(StoredError::of_thread(ts));
          known = {};
        } else if (!known[0]) {
          failed(StoredError{DEPZ_E_UNAVAILABLE,
                             "the source's clock anchor (t0_monotonic_ns) is not known at the first frame",
                             R"({"missing": "t0_monotonic_ns"})"});
        }
        std::lock_guard<std::mutex> own(own_mu);
        own_t0_known = known;
      }
    }
  }
  // the sequence: a camera's is the capture's count, others count the grabs
  ++grabs;
  f->info.sequence = kind == Kind::camera ? f->source_sequence : grabs;
  if (kind == Kind::custom) f->source_sequence = f->info.sequence;
  f->info.eye = DEPZ_EYE_DEFAULT;
  if (seal) f->sealed = true;
  *out = f.give();
  return DEPZ_OK;
}

extern "C" {

DEPZ_API depz_status depz_source_create_camera(depz_camera *c, const char *mode_slug, int32_t out_eye_w,
                                               int32_t out_eye_h, depz_source **out) {
  return guarded([&]() -> depz_status {
    using json = nlohmann::json;
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (c == nullptr) return depz::detail::null_argument("c");
    const depz::cameras::FamilyData &spec = *c->spec;
    const depz::cameras::ModeData *mode = depz::platform::link_mode(c->os_id, spec);  // (an iPhone's MIDI camera has one)
    if (mode_slug == nullptr) {
      if (mode == nullptr) mode = &depz::cameras::default_mode(spec);
    } else if (mode != nullptr && std::string_view(mode_slug) == mode->slug) {
    } else if ((mode = depz::cameras::find_mode(spec, mode_slug)) == nullptr) {
      json offered = json::array();
      for (size_t i = 0; i < spec.n_modes; i++) offered.push_back(spec.modes[i].slug);
      if (const depz::cameras::ModeData *r = depz::cameras::removed_mode(spec, mode_slug))
        if (const auto refusal = depz::cameras::check_offered(spec, *r))
          return fail(DEPZ_E_MODE_NOT_OFFERED, refusal->message.c_str(), refusal->details);
      return fail(DEPZ_E_INVALID_ARGUMENT,
                  ("no mode " + std::string(mode_slug) + " of the " + spec.camera_family).c_str(),
                  json{{"mode", mode_slug}, {"offered", offered}}.dump());
    }
    if ((out_eye_w == 0) != (out_eye_h == 0) || out_eye_w < 0 || out_eye_h < 0)
      return fail(DEPZ_E_INVALID_ARGUMENT, "out_eye_w and out_eye_h: both 0 (the capture's size) or both above 0",
                  json{{"out_eye_w", out_eye_w}, {"out_eye_h", out_eye_h}}.dump());
    auto *s = new depz_source();
    s->ctx = depz::detail::Ref<depz_context>::share(c->ctx.get());
    s->kind = depz_source::Kind::camera;
    s->camera = depz::detail::Ref<depz_camera>::share(c);
    s->mode = mode;
    s->out_eye_w = out_eye_w;
    s->out_eye_h = out_eye_h;
    if (depz::platform::is_stand_in(c->os_id)) {  // TESTS ONLY: the stand-in camera's capture and controls
      // as the file says now; unset or of another camera since the listing: the camera is gone
      // at its open (ENODEV, as a camera unplugged since the scan)
      std::optional<depz::platform::StandInCamera> st = depz::platform::stand_in_camera();
      std::shared_ptr<const depz::platform::StandInCamera> camera;
      if (st && st->listed.serial == c->serial)
        camera = std::make_shared<const depz::platform::StandInCamera>(std::move(*st));
      s->stand_in = [camera](depz::sources::CaptureOptions &o) {
        o.open_stream = [camera](const depz::platform::StreamRequest &r) -> std::unique_ptr<depz::platform::CaptureStream> {
          if (!camera) throw depz::platform::errno_open_refusal(r, ENODEV, 1, depz::platform::errno_text(ENODEV));
          return depz::platform::open_stand_in_stream(r, *camera);
        };
        o.camera_clock = false;
        o.open_frame_records = nullptr;
        o.open_command_clock = nullptr;
      };
      // a handle of its own at every open (a close closes the one before)
      s->stand_in_sdk_exposure = camera && camera->sdk_exposure;
      const std::string family = c->camera_family;
      s->stand_in_open_controls = [camera, family]() -> std::shared_ptr<depz::platform::CameraControls> {
        return camera ? depz::platform::open_stand_in_controls(*camera, family) : nullptr;
      };
    }
    *out = s;
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_source_create_recording(depz_context *ctx, const char *path,
                                                  const depz_replay_options_t *opt, depz_source **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    if (path == nullptr) return depz::detail::null_argument("path");
    depz_replay_options_t o;
    depz_replay_options_init(&o);
    if (opt != nullptr) {
      if (opt->struct_size < sizeof(uint32_t)) return fail(DEPZ_E_UNSUPPORTED_VERSION, "opt->struct_size is not set");
      std::memcpy(&o, opt, std::min<size_t>(opt->struct_size, sizeof o));
      o.struct_size = sizeof o;
    }
    if (o.replay_mode != DEPZ_REPLAY_REALTIME && o.replay_mode != DEPZ_REPLAY_EVERY_FRAME)
      return fail(DEPZ_E_INVALID_ARGUMENT, "replay_mode is not a depz_replay_mode");
    depz::recording::ReplayOptions ro;
    ro.realtime = o.replay_mode == DEPZ_REPLAY_REALTIME;
    ro.loop = o.loop == DEPZ_SWITCH_ON;
    ro.pace = o.pace_playback != DEPZ_SWITCH_OFF;
    // the replay's records of the file's header, on the context's log (the source holds ctx:
    // it outlives the replay)
    auto log = [ctx](int level, const std::string &msg) {
      depz::detail::log(ctx, static_cast<depz_log_level>(level), depz::detail::loggers::mkv_source, msg);
    };
    auto replay = std::make_unique<depz::recording::Replay>(path, ro, log);  // refuses other schemas
    auto *s = new depz_source();
    s->ctx = depz::detail::Ref<depz_context>::share(ctx);
    s->kind = depz_source::Kind::recording;
    s->replay_mode = o.replay_mode;
    s->replay = std::move(replay);
    s->replay_path = path;
    *out = s;
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_source_create_custom(depz_context *ctx, const depz_source_vtable_t *vt,
                                               depz_source **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    if (vt == nullptr) return depz::detail::null_argument("vt");
    if (vt->struct_size < sizeof(uint32_t)) return fail(DEPZ_E_UNSUPPORTED_VERSION, "vt->struct_size is not set");
    depz_source_vtable_t v = depz::detail::read_vtable(vt);
    if (v.open == nullptr || v.grab == nullptr)
      return fail(DEPZ_E_INVALID_ARGUMENT, "a source needs open and grab");
    auto *s = new depz_source();
    s->ctx = depz::detail::Ref<depz_context>::share(ctx);
    s->kind = depz_source::Kind::custom;
    s->vt = v;
    void *user = v.user;
    if (auto *fn = v.payload) {  // the frame's own bytes, copied before the next grab
      s->own_payload = [fn, user](std::string &bytes) -> depz_status {
        const void *data = nullptr;
        size_t size = 0;
        const depz_status st = depz::detail::call_extension("source.payload", [&] { return fn(user, &data, &size); });
        if (st != DEPZ_OK) return st;
        bytes.clear();
        if (data != nullptr && size > 0) bytes.assign(static_cast<const char *>(data), size);
        return DEPZ_OK;  // (none: "a source's payload gave no bytes")
      };
    }
    if (auto *fn = v.t0) {  // the anchors of pts_us = 0
      s->own_t0 = [fn, user](std::array<std::optional<int64_t>, 2> &known) -> depz_status {
        depz_source_anchors_t t{};
        t.struct_size = sizeof t;
        const depz_status st = depz::detail::call_extension("source.t0", [&] { return fn(user, &t); });
        if (st != DEPZ_OK) return st;
        known[0] = t.has_t0_monotonic ? std::optional<int64_t>(t.t0_monotonic_ns) : std::nullopt;
        known[1] = t.has_t0_utc ? std::optional<int64_t>(t.t0_utc_ns) : std::nullopt;
        return DEPZ_OK;
      };
    }
    if (v.calibration) s->own_calibration = depz::detail::own_calibration_of(v.calibration, user);
    *out = s;
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_decode_bgr(const void *data, size_t size, const char *fourcc, int32_t width,
                                     int32_t height, const depz_decode_options_t *opt, depz_frame **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (data == nullptr && size > 0) return depz::detail::null_argument("data");
    if (fourcc == nullptr) return depz::detail::null_argument("fourcc");
    depz_decode_options_t o;
    depz_decode_options_init(&o);
    if (opt != nullptr) {
      if (opt->struct_size < sizeof(uint32_t)) return fail(DEPZ_E_UNSUPPORTED_VERSION, "opt->struct_size is not set");
      std::memcpy(&o, opt, std::min<size_t>(opt->struct_size, sizeof o));
      o.struct_size = sizeof o;
    }
    // FrameSource.decode_to_bgr: YUYV and NV12, else the bytes are read as MJPEG
    std::string fc(fourcc);
    for (char &ch : fc) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    if (fc != "YUYV" && fc != "NV12") fc = "MJPG";
    // only a decoded picture's eyes are put upright: bytes that do not decode are a
    // dropped frame whatever the layout; a picture with a layout it does not know is refused
    // (rotate_eyes' DepzError, thrown once the bytes decode)
    const depz::sources::EyeLayout eyes{{o.eye_rotations_deg[0], o.eye_rotations_deg[1]}, o.eyes_swapped != 0};
    const std::string_view bytes(static_cast<const char *>(data), data == nullptr ? 0 : size);
    depz::sources::Bgr img = depz::sources::decode_to_bgr(bytes, fc, width, height, eyes, o.is_stereo != 0);
    if (img.empty()) return fail(DEPZ_E_UNAVAILABLE, "the bytes do not decode (a dropped frame)");
    depz::detail::Ref<depz_frame> f = depz::detail::Ref<depz_frame>::adopt(new depz_frame());
    DepzImage im;  // the decoded pixels, moved in (no copy)
    im.kind = DEPZ_IMAGE_RAW;
    im.width = img.width;
    im.height = img.height;
    im.stride_bytes = img.width * 3;
    im.format = DEPZ_PIX_BGR8;
    im.data = std::move(img.data);
    f->images.push_back(std::move(im));
    f->sealed = true;
    *out = f.give();
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_source_open(depz_source *s) {
  return guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    const SourceLock lock(*s);
    if (s->is_open && s->kind != depz_source::Kind::recording) return DEPZ_OK;
    s->headerless_restarts = 0;
    s->is_open = false;  // a recording open already starts over (Replay::open closes it), as MkvSource.open
    depz_source_info_t info{};
    info.struct_size = sizeof info;
    depz_status st = s->kind == depz_source::Kind::recording ? open_recording(*s, info)
                     : s->kind == depz_source::Kind::camera
                         ? open_camera(*s, info)
                         : depz::detail::call_extension("source.open", [&] { return s->vt.open(s->vt.user, &info); });
    if (st != DEPZ_OK) return st;
    info.struct_size = sizeof info;
    info.clock_domain[sizeof info.clock_domain - 1] = '\0';  // a program's own source: its text, cut
    if (info.clock_domain[0] == '\0') std::memcpy(info.clock_domain, "unknown", sizeof "unknown");
    if (s->kind == depz_source::Kind::custom) {
      auto refuse = [&](const StoredError &e) -> depz_status {  // the open fails, the source closed again
        if (s->vt.close) depz::detail::call_extension("source.close", [&] { return s->vt.close(s->vt.user); });
        return e.raise();
      };
      // its payload's format (FrameSource.fourcc), upper-cased as source.fourcc.upper()
      const void *end = std::memchr(info.fourcc, '\0', sizeof info.fourcc);
      if (end == nullptr)
        return refuse(StoredError{DEPZ_E_INVALID_DATA, "a source's fourcc is not NUL-terminated within 8 bytes",
                                  R"({"fourcc": null})"});
      std::string fourcc(info.fourcc, static_cast<size_t>(static_cast<const char *>(end) - info.fourcc));
      for (const char ch : fourcc) {
        const auto u = static_cast<unsigned char>(ch);
        if (u < 0x80 && std::isalnum(u) != 0) continue;
        std::string shown = fourcc;  // (a byte that is no printable ASCII shown as '?')
        for (char &c : shown)
          if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) >= 0x7f) c = '?';
        return refuse(StoredError{DEPZ_E_INVALID_DATA, "a source's fourcc holds a character other than a letter or digit",
                                  "{\"fourcc\": " + depz::detail::json_string(shown) + "}"});
      }
      for (char &ch : fourcc) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
      std::memset(info.fourcc, 0, sizeof info.fourcc);
      std::memcpy(info.fourcc, fourcc.data(), fourcc.size());
      s->own_fourcc = fourcc;
      // its calibration (FrameSource.active_calibration), asked after every open; none
      // keeps the one in force (a reopen's)
      if (const depz_status cs = s->take_own_calibration(false); cs != DEPZ_OK)
        return refuse(StoredError::of_thread(cs));
      // FrameSource.is_mono (sources/base.py): a mono calibration makes the source mono
      std::lock_guard<std::mutex> own(s->own_mu);
      if (s->own_cal_active && !s->own_cal_active->is_stereo()) info.is_stereo = 0;
    }
    {
      std::lock_guard<std::mutex> info_lock(s->capture_mu);
      s->info = info;
    }
    s->is_open = true;
    s->was_opened = true;
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_source_grab(depz_source *s, int32_t timeout_ms, depz_frame **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (s == nullptr) return depz::detail::null_argument("s");
    if (s->owned_by_pipeline.load()) return fail(DEPZ_E_BUSY, "a pipeline runs on this source");
    return s->grab_frame(timeout_ms, true, out);
  });
}

DEPZ_API depz_status depz_source_close(depz_source *s) {
  return guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (s->in_own_fanout())
      return fail(DEPZ_E_INVALID_STATE, "a source cannot be closed inside its own fan-out callback: the close waits for it");
    const SourceLock lock(*s);
    if (!s->is_open) return DEPZ_OK;
    s->is_open = false;
    if (s->replay) {
      s->replay->close();
      return DEPZ_OK;
    }
    if (s->capture) {
      s->capture->close();
      s->close_controls();  // after the stream, as CameraSource.close
      return DEPZ_OK;
    }
    if (s->vt.close == nullptr) return DEPZ_OK;
    return depz::detail::call_extension("source.close", [&] { return s->vt.close(s->vt.user); });
  });
}

DEPZ_API depz_status depz_source_set_initial_controls_json(depz_source *s, const char *values_json) {
  return depz::detail::guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    return guarded([&]() -> depz_status {
      if (s->kind != depz_source::Kind::camera)
        return fail(DEPZ_E_INVALID_ARGUMENT, "initial controls are a live camera's (depz_source_create_camera)");
      const SourceLock lock(*s);
      if (s->is_open) return fail(DEPZ_E_INVALID_STATE, "the source is open: initial controls are given before it opens");
      std::string kept;
      if (values_json != nullptr) {
        const depz::recording::ojson v = depz::recording::ojson::parse(values_json, nullptr, false);
        if (v.is_discarded() || !v.is_object()) return fail(DEPZ_E_INVALID_ARGUMENT, "values_json is not a JSON object");
        if (!v.empty()) kept = v.dump();
      }
      s->initial_controls_json = std::move(kept);
      return DEPZ_OK;
    });
  });
}

DEPZ_API depz_status depz_source_set_exposure_poll_ns(depz_source *s, int64_t poll_ns) {
  return depz::detail::guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    return guarded([&]() -> depz_status {
      if (s->kind != depz_source::Kind::camera)
        return fail(DEPZ_E_INVALID_ARGUMENT, "the exposure poll is a live camera's (depz_source_create_camera)");
      if (poll_ns < 0)
        return fail(DEPZ_E_INVALID_ARGUMENT, "poll_ns is 0 or more", nlohmann::json{{"poll_ns", poll_ns}}.dump());
      const SourceLock lock(*s);
      if (s->is_open) return fail(DEPZ_E_INVALID_STATE, "the source is open: the exposure poll is given before it opens");
      s->exposure_poll_ns = poll_ns;
      return DEPZ_OK;
    });
  });
}

DEPZ_API depz_status depz_source_set_base_calibration(depz_source *s, const depz_calibration *cal,
                                                      int32_t has_correction_store) {
  return guarded([&]() -> depz_status {
    using json = nlohmann::json;
    if (s == nullptr) return depz::detail::null_argument("s");
    if (s->kind != depz_source::Kind::camera)
      return fail(DEPZ_E_INVALID_ARGUMENT, "a base calibration is given to a live camera's source (depz_source_create_camera)");
    if (has_correction_store != 0 && has_correction_store != 1)
      return fail(DEPZ_E_INVALID_ARGUMENT, "has_correction_store is 0 or 1",
                  json{{"has_correction_store", has_correction_store}}.dump());
    if (cal != nullptr && !cal->cal) return fail(DEPZ_E_INVALID_ARGUMENT, "cal holds no calibration");
    std::lock_guard<std::mutex> lock(s->mutex);
    if (s->is_open) return fail(DEPZ_E_INVALID_STATE, "the source is open: its base calibration is given before it opens");
    if (s->owned_by_pipeline.load())
      return fail(DEPZ_E_INVALID_STATE, "a pipeline runs on this source: its base calibration is given before");
    std::lock_guard<std::mutex> base_lock(s->base_mu);
    s->base_given = cal != nullptr ? cal->cal : nullptr;
    s->correction_store = cal == nullptr || has_correction_store == 1;  // NULL: the camera's own, with its store
    return DEPZ_OK;
  });
}

DEPZ_API void depz_source_release(depz_source *s) {
  depz::detail::guarded_void([&] {
    depz::detail::release(s);
  });
}

}  // extern "C"

namespace {

// The source's replay; nullptr with *status the failure: no source, or not a recording
// (invalid_argument). The callers test the pointer itself, so that the compiler sees it is not
// null where they use it (GCC 13 -O3 took a status test for a possibly-null pointer and warned
// -Wstringop-overflow on Replay::loop()'s atomic load: F-arm-13).
depz::recording::Replay *replay_of(const depz_source *s, depz_status *status) {
  *status = DEPZ_OK;
  if (s == nullptr) {
    *status = depz::detail::null_argument("s");
    return nullptr;
  }
  if (s->kind != depz_source::Kind::recording || !s->replay) {
    *status = fail(DEPZ_E_INVALID_ARGUMENT, "the source is not a recording");
    return nullptr;
  }
  return s->replay.get();
}

// A replay's control call: open (else invalid_state; closed_too: also before open), then fn.
template <class F>
depz_status replay_call(depz_source *s, F &&fn, bool closed_too = false) {
  return guarded([&]() -> depz_status {
    depz_status not_replay = DEPZ_OK;
    depz::recording::Replay *r = replay_of(s, &not_replay);
    if (r == nullptr) return not_replay;
    if (!closed_too && !r->is_open()) return fail(DEPZ_E_INVALID_STATE, "the recording is not open");
    fn(*r);
    return DEPZ_OK;
  });
}

depz_status source_calibration(const depz_source *s, bool active, depz_calibration **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (s == nullptr) return depz::detail::null_argument("s");
    std::shared_ptr<const depz::geometry::Calibration> cal;
    cal = active ? s->active_calibration() : s->base_calibration();  // (a program's: its latest / its first)
    if (!cal) {
      const char *why = s->kind == depz_source::Kind::custom ? "a program's own source has no calibration"
                        : s->kind == depz_source::Kind::recording
                            ? "the recording carries no calibration the build can read"
                            : "the camera's calibration is not read in this build";
      return fail(DEPZ_E_UNAVAILABLE, why);
    }
    auto *c = new depz_calibration();
    c->cal = std::move(cal);
    *out = c;
    return DEPZ_OK;
  });
}

}  // namespace

extern "C" {

DEPZ_API depz_status depz_source_replay_info(const depz_source *s, depz_replay_info_t *out) {
  return guarded([&]() -> depz_status {
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    depz_status not_replay = DEPZ_OK;
    depz::recording::Replay *r = replay_of(s, &not_replay);
    if (r == nullptr) return not_replay;
    depz_replay_info_t v{};
    v.struct_size = sizeof v;
    v.replay_mode = s->replay_mode;
    v.loop = r->loop() ? 1 : 0;
    v.frame_count = static_cast<int64_t>(r->frame_count());
    v.duration_us = r->duration_us();
    v.fps_measured = r->fps_measured().value_or(std::numeric_limits<double>::quiet_NaN());
    v.fps_target = r->fps_target();
    v.current_frame = r->current_frame();
    v.is_paused = r->is_paused() ? 1 : 0;
    v.at_eof = r->at_eof() ? 1 : 0;
    if (depz_status bad = depz::detail::copy_text(v.mode_slug, r->mode_slug(), "mode_slug")) return bad;
    v.eye_rotations_deg[0] = r->eye_layout().rotations[0];
    v.eye_rotations_deg[1] = r->eye_layout().rotations[1];
    v.eyes_swapped = r->eye_layout().swapped ? 1 : 0;
    v.stream_width = r->stream_size().first;
    v.stream_height = r->stream_size().second;
    v.is_mono = r->is_mono() ? 1 : 0;
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_source_base_calibration(const depz_source *s, depz_calibration **out) {
  return depz::detail::guarded([&]() -> depz_status {
    return source_calibration(s, false, out);
  });
}

DEPZ_API depz_status depz_source_active_calibration(const depz_source *s, depz_calibration **out) {
  return depz::detail::guarded([&]() -> depz_status {
    return source_calibration(s, true, out);
  });
}

DEPZ_API depz_status depz_source_replay_pause(depz_source *s) {
  return depz::detail::guarded([&]() -> depz_status {
    return replay_call(s, [](depz::recording::Replay &r) { r.pause(); }, true);
  });
}

DEPZ_API depz_status depz_source_replay_resume(depz_source *s) {
  return depz::detail::guarded([&]() -> depz_status {
    return replay_call(s, [](depz::recording::Replay &r) { r.resume(); }, true);
  });
}

DEPZ_API depz_status depz_source_replay_seek_us(depz_source *s, int64_t pts_us) {
  return depz::detail::guarded([&]() -> depz_status {
    return replay_call(s, [&](depz::recording::Replay &r) { r.seek_relative_us(pts_us); });
  });
}

DEPZ_API depz_status depz_source_replay_seek_frame(depz_source *s, int64_t frame) {
  return depz::detail::guarded([&]() -> depz_status {
    return replay_call(s, [&](depz::recording::Replay &r) { r.seek_frame(frame); });
  });
}

DEPZ_API depz_status depz_source_replay_step(depz_source *s, int32_t direction) {
  return depz::detail::guarded([&]() -> depz_status {
    return replay_call(s, [&](depz::recording::Replay &r) { r.step(direction); });
  });
}

DEPZ_API depz_status depz_source_replay_set_loop(depz_source *s, int32_t loop) {
  return guarded([&]() -> depz_status {
    depz_status not_replay = DEPZ_OK;
    depz::recording::Replay *r = replay_of(s, &not_replay);
    if (r == nullptr) return not_replay;
    r->set_loop(loop != 0);  // read at the end of the file: also before open, also playing
    return DEPZ_OK;
  });
}

}  // extern "C"

extern "C" {

DEPZ_API depz_status depz_source_info(const depz_source *s, depz_source_info_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    if (!s->is_open) return fail(DEPZ_E_INVALID_STATE, "the source is not open");
    depz_source_info_t v;
    {
      std::lock_guard<std::mutex> lock(s->capture_mu);
      v = s->info;
      v.is_frame_records_active = (s->capture && s->capture->frame_records_active()) ? 1 : 0;
    }
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

}  // extern "C"

// ---- the source's pump, any kind: its counters, anchors and fan-out --------------------------
// (FrameSource.stats, get_pump_stats, t0_monotonic_ns / t0_utc_ns, add_fanout / remove_fanout:
// the same for a camera and a recording)

namespace {

// A frame of the pump as the program's fan-out gets it: its bytes, time, timing; no pictures.
depz::detail::Ref<depz_frame> fanout_frame(const std::string &payload, int64_t pts_us, int64_t sequence,
                                           int64_t source_frame_index,
                                           const std::optional<depz::timing::FrameTiming> &timing,
                                           const std::optional<depz::timing::CameraFrameRecord> &record) {
  depz::detail::Ref<depz_frame> f = depz::detail::Ref<depz_frame>::adopt(new depz_frame());
  take_bytes(*f.get(), std::string(payload), timing);
  f->timing_full = timing;
  f->record = record;  // the camera's own frame record (an Odin's), as the grab's frame
  f->source_sequence = sequence;
  f->info.pts_us = pts_us;
  f->info.sequence = sequence;
  f->info.source_frame_index = source_frame_index;
  f->info.eye = DEPZ_EYE_DEFAULT;
  f->sealed = true;
  return f;
}

// Python: PumpedSource._fan_out: every callback, one that fails is logged and skipped.
// Called on the pump's thread with its frame lock held (the capture's, the replay's slot):
// a callback that adds or removes one must not reach that lock again (see add_fanout).
void call_user_fanouts(depz_source &s, depz_frame &f) {
  std::lock_guard<std::recursive_mutex> lock(s.fanout_mu);
  const InFanout in_fanout(&s);
  // the registrations as they were at this frame; one removed meanwhile (by a callback) is
  // not called; one added meanwhile: from the next frame
  const std::vector<depz_source::UserFanout> now = s.user_fanouts;
  for (size_t i = 0; i < now.size(); i++) {
    const depz_source::UserFanout u = now[i];
    // still there as often as up to here (the same (fn, user) twice: two registrations)
    const auto same = [&](const depz_source::UserFanout &o) { return o.fn == u.fn && o.user == u.user; };
    const auto before = std::count_if(now.begin(), now.begin() + static_cast<std::ptrdiff_t>(i) + 1, same);
    if (std::count_if(s.user_fanouts.begin(), s.user_fanouts.end(), same) < before) continue;
    const depz_status st = depz::detail::call_extension("source.fanout", [&] { return u.fn(u.user, &f); });
    if (st != DEPZ_OK)
      depz::detail::log(s.ctx.get(), DEPZ_LOG_ERROR, depz::detail::loggers::camera_source,
                        std::string("fanout callback raised (non-fatal): ") + depz_status_name(st));
  }
}

}  // namespace

bool depz_source::has_pump() const {
  if (kind == Kind::camera) return true;
  if (kind == Kind::recording) return replay_mode == DEPZ_REPLAY_REALTIME;
  return false;
}

void depz_source::install_fanouts_locked() {
  // A composite once anything feeds it. Once a program added a fan-out, every composite
  // calls the program's list (read at every frame) for good: adding or removing one then
  // never installs again, which from inside a callback would wait on the pump's own frame
  // lock. `user_feed_installed` is set before the composite that calls the list is given
  // to the pump: a callback runs only through such a composite, so it never installs.
  const bool users = user_fanouts_ever.load();
  const bool feeds = users || (kind == Kind::camera ? bool(capture_recorder) : bool(replay_recorder));
  user_feed_installed = users;
  if (kind == Kind::camera) {
    if (!feeds) {
      capture_fanout = {};
    } else {
      capture_fanout = [this, users, rec = capture_recorder](const depz::recording::RecFrame &r) {
        if (rec) rec(r);
        if (!users || !has_user_fanouts.load()) return;
        const depz::detail::Ref<depz_frame> f = fanout_frame(r.payload, r.pts_us, r.sequence, -1, r.timing, r.record);
        call_user_fanouts(*this, *f.get());
      };
    }
    if (capture) capture->set_fanout(capture_fanout);
  } else if (replay) {
    if (!feeds) {
      replay->set_fanout({});
      return;
    }
    replay->set_fanout([this, users, rec = replay_recorder](const depz::recording::ReplayFrame &r) {
      if (rec) rec(r);
      if (!users || !has_user_fanouts.load()) return;
      const depz::detail::Ref<depz_frame> f =
          fanout_frame(r.payload, r.pts_us, r.sequence, r.source_frame_idx, r.timing, r.record);
      call_user_fanouts(*this, *f.get());
    });
  }
}

bool depz_source::set_replay_recorder(std::function<void(const depz::recording::ReplayFrame &)> fn) {
  std::lock_guard<std::mutex> lock(capture_mu);
  replay_recorder = std::move(fn);
  install_fanouts_locked();
  return replay != nullptr && has_pump();
}

extern "C" {

DEPZ_API depz_status depz_source_stats(const depz_source *s, depz_source_stats_t *out) {
  return guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    depz_source_stats_t v{};
    v.struct_size = sizeof v;
    if (s->kind == depz_source::Kind::camera) {  // CameraSource.stats(); the others count nothing
      const std::array<int64_t, 3> c = s->capture_recording_stats();
      v.frames_captured = c[0];
      v.frames_lost = c[1];
      v.packets_without_time = c[2];
      v.frames_skipped_at_start = s->capture_skipped_at_start();
    }
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_source_pump_stats(depz_source *s, int64_t *grabbed, int64_t *dropped) {
  return guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    int64_t g = 1, d = 0;  // no pump: one per call (PumpedSource.get_pump_stats)
    if (s->has_pump()) {
      g = d = 0;
      const void *of = nullptr;
      std::optional<std::array<int64_t, 3>> now;
      {
        std::lock_guard<std::mutex> lock(s->capture_mu);
        if (s->replay && s->replay->is_open()) {
          of = s->replay.get();
          now = s->replay->counts();
        } else if (s->capture && s->capture->is_open()) {
          of = s->capture.get();  // a reopen's capture counts from 0
          now = s->capture->counts();
        }
      }
      std::lock_guard<std::mutex> lock(s->pump_mu);
      if (now) {
        if (of != s->pump_of || (*now)[0] < s->pump_seen[0] || (*now)[1] < s->pump_seen[1]) {
          s->pump_of = of;  // counted afresh
          s->pump_seen = {0, 0};
        }
        g = (*now)[0] - s->pump_seen[0];
        d = (*now)[1] - s->pump_seen[1];
        s->pump_seen = {(*now)[0], (*now)[1]};
      }
    }
    if (grabbed != nullptr) *grabbed = g;
    if (dropped != nullptr) *dropped = d;
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_source_anchors(const depz_source *s, depz_source_anchors_t *out) {
  return guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    depz_source_anchors_t v{};
    v.struct_size = sizeof v;
    std::optional<int64_t> mono, utc;
    if (s->kind == depz_source::Kind::camera) {  // none until the first frame
      mono = s->capture_t0_monotonic_ns();
      utc = s->capture_t0_utc_ns();
    } else if (s->replay) {  // MkvSource's ints: 0 before open and without the tag
      mono = s->replay->t0_monotonic_ns();
      utc = s->replay->t0_utc_ns();
    } else {  // a program's own source: what its t0 callback gave once a recording asked
      mono = s->own_t0_monotonic_ns();
      utc = s->own_t0_utc_ns();
    }
    v.has_t0_monotonic = mono ? 1 : 0;
    v.t0_monotonic_ns = mono.value_or(0);
    v.has_t0_utc = utc ? 1 : 0;
    v.t0_utc_ns = utc.value_or(0);
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

}  // extern "C"

namespace {

// The geometry a source decodes its own bytes with (FrameSource.decode_to_bgr / _gray).
struct DecodeGeometry {
  std::string fourcc;
  int32_t width = 0, height = 0;          // the capture size; 0: none known
  int32_t out_width = 0, out_height = 0;  // a camera's output eye size (both eyes); 0: as decoded
  depz::sources::EyeLayout eyes;
  bool stereo = true;
};

bool raw_fourcc(const std::string &fc) { return fc == "YUYV" || fc == "NV12"; }

// The source's geometry now; a status when it has none to decode with.
depz_status decode_geometry(const depz_source &s, DecodeGeometry &g) {
  if (s.kind == depz_source::Kind::camera) {
    // CameraSource: the capture's size and fourcc while open (none after close), the eye rotation from the
    // first open on
    const depz::cameras::ModeData &m = *s.mode;
    g.stereo = s.camera_stereo();  // as a grabbed frame is turned (grab_camera); the sizes are the mode's
    g.fourcc = m.fourcc;
    std::lock_guard<std::mutex> lock(s.capture_mu);
    if (s.capture) {
      g.fourcc = s.capture->fourcc();
      g.eyes = s.camera->eyes;
      if (s.capture->is_open()) {
        g.width = s.capture->capture_width();
        g.height = s.capture->capture_height();
        if (s.out_eye_w > 0) {
          g.out_width = m.stereo ? 2 * s.out_eye_w : s.out_eye_w;
          g.out_height = s.out_eye_h;
        }
      }
    }
  } else if (s.replay) {
    // MkvSource: FrameSource's decode with the recording's size, fourcc, rotation
    const depz::recording::Replay &r = *s.replay;
    g.fourcc = r.fourcc();
    g.eyes = r.eye_layout();
    g.stereo = !r.is_mono();
    if (r.is_open()) {
      g.width = r.stream_size().first;
      g.height = r.stream_size().second;
    }
  } else {
    return fail(DEPZ_E_UNAVAILABLE, "a program's own source has no bytes of its own to decode");
  }
  for (char &ch : g.fourcc) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  if (raw_fourcc(g.fourcc) && g.width <= 0) {
    if (s.kind == depz_source::Kind::recording) {
      const std::string message = "decode called before open() - no frame size available for raw " + g.fourcc + " decode";
      return fail(DEPZ_E_INVALID_STATE, message.c_str());
    }
    return fail(DEPZ_E_UNAVAILABLE, "the bytes do not decode (a dropped frame)");  // decode_raw at 0 x 0: None
  }
  return DEPZ_OK;
}

}  // namespace

extern "C" {

DEPZ_API depz_status depz_source_decode_bgr(const depz_source *s, const void *data, size_t size,
                                            depz_frame **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (s == nullptr) return depz::detail::null_argument("s");
    if (data == nullptr && size > 0) return depz::detail::null_argument("data");
    DecodeGeometry g;
    if (depz_status st = decode_geometry(*s, g)) return st;
    const std::string_view bytes(static_cast<const char *>(data), data == nullptr ? 0 : size);
    depz::sources::Bgr img = depz::sources::decode_to_bgr(bytes, g.fourcc, g.width, g.height, g.eyes, g.stereo,
                                                          g.out_width, g.out_height);
    if (img.empty()) return fail(DEPZ_E_UNAVAILABLE, "the bytes do not decode (a dropped frame)");
    depz::detail::Ref<depz_frame> f = depz::detail::Ref<depz_frame>::adopt(new depz_frame());
    DepzImage im;
    im.kind = DEPZ_IMAGE_RAW;
    im.width = img.width;
    im.height = img.height;
    im.stride_bytes = img.width * 3;
    im.format = DEPZ_PIX_BGR8;
    im.data = std::move(img.data);
    f->images.push_back(std::move(im));
    f->sealed = true;
    *out = f.give();
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_source_decode_gray(const depz_source *s, const void *data, size_t size,
                                             int32_t reduce, uint8_t *buf, size_t cap,
                                             int32_t *width, int32_t *height) {
  return guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (data == nullptr && size > 0) return depz::detail::null_argument("data");
    if (reduce != 1 && reduce != 2 && reduce != 4 && reduce != 8) {
      const std::string message = "reduce must be 1, 2, 4 or 8, got " + std::to_string(reduce);
      return fail(DEPZ_E_INVALID_ARGUMENT, message.c_str(), "{\"reduce\": " + std::to_string(reduce) + "}");
    }
    DecodeGeometry g;
    if (depz_status st = decode_geometry(*s, g)) return st;
    const std::string_view bytes(static_cast<const char *>(data), data == nullptr ? 0 : size);
    const depz::sources::Gray img =
        depz::sources::decode_to_gray(bytes, g.fourcc, g.width, g.height, g.eyes, g.stereo, reduce);
    if (img.empty()) return fail(DEPZ_E_UNAVAILABLE, "the bytes do not decode (a dropped frame)");
    if (width != nullptr) *width = img.width;
    if (height != nullptr) *height = img.height;
    if (buf == nullptr) return depz::detail::null_argument("buf");
    if (cap < img.data.size()) {
      const std::string message = "buf holds " + std::to_string(cap) + " bytes, the picture needs " +
                                  std::to_string(img.data.size());
      return fail(DEPZ_E_INVALID_ARGUMENT, message.c_str());
    }
    std::memcpy(buf, img.data.data(), img.data.size());
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_source_add_fanout(depz_source *s, depz_source_fanout_fn fn, void *user,
                                            int32_t *fans_out) {
  return guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (fn == nullptr) return depz::detail::null_argument("fn");
    {
      std::lock_guard<std::recursive_mutex> lock(s->fanout_mu);
      s->user_fanouts.push_back({fn, user});
      s->has_user_fanouts = true;
    }
    // A composite that calls the list in already (always so inside a callback): this one is
    // called from the next frame. Else (the first one: not on the pump's thread, nothing
    // calls back yet) one is installed; `ever` is set first, so that an install running
    // now either sees it or is followed by this one.
    s->user_fanouts_ever = true;
    if (!s->user_feed_installed.load()) {
      std::lock_guard<std::mutex> lock(s->capture_mu);
      s->install_fanouts_locked();
    }
    if (fans_out != nullptr) *fans_out = s->has_pump() ? 1 : 0;
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_source_remove_fanout(depz_source *s, depz_source_fanout_fn fn, void *user) {
  return guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (fn == nullptr) return depz::detail::null_argument("fn");
    // held while the callbacks run: once it is ours, this one is not running (from inside a
    // callback, on the pump's thread: recursive, ours already). The composite stays in (it
    // costs one check per frame); installing from here could wait on the pump's frame lock.
    std::lock_guard<std::recursive_mutex> lock(s->fanout_mu);
    auto &v = s->user_fanouts;
    for (auto it = v.begin(); it != v.end(); ++it)
      if (it->fn == fn && it->user == user) {
        v.erase(it);
        break;
      }
    s->has_user_fanouts = !v.empty();
    return DEPZ_OK;
  });
}

}  // extern "C"
