// SPDX-License-Identifier: Apache-2.0
//
// The replay of a recording: see replay.hpp. Python: depz_camera_sdk.sources.mkv_source.
#include "recording/replay.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>

#include "cameras/camera_models.hpp"
#include "cameras/camera_specs.hpp"
#include "common/abi.hpp"
#include "common/pynum.hpp"
#include "common/read_json.hpp"
#include "geometry/hooks.hpp"
#include "sources/decode.hpp"
#include "timing/exposure_model.hpp"
#include "common/u8path.hpp"
#include "common/thread_name.hpp"
#include "common/wake_on_time.hpp"

namespace depz::recording {

using depz::detail::DepzError;

namespace {

int64_t now_ns() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

const ojson *member(const ojson &o, std::string_view key) {
  if (!o.is_object()) return nullptr;
  auto it = o.find(std::string(key));
  return it == o.end() ? nullptr : &*it;
}

// A JSON number that is an integer (Python's int; a bool is one too), else none.
std::optional<int64_t> as_int(const ojson *v) {
  if (v == nullptr) return std::nullopt;
  if (v->is_number_integer()) return v->get<int64_t>();
  if (v->is_boolean()) return v->get<bool>() ? 1 : 0;
  return std::nullopt;
}

// The rate a capture-mode slug declares ("640x360@30/MJPG/stereo": 30); 30 without one.
double declared_fps(const std::string &slug) {
  const size_t at = slug.find('@');
  if (at == std::string::npos) return 30.0;
  std::string rate = slug.substr(at + 1);
  rate = rate.substr(0, rate.find('/'));
  // float() of the rate in the "C" locale; the default 30 when it is none
  double v = 0;
  return depz::cnum::parse(rate, &v) ? v : 30.0;
}

// The last packet of history with time <= pts_us; {} before the first.
ojson last_before(const std::vector<std::pair<int64_t, ojson>> &history, int64_t pts_us) {
  const ojson *latest = nullptr;
  for (const auto &[t, v] : history) {
    if (t > pts_us) break;
    latest = &v;
  }
  return latest ? *latest : ojson::object();
}

std::shared_ptr<const geometry::Calibration> build_calibration(const ojson &doc) {
  const auto *hooks = geometry::geometry_hooks();
  if (hooks == nullptr || hooks->calibration_from_json == nullptr) return nullptr;
  return std::shared_ptr<const geometry::Calibration>(hooks->calibration_from_json(recording_json(doc)));
}

}  // namespace

bool py_equal(const ojson &a, const ojson &b) {
  auto num = [](const ojson &v) { return v.is_number() || v.is_boolean(); };
  if (num(a) && num(b)) {
    if ((a.is_number_float()) || (b.is_number_float())) return a.get<double>() == b.get<double>();
    auto i = [](const ojson &v) -> depz::py::i128 {
      if (v.is_boolean()) return v.get<bool>() ? 1 : 0;
      if (v.is_number_unsigned()) return static_cast<depz::py::i128>(v.get<uint64_t>());
      return static_cast<depz::py::i128>(v.get<int64_t>());
    };
    return i(a) == i(b);
  }
  if (a.type() != b.type()) return false;
  if (a.is_object()) {
    if (a.size() != b.size()) return false;
    for (auto it = a.begin(); it != a.end(); ++it) {
      auto jt = b.find(it.key());
      if (jt == b.end() || !py_equal(it.value(), *jt)) return false;
    }
    return true;
  }
  if (a.is_array()) {
    if (a.size() != b.size()) return false;
    for (size_t k = 0; k < a.size(); k++)
      if (!py_equal(a[k], b[k])) return false;
    return true;
  }
  return a == b;
}

namespace {

// A file whose header is cut off by its end: libavformat reads no container from it.
void refuse_cut_header(const MkvReader &r, const std::string &path) {
  if (!r.header_cut()) return;
  throw DepzError(DEPZ_E_RECORDING_UNSUPPORTED, path + " is no DEPZ recording (its header is cut off)",
                  "{\"path\": " + depz::detail::json_string(path) + ", \"schema\": null}");
}

}  // namespace

Replay::Replay(std::string path, ReplayOptions options, ReplayLog log)
    : path_(std::move(path)), opt_(options), log_(std::move(log)) {
  loop_ = opt_.loop;
  // Looked at ahead: a file that is not there, cannot be read or holds no container (not Matroska, its
  // header cut off) is left to open(), which says why; a
  // recording of another schema (or without the schema tag) is refused here.
  // A file that is there and holds no container is logged once ("MkvSource: cannot open ... for metadata
  // pre-load"); one not there or unreadable is not.
  auto preload_failed = [&](const std::string &why) {
    if (log_) log_(DEPZ_LOG_ERROR, "MkvSource: cannot open " + path_ + " for metadata pre-load: " + why);
  };
  std::unique_ptr<MkvReader> r;
  try {
    r = std::make_unique<MkvReader>(path_);
  } catch (const DepzError &e) {
    if (e.code() == DEPZ_E_NOT_FOUND || e.code() == DEPZ_E_IO_ERROR) return;
    if (e.code() == DEPZ_E_RECORDING_UNSUPPORTED) {
      preload_failed(e.what());
      return;
    }
    throw;
  }
  if (r->header_cut()) {
    preload_failed("its header is cut off");
    return;
  }
  check_schema(r->tags(), path_);
  read_record(*r);
}

void Replay::check_readable() const {
  MkvReader r(path_);
  refuse_cut_header(r, path_);
  check_schema(r.tags(), path_);
}

void Replay::read_record(const MkvReader &r) {
  record_read_ = true;
  // The capture mode (its tag) with the record: a one-eye mode of a stereo camera makes the
  // source one-eye (is_mono) before the open (Python: MkvSource._read_camera_record).
  const auto mode = r.tags().find("CAPTURE_MODE");  // the tag as written (Python: container.metadata)
  recorded_mode_ = mode != r.tags().end() ? mode->second : std::string();
  for (const MkvAttachment &a : r.attachments()) {
    if (a.name != kCameraAttachment || a.data.empty()) continue;
    try {
      ojson doc = read_json<ojson>(a.data);
      if (doc.is_object())
        camera_ = std::move(doc);
      else if (log_)
        log_(DEPZ_LOG_WARNING, "attachment " + std::string(kCameraAttachment) +
                                   " parse failed (non-fatal): not a JSON object");
    } catch (const ojson::exception &e) {
      // not JSON (not UTF-8 included). The parser's text quotes the bytes it stopped at: escaped, a log
      // message is UTF-8.
      if (log_) {
        std::string why;
        for (const unsigned char ch : std::string(e.what())) {
          if (ch >= 0x20 && ch < 0x7f) {
            why += static_cast<char>(ch);
          } else {
            static const char hex[] = "0123456789abcdef";
            why += "\\x";
            why += hex[ch >> 4];
            why += hex[ch & 15];
          }
        }
        log_(DEPZ_LOG_WARNING, "attachment " + std::string(kCameraAttachment) + " parse failed (non-fatal): " + why);
      }
    }
    break;
  }
  if (camera_) {
    const ojson *cal = member(*camera_, "base_calibration");
    if (cal == nullptr || !cal->is_object()) {
      if (log_) log_(DEPZ_LOG_ERROR, "the recording's camera.json has no base_calibration");
    } else {
      try {
        base_ = build_calibration(*cal);
      } catch (const std::exception &e) {
        base_ = nullptr;  // frames still play
        if (log_) log_(DEPZ_LOG_ERROR, std::string("base calibration failed to deserialize: ") + e.what());
      }
    }
  }
  active_ = base_;
}

Replay::~Replay() { close(); }

bool Replay::right_eye_alone() const {
  if (!shows_right_eye_ || !is_mono()) return false;
  std::lock_guard<std::mutex> lock(mu_);
  return !active_ || active_->is_stereo();
}

bool Replay::is_mono() const {
  std::lock_guard<std::mutex> lock(mu_);
  // One eye per frame: the recorded capture mode is a one-eye mode (its slug without
  // "/stereo": a mono camera, or a single-eye mode of a stereo camera, whose calibration has
  // two eyes); without the tag, the calibration's (Python: MkvSource.is_mono).
  if (!recorded_mode_.empty()) {
    static constexpr std::string_view kStereo = "/stereo";
    return !(recorded_mode_.size() >= kStereo.size() &&
             recorded_mode_.compare(recorded_mode_.size() - kStereo.size(), kStereo.size(), kStereo) == 0);
  }
  if (active_) return !active_->is_stereo();
  // Without the geometry (an open-only build): the record's calibration has one camera
  // for a mono camera (FORMAT.md section 3).
  if (camera_) {
    const ojson *cal = member(*camera_, "base_calibration");
    const ojson *cams = cal ? member(*cal, "cameras") : nullptr;
    if (cams && cams->is_array() && cams->size() == 1) return true;
  }
  return false;
}

ReplayInfo Replay::open() {
  close();
  at_eof_ = false;
  bypass_ = false;
  slot_generation_.reset();
  frame_pts_.clear();
  frame_block_.clear();
  fps_measured_.reset();
  reader_ = std::make_unique<MkvReader>(path_);
  try {
    refuse_cut_header(*reader_, path_);
    check_schema(reader_->tags(), path_);  // the file may have changed since the constructor
  } catch (...) {
    reader_.reset();
    throw;
  }
  if (!record_read_) read_record(*reader_);  // not readable at construction, readable now
  const std::optional<size_t> video = reader_->video_track();
  if (!video) {
    reader_.reset();
    throw DepzError(DEPZ_E_RECORDING_UNSUPPORTED, path_ + ": no video stream - not a DEPZ recording",
                    "{\"path\": " + depz::detail::json_string(path_) + ", \"schema\": " + std::to_string(kSchema) + "}");
  }
  video_ = *video;
  const MkvTrack &vt = reader_->tracks()[video_];
  fourcc_ = (vt.codec == "rawvideo" && (vt.fourcc == "YUY2" || vt.fourcc == "yuy2")) ? "YUYV" : "MJPG";
  tags_ = reader_->tags();
  const RecordingInfo tags = depz::recording::recording_info(tags_, std::nullopt);
  t0_host_ns_ = tags.t0_host_ns;
  t0_utc_ns_ = tags.t0_utc_ns;
  clock_domain_ = tags.clock_domain;
  timing_clock_domain_ = tags.timing_clock_domain;
  mode_slug_ = tags.capture_mode.value_or("");
  fps_target_ = declared_fps(mode_slug_);

  // The tracks, each in file order.
  tracks_.clear();
  for (std::string_view title : kTracks) {
    std::vector<std::tuple<uint64_t, int64_t, ojson>> found;
    for (size_t i = 0; i < reader_->tracks().size(); i++) {
      const MkvTrack &t = reader_->tracks()[i];
      if (t.kind != TrackKind::subtitle || t.title != title) continue;
      for (const MkvBlock &b : reader_->blocks(i)) {
        try {
          found.emplace_back(b.offset, b.time_ms * 1000, read_json<ojson>(reader_->read(b)));
        } catch (const ojson::exception &) {
          // a packet that is not JSON: skipped
        }
      }
    }
    std::stable_sort(found.begin(), found.end(),
                     [](const auto &a, const auto &b) { return std::get<0>(a) < std::get<0>(b); });
    std::vector<std::pair<int64_t, ojson>> packets;
    for (auto &[off, t, v] : found) packets.emplace_back(t, std::move(v));
    tracks_.emplace_back(std::string(title), std::move(packets));
  }
  auto dicts = [&](size_t track) {
    std::vector<std::pair<int64_t, ojson>> out;
    for (const auto &p : tracks_[track].second)
      if (p.second.is_object()) out.push_back(p);
    return out;
  };
  cal_history_ = dicts(Track::calibration);
  controls_history_ = dicts(Track::camera_controls);
  pipeline_history_ = dicts(Track::pipeline);
  const ojson *base_doc = camera_ ? member(*camera_, "base_calibration") : nullptr;
  base_packets_.assign(cal_history_.size(), false);
  for (size_t k = 0; k < cal_history_.size(); k++) {
    const ojson *c = member(cal_history_[k].second, "calibration");
    base_packets_[k] = base_doc != nullptr && !base_doc->is_null() && c != nullptr && py_equal(*c, *base_doc);
  }
  built_.assign(cal_history_.size(), nullptr);
  unbuildable_.assign(cal_history_.size(), false);

  // frame_timing: {rel_us: (FrameTiming, device, record)}; a packet that does not read is skipped
  frame_timing_.clear();
  const std::string domain = timing_clock_domain_.value_or(clock_domain_);
  for (const auto &[rel, obj] : tracks_[Track::frame_timing].second) {
    if (!obj.is_object()) continue;
    timing::FrameTiming t;
    bool ok = true;
    int64_t *ints[] = {&t.exposure_start_ns, &t.exposure_end_ns, &t.exposure_ns, &t.row_time_ns,
                       &t.timestamp_uncertainty_ns, &t.exposure_uncertainty_ns};
    for (size_t k = 0; k < 6 && ok; k++) {
      auto v = as_int(member(obj, kTimingFields[k]));
      ok = v.has_value();
      if (ok) *ints[k] = *v;
    }
    const ojson *utc = member(obj, "utc_offset_ns");
    const ojson *src = member(obj, "time_source");
    if (!ok || utc == nullptr || src == nullptr || !src->is_string() || !(utc->is_null() || as_int(utc))) continue;
    if (!utc->is_null()) t.utc_offset_ns = as_int(utc);
    t.time_source = src->get<std::string>();
    if (const ojson *rows = member(obj, "rows")) {  // optional: absent in a file of before 2026-12-04 (0)
      auto r = as_int(rows);
      if (!r) continue;
      t.rows = static_cast<int32_t>(*r);
    }
    if (const ojson *gain = member(obj, "gain"); gain && !gain->is_null()) {  // optional: since 0.7.0
      if (!gain->is_number()) continue;
      t.gain = gain->get<double>();
    }
    const ojson *cd = member(obj, "clock_domain");
    t.clock_domain = (cd && cd->is_string()) ? cd->get<std::string>() : domain;
    std::optional<timing::UvcFrameTime> device;
    const ojson *dev = member(obj, "device");
    if (dev && !dev->is_null() && !(dev->is_object() && dev->empty())) {
      if (!dev->is_object() || dev->size() != kDeviceFields.size()) continue;
      timing::UvcFrameTime d;
      auto u32 = [&](std::string_view k, std::optional<uint32_t> &out) {
        const ojson *v = member(*dev, k);
        if (v == nullptr) return false;
        if (v->is_null()) return true;
        auto i = as_int(v);
        if (!i) return false;
        out = static_cast<uint32_t>(*i);
        return true;
      };
      auto s = as_int(member(*dev, "sequence")), b = as_int(member(*dev, "buffer_ns")),
           h = as_int(member(*dev, "headers"));
      const ojson *complete = member(*dev, "complete");
      const ojson *sh = member(*dev, "sync_host_ns");
      if (!s || !b || !h || complete == nullptr || sh == nullptr || !u32("pts", d.pts) ||
          !u32("first_data_stc", d.first_data_stc) || !u32("eof_stc", d.eof_stc) || !u32("sync_stc", d.sync_stc))
        continue;
      d.sequence = *s;
      d.buffer_ns = *b;
      d.headers = *h;
      d.complete = complete->is_boolean() ? complete->get<bool>() : as_int(complete).value_or(0) != 0;
      if (!sh->is_null()) d.sync_host_ns = as_int(sh);
      device = d;
    }
    std::optional<timing::CameraFrameRecord> record;
    const ojson *rec = member(obj, "frame_record");
    if (rec && !rec->is_null() && !(rec->is_object() && rec->empty())) {
      if (!rec->is_object() || rec->size() != kRecordFields.size()) continue;
      auto f = as_int(member(*rec, "frame")), c = as_int(member(*rec, "counter")),
           e = as_int(member(*rec, "exposure_lines")), l = as_int(member(*rec, "frame_length_lines"));
      if (!f || !c || !e || !l) continue;
      record = timing::CameraFrameRecord{*f, *c, *e, *l};
    }
    frame_timing_[rel] = {t, device, record};
  }

  // the pauses: (paused_at, resumed_at, skip_us); frame period int(round(1e6 / fps))
  pauses_.clear();
  const int64_t frame_us = static_cast<int64_t>(depz::py::round_half_even(1000000.0 / (fps_target_ != 0 ? fps_target_ : 30.0)));
  std::optional<int64_t> paused_at;
  for (const auto &[rel, obj] : tracks_[Track::recording_track].second) {
    const ojson *p = member(obj, "paused");
    if (p == nullptr || !p->is_boolean()) continue;
    if (p->get<bool>() && !paused_at) {
      paused_at = rel;
    } else if (!p->get<bool>() && paused_at) {
      pauses_.emplace_back(*paused_at, rel, std::max<int64_t>(0, rel - *paused_at - frame_us));
      paused_at.reset();
    }
  }

  // the container's duration (Python: int(container.duration); 0 when it says none)
  duration_us_ = reader_->duration_us().value_or(0);
  // the frame index
  const auto &video_blocks = reader_->blocks(video_);
  for (size_t k = 0; k < video_blocks.size(); k++) {
    if (video_blocks[k].size == 0) continue;
    frame_pts_.push_back(video_blocks[k].time_ms * 1000);
    frame_block_.push_back(k);
  }
  if (frame_pts_.size() > 1) {
    const int64_t span = frame_pts_.back() - frame_pts_.front();
    if (span > 0) fps_measured_ = static_cast<double>(frame_pts_.size() - 1) * 1000000.0 / static_cast<double>(span);
  }

  {
    std::lock_guard<std::mutex> lock(mu_);
    next_ = 0;
    sequence_ = 0;
    current_idx_ = -1;
    active_ = base_;
    active_index_ = -1;
    active_correction_.reset();
    current_controls_ = last_before(controls_history_, 0);
    current_pipeline_ = last_before(pipeline_history_, 0);
    pace_reset();
  }

  stream_w_ = vt.width;
  stream_h_ = vt.height;
  ReplayInfo info;
  std::string serial, name;
  if (camera_) {
    const ojson *s = member(*camera_, "serial");
    const ojson *n = member(*camera_, "name");
    if (s && s->is_string()) serial = s->get<std::string>();
    if (n && n->is_string()) name = n->get<std::string>();
  }
  if (name.empty()) name = u8::str(u8::path(path_).filename());
  const cameras::CameraModel *cm = cameras::camera_model_of_serial(serial);
  if (cm) info.camera_family = cm->camera_family;
  // A recording made in a mode the SDK no longer offers (a crop of the sensor's picture, or
  // squeezed unevenly) is refused: the camera's calibration does not map onto its frames by a
  // scale (MkvSource._refuse_removed_mode: by the capture-mode tag, else - a recording
  // without one, or with a slug the family does not know - by the frame size).
  if (const cameras::FamilyData *spec = cm ? cameras::spec_of_recording(cm->camera_family, mode_slug_) : nullptr) {
    const cameras::ModeData *hit = cameras::removed_mode(*spec, mode_slug_);
    if (hit == nullptr && cameras::find_mode(*spec, mode_slug_) == nullptr) {
      const bool stereo = !is_mono();
      for (size_t i = 0; i < spec->n_removed && hit == nullptr; i++) {
        const cameras::ModeData &m = spec->removed[i];
        if (m.width == vt.width && m.height == vt.height && m.stereo == stereo) hit = &m;
      }
    }
    if (hit != nullptr) {
      if (auto refusal = cameras::check_offered(*spec, *hit, path_ + ": recorded in a mode the SDK no longer offers")) {
        reader_.reset();
        throw DepzError(DEPZ_E_MODE_NOT_OFFERED, refusal->message, refusal->details);
      }
    }
  }
  // by the model and the firmware number the record names (a record without one was made on a
  // firmware that turned no sensor)
  eyes_ = cameras::eye_layout(cm, camera_ ? int_or_none(member(*camera_, "firmware")) : std::nullopt);
  shows_right_eye_ = false;
  if (const cameras::FamilyData *spec = cm ? cameras::spec_of_recording(cm->camera_family, mode_slug_) : nullptr)
    if (const cameras::ModeData *m = cameras::find_mode(*spec, mode_slug_))
      shows_right_eye_ = cameras::shows_right_eye(*m, eyes_);
  block_family_ = nullptr;
  block_model_.reset();
  blocks_at_.reset();
  if (cm != nullptr && fourcc_ == "MJPG" && camera_) {
    block_family_ = cameras::frame_block::family_of(
        cm->camera_family, cm->eye_rotations_deg[0] != 0 || cm->eye_rotations_deg[1] != 0,
        int_or_none(member(*camera_, "firmware")));
    block_stereo_ = !is_mono();
    if (block_family_ != nullptr && fps_target_ > 0)
      block_model_ = timing::timing_model(cm->camera_family, fourcc_, stream_h_, block_stereo_,
                                          static_cast<int64_t>(1e9 / fps_target_));
  }
  const auto [dw, dh] = sources::rotated_size(stream_w_, stream_h_, eyes_, !is_mono());
  info.name = name;
  info.serial = serial;
  info.width = dw;
  info.height = dh;
  info.fps = fps_measured_.value_or(fps_target_);
  info.clock_domain = clock_domain_;

  stop_ = false;
  if (opt_.realtime) {
    std::lock_guard<std::mutex> lock(slot_mu_);
    latest_.reset();
    pump_exited_ = false;
    pump_error_ = nullptr;
    pump_ = std::thread([this] { pump(); });
  }
  return info;
}

void Replay::close() {
  {
    std::lock_guard<std::mutex> lock(slot_mu_);
    stop_ = true;
    pace_generation_++;
    slot_cv_.notify_all();
  }
  if (pump_.joinable()) pump_.join();
  if (reader_ != nullptr) paused_ = false;  // a pause ends with its open; one made while closed is the next open's
  reader_.reset();
}

RecordingInfo Replay::recording_info() const {
  std::optional<std::string> cam;
  if (camera_) cam = camera_->dump();
  return depz::recording::recording_info(tags_, cam);
}

ojson Replay::tracks_json() const {
  ojson out = ojson::object();
  for (const auto &[title, packets] : tracks_) {
    ojson list = ojson::array();
    for (const auto &[t, v] : packets) list.push_back(ojson::array({t, v}));
    out[title] = std::move(list);
  }
  return out;
}

int64_t Replay::active_calibration_index() const {
  std::lock_guard<std::mutex> lock(mu_);
  return active_index_;
}
std::optional<std::array<double, 4>> Replay::active_correction() const {
  std::lock_guard<std::mutex> lock(mu_);
  return active_correction_;
}
std::shared_ptr<const geometry::Calibration> Replay::base_calibration() const { return base_; }
std::shared_ptr<const geometry::Calibration> Replay::active_calibration() const {
  std::lock_guard<std::mutex> lock(mu_);
  return active_;
}
Replay::Epoch Replay::active_epoch() const {
  std::lock_guard<std::mutex> lock(mu_);
  return Epoch{active_ ? active_ : base_, active_index_, active_correction_, current_pipeline_};
}
ojson Replay::recorded_camera_controls() const {
  std::lock_guard<std::mutex> lock(mu_);
  return current_controls_;
}
ojson Replay::recorded_pipeline() const {
  std::lock_guard<std::mutex> lock(mu_);
  return current_pipeline_;
}

// Python: _advance_calibration_to and _advance_recorded_to (under mu_).
void Replay::advance_to(int64_t pts_us) {
  int64_t chosen = -1;
  for (size_t k = 0; k < cal_history_.size(); k++) {
    if (cal_history_[k].first <= pts_us) chosen = static_cast<int64_t>(k);
    else break;
  }
  if (chosen < 0) {
    active_ = base_;
    active_index_ = -1;
    active_correction_.reset();
  } else {
    const auto k = static_cast<size_t>(chosen);
    const ojson &packet = cal_history_[k].second;
    const ojson *corr = member(packet, "correction");
    active_correction_.reset();
    if (corr) active_correction_ = recorded_correction(*corr);
    const ojson *cal = member(packet, "calibration");
    if (base_packets_[k]) {
      active_ = base_;
      active_index_ = -1;
    } else if (cal == nullptr || !cal->is_object()) {
      // a packet without a calibration: the previous one stays in force
    } else if (!unbuildable_[k]) {
      if (!built_[k] && geometry::geometry_hooks() != nullptr) {
        try {
          built_[k] = build_calibration(*cal);
        } catch (const std::exception &) {
          unbuildable_[k] = true;  // a bad packet never regresses a good earlier one
        }
      }
      if (!unbuildable_[k]) {
        active_ = built_[k];
        active_index_ = chosen;
      }
    }
  }
  current_controls_ = last_before(controls_history_, pts_us);
  current_pipeline_ = last_before(pipeline_history_, pts_us);
}

bool Replay::set_fanout(std::function<void(const ReplayFrame &)> fn) {
  if (!opt_.realtime) return false;
  std::lock_guard<std::mutex> lock(slot_mu_);
  fanout_ = std::move(fn);
  return true;
}

std::array<int64_t, 3> Replay::counts() const { return {read_.load(), dropped_.load(), untimed_.load()}; }

ReplayFrame Replay::to_frame(size_t index) {
  const MkvBlock &b = reader_->blocks(video_)[index];
  ReplayFrame f;
  f.payload = reader_->read(b);
  f.pts_us = b.time_ms * 1000;
  f.sequence = ++sequence_;
  advance_to(f.pts_us);
  f.epoch = ReplayEpoch{active_ ? active_ : base_, active_index_, active_correction_, current_pipeline_};
  auto it = std::lower_bound(frame_pts_.begin(), frame_pts_.end(), f.pts_us);
  const auto idx = static_cast<int64_t>(it - frame_pts_.begin());
  if (it != frame_pts_.end() && *it == f.pts_us) current_idx_ = idx;
  else if (idx > 0) current_idx_ = idx - 1;
  f.source_frame_idx = current_idx_;
  auto t = frame_timing_.find(f.pts_us);
  if (t != frame_timing_.end()) std::tie(f.timing, f.device, f.record) = t->second;
  else untimed_++;
  if (block_model_) read_block(index, f);
  read_++;
  return f;
}

std::optional<int64_t> Replay::camera_sequence(size_t index) const {
  const auto t = frame_timing_.find(reader_->blocks(video_)[index].time_ms * 1000);
  if (t == frame_timing_.end() || !std::get<1>(t->second)) return std::nullopt;
  return std::get<1>(t->second)->sequence;
}

void Replay::read_block(size_t index, ReplayFrame &f) {
  namespace fb = cameras::frame_block;
  const auto take = [&](size_t i, std::string_view payload) {
    int64_t steps = 1;
    if (i > 0)
      if (const auto now = camera_sequence(i), before = camera_sequence(i - 1); now && before) steps = *now - *before;
    const auto block = fb::of_jpeg(payload);
    return blocks_.take(steps, block).believed ? block : std::nullopt;
  };
  if (!blocks_at_ || *blocks_at_ + 1 != index) {
    // after a jump: the pictures before it say whether this one's block is to be believed, as without the jump
    blocks_ = {};
    for (size_t i = index - std::min<size_t>(index, static_cast<size_t>(fb::kSettleFrames) + 1); i < index; i++)
      take(i, reader_->read(reader_->blocks(video_)[i]));
  }
  blocks_at_ = index;
  const auto block = take(index, f.payload);
  if (!block || !f.timing || f.record) return;  // (a record: the timing was made with the camera's own already)
  const int64_t frame = camera_sequence(index).value_or(static_cast<int64_t>(index));
  if (const auto own = fb::exposure_of(*block, *block_family_, block_stereo_, *block_model_, frame)) {
    timing::take_exposure(*f.timing, *own);
    f.record = own->record;
  }
}

int64_t Replay::paused_between(int64_t a, int64_t b) const {
  int64_t s = 0;
  for (const auto &[paused, resumed, skip] : pauses_)
    if (a <= paused && resumed <= b) s += skip;
  return s;
}

// When the frame of pts_us is due: on one clock that starts with the anchor frame, so that
// the lateness of single frames never adds up (a sleep of 37 ms takes 47 on Windows and may
// on macOS: with every late frame as the new anchor a recording played at 0.8 of its speed).
// Catching up is never a burst: a frame is due half its recorded gap after the one before
// at the earliest. Under mu_; the wait itself is not (wait_due), so that the replay's other
// calls (its calibration, a seek, a pause) are never held up by a paced frame.
std::optional<int64_t> Replay::pace_deadline(int64_t pts_us) {
  if (!opt_.pace) return std::nullopt;
  const int64_t now = clock_now();
  if (!pace_t0_wall_ns_) {
    pace_t0_wall_ns_ = now;
    pace_t0_pts_us_ = pts_us;
    return std::nullopt;
  }
  int64_t due_ns = pace_due_ns(pts_us);
  if (pace_out_wall_ns_) due_ns = std::max(due_ns, *pace_out_wall_ns_ + pace_gap_ns(pts_us) / 2);
  if (due_ns - now <= 1000000) return std::nullopt;
  return due_ns;
}

// The place of pts_us on the pacing clock (set: pace_t0_*), without the recorded pauses.
int64_t Replay::pace_due_ns(int64_t pts_us) const {
  const int64_t t0_pts = *pace_t0_pts_us_;
  return *pace_t0_wall_ns_ + (pts_us - t0_pts - paused_between(t0_pts, pts_us)) * 1000;
}

// The recorded gap from the frame that went out last; one of 30 a second when there is none.
int64_t Replay::pace_gap_ns(int64_t pts_us) const {
  if (!pace_out_pts_us_) return 33000000;
  return std::max<int64_t>(0, pts_us - *pace_out_pts_us_ - paused_between(*pace_out_pts_us_, pts_us)) * 1000;
}

void Replay::pace_reset() {
  pace_t0_wall_ns_.reset();
  pace_t0_pts_us_.reset();
  pace_out_wall_ns_.reset();
  pace_out_pts_us_.reset();
}

int64_t Replay::clock_now() const { return test_now_ ? test_now_() : now_ns(); }

void Replay::clock_sleep(int64_t ns) const {
  if (test_sleep_)
    test_sleep_(ns);
  else
    sleep_ns(ns);
}

// Windows' own sleep ends on its timer tick, up to 15.6 ms late; the high-resolution timer
// (Windows 10 1803) within about 1 ms. A system without it sleeps as before.
void Replay::sleep_ns(int64_t ns) {
#ifdef _WIN32
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
  if (HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                            TIMER_MODIFY_STATE | SYNCHRONIZE)) {
    LARGE_INTEGER due;
    due.QuadPart = -std::max<int64_t>(1, ns / 100);  // relative, in 100 ns
    const bool slept = SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE) &&
                       WaitForSingleObject(timer, INFINITE) == WAIT_OBJECT_0;
    CloseHandle(timer);
    if (slept) return;
  }
#endif
  std::this_thread::sleep_for(std::chrono::nanoseconds(ns));
}

// Sleeps until the frame is due (in slices of at most 50 ms); false when a seek moved the
// replay meanwhile (the generation changed) or it stops. A wait that wakes late is caught
// when the frame goes out (paced_out_locked), with whatever else delayed it.
bool Replay::wait_due(const Due &due) {
  const int64_t due_ns = *due.at_ns;
  const wake::OnTime on_time;
  for (int64_t now = clock_now(); due_ns - now > 1000000; now = clock_now()) {
    if (stop_ || pace_generation_.load() != due.generation) return false;
    clock_sleep(wake::nap_ns(due_ns - now));
  }
  return !(stop_ || pace_generation_.load() != due.generation);
}

// The frame of due has just gone out (into the slot, or returned by grab); under mu_.
// Lateness is measured here, not when the wait ends: between the two the frame is read and
// made (to_frame), the fan-out runs (a Python callback waits for the GIL) and the thread may
// be descheduled. Up to about one frame late, the clock stays and the next frames make it
// up. Later than that it was a stall (a reader that stopped, a slow disk): the frame is the
// new anchor, the time is not caught up, and the next frame comes its recorded gap after
// it. Not after a seek (the generation changed) nor a resume (it dropped the anchor).
void Replay::paced_out_locked(const Due &due) {
  if (!opt_.pace || pace_generation_.load() != due.generation || !pace_t0_wall_ns_) return;
  const int64_t now = clock_now();
  if (now - pace_due_ns(due.pts_us) > std::clamp<int64_t>(pace_gap_ns(due.pts_us), 20000000, 50000000)) {
    pace_t0_wall_ns_ = now;
    pace_t0_pts_us_ = due.pts_us;
  }
  pace_out_wall_ns_ = now;
  pace_out_pts_us_ = due.pts_us;
}

// The next packet's index and when it is due; none at the end. Under mu_.
std::optional<Replay::Due> Replay::pick_locked(bool &may_rewind) {
  const auto &blocks = reader_->blocks(video_);
  while (true) {
    while (next_ < blocks.size() && blocks[next_].size == 0) next_++;
    if (next_ < blocks.size()) {
      const size_t i = next_++;
      return Due{i, pace_deadline(blocks[i].time_ms * 1000), pace_generation_.load(), blocks[i].time_ms * 1000};
    }
    if (loop_ && may_rewind && !frame_pts_.empty()) {
      // The loop's wrap: a reposition, not a seek - no frame through a pause (R10-17).
      may_rewind = false;
      const int64_t now = clock_now();
      int64_t last_ns = now;  // when the pass's last frame was due, unless the replay stalled there
      if (pace_t0_wall_ns_ && std::llabs(now - pace_due_ns(frame_pts_.back())) <= 20000000)
        last_ns = pace_due_ns(frame_pts_.back());
      reposition_locked(0);  // the slot keeps the pass's last frame (pump: no moved())
      // A paced loop goes on as one recording (Python: _pace_loop_wrap): the next pass's first
      // frame is due one frame interval (the index's mean) after the last one, not at once -
      // at once it took the slot before the consumer could take the pass's last frame.
      if (opt_.pace && frame_pts_.size() >= 2) {
        const int64_t period_us =
            (frame_pts_.back() - frame_pts_.front()) / static_cast<int64_t>(frame_pts_.size() - 1);
        pace_t0_wall_ns_ = last_ns + period_us * 1000;
        pace_t0_pts_us_ = frame_pts_.front();
      }
      continue;
    }
    return std::nullopt;
  }
}

// The position moved to block `block` (Python: _reposition_us's bookkeeping). Under mu_.
// The generation tells the pump that what it picked before is stale.
void Replay::reposition_locked(size_t block) {
  at_eof_ = false;
  next_ = block;
  pace_generation_++;
  pace_reset();
  const auto &blocks = reader_->blocks(video_);
  const int64_t pts = block < blocks.size() ? blocks[block].time_ms * 1000 : 0;
  advance_to(std::max<int64_t>(0, pts));
}

// After a move (reposition_locked), without mu_ (the pump holds slot_mu_ while it fans
// out, and the fan-out may read the replay): the frame waiting in the slot is from before
// the move; the pump is woken to pick again. bypass: a paused replay shows the one frame
// it lands on (a seek, a step). The pump may have been quicker, between reposition_locked and
// here (it runs, or the bypass of the seek before this one is still there): the frame the move
// lands on is out already; dropping it would show the next one in its place, or none at the end.
void Replay::moved(bool bypass) {
  std::lock_guard<std::mutex> lock(slot_mu_);
  if (slot_generation_ != pace_generation_.load()) {
    latest_.reset();
    if (bypass) bypass_ = true;
  }
  slot_cv_.notify_all();
}

// every_frame: the next packet on demand, paced (Python: _grab_synchronous).
std::optional<ReplayFrame> Replay::next_every_frame(int32_t timeout_ms) {
  {
    std::unique_lock<std::mutex> lock(slot_mu_);
    if (paused_ && !bypass_) {  // at most 50 ms, then no frame
      const int32_t wait_ms = timeout_ms < 0 ? 50 : std::min<int32_t>(timeout_ms, 50);
      slot_cv_.wait_for(lock, std::chrono::milliseconds(wait_ms),
                        [&] { return stop_.load() || !paused_ || bypass_; });
      if (stop_ || (paused_ && !bypass_)) return std::nullopt;
    }
    bypass_ = false;
  }
  bool may_rewind = true;  // once per call (Python: rewound)
  while (!stop_) {
    std::optional<Due> due;
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (!reader_) return std::nullopt;
      if (!(due = pick_locked(may_rewind))) {
        // The end of a file that does not loop pauses the replay (R10-18).
        paused_ = true;
        at_eof_ = true;
        return std::nullopt;
      }
    }
    if (due->at_ns && !wait_due(*due)) continue;  // a seek: pick again
    std::lock_guard<std::mutex> lock(mu_);
    if (!reader_ || pace_generation_.load() != due->generation) continue;
    ReplayFrame f = to_frame(due->index);
    paced_out_locked(*due);
    return f;
  }
  return std::nullopt;
}

// realtime: demux at the recorded rate, fan out, drop-to-latest (Python: _pump_loop).
// Runs until close; at the end of a file that does not loop it pauses the replay and
// parks until the position moves.
void Replay::pump_frames() {
  bool produced_since_rewind = true;
  bool was_held = false;
  while (!stop_) {
    bool gave_up = false;
    {
      // The gate of a pause and of a hold; a seek's or a step's bypass lets one frame through.
      std::unique_lock<std::mutex> lock(slot_mu_);
      const auto held = [&] { return holds_ > 0 && std::chrono::steady_clock::now() < hold_ends_; };
      if ((paused_ || held()) && !bypass_) {
        was_held = was_held || held();
        slot_cv_.wait_for(lock, std::chrono::milliseconds(50),
                          [&] { return stop_.load() || !(paused_ || held()) || bypass_; });
        continue;
      }
      gave_up = was_held && holds_ > 0 && !held();
    }
    if (gave_up && log_) log_(DEPZ_LOG_WARNING, "the recording plays on: what it waited for did not come in time");
    std::optional<Due> due;
    uint64_t parked_at = 0;
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (!reader_) break;
      if (std::exchange(was_held, false)) pace_reset();  // no catching up on the time held, as after a pause
      bool may_rewind = produced_since_rewind;
      due = pick_locked(may_rewind);
      if (!may_rewind && produced_since_rewind) produced_since_rewind = false;
      if (!due) {
        // The end: paused, the last frame kept in the slot for the next grab.
        parked_at = pace_generation_.load();
        paused_ = true;
        at_eof_ = true;
      }
    }
    // The loop's wrap keeps the slot: the frame in it is the pass's last one, put there an
    // instant ago (a pause has emptied it already, R10-17). Emptying it lost one frame per
    // pass, uncounted, before the worker could take it.
    if (!due) {
      std::unique_lock<std::mutex> lock(slot_mu_);
      slot_cv_.notify_all();  // a grab waiting on the slot: the end
      slot_cv_.wait(lock, [&] { return stop_.load() || pace_generation_.load() != parked_at; });
      continue;
    }
    if (due->at_ns && !wait_due(*due)) continue;
    {
      // A pause during the pacing wait holds the packet (no frame after the pause).
      std::unique_lock<std::mutex> lock(slot_mu_);
      slot_cv_.wait(lock, [&] {
        return stop_.load() || !(paused_ && !bypass_) || pace_generation_.load() != due->generation;
      });
    }
    if (stop_) break;
    std::optional<ReplayFrame> f;
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (!reader_ || pace_generation_.load() != due->generation) continue;
      f = to_frame(due->index);
    }
    produced_since_rewind = true;
    if (test_frame_made_) test_frame_made_(f->source_frame_idx);  // the unit-test seam (replay.hpp)
    std::unique_lock<std::mutex> lock(slot_mu_);
    // A pause while the frame was read holds it too: no frame lands in the slot after pause() emptied it.
    slot_cv_.wait(lock, [&] {
      return stop_.load() || !(paused_ && !bypass_) || pace_generation_.load() != due->generation;
    });
    if (stop_) break;
    if (pace_generation_.load() != due->generation) continue;  // a seek meanwhile: dropped
    bypass_ = false;
    if (fanout_) fanout_(*f);
    if (latest_) dropped_++;
    latest_ = std::move(f);  // drop-to-latest
    slot_generation_ = due->generation;
    slot_cv_.notify_all();
    lock.unlock();
    std::lock_guard<std::mutex> pace_lock(mu_);
    paced_out_locked(*due);
  }
}

// The pump's thread. A read that fails (the file cut or gone since the open) ends it; the
// next grab gives the error, as an every_frame replay's own read does.
void Replay::pump() {
  const depz::threads::Named thread_name(depz::threads::kReplay);
  std::exception_ptr error;
  try {
    pump_frames();
  } catch (...) {
    error = std::current_exception();
  }
  std::lock_guard<std::mutex> lock(slot_mu_);
  pump_error_ = error;
  pump_exited_ = true;
  slot_cv_.notify_all();
}

std::optional<ReplayFrame> Replay::grab(int32_t timeout_ms) {
  if (!reader_) throw DepzError(DEPZ_E_INVALID_STATE, "the recording is not open");
  if (!opt_.realtime) return next_every_frame(timeout_ms);
  std::unique_lock<std::mutex> lock(slot_mu_);
  // At the end with nothing in the slot no frame comes until the position moves.
  auto ready = [&] {
    return latest_.has_value() || pump_exited_ || stop_.load() || (at_eof_ && paused_ && !bypass_);
  };
  if (timeout_ms < 0) slot_cv_.wait(lock, ready);
  else slot_cv_.wait_for(lock, std::chrono::milliseconds(timeout_ms), ready);
  std::optional<ReplayFrame> f = std::move(latest_);
  latest_.reset();
  if (!f && pump_error_) std::rethrow_exception(pump_error_);
  return f;
}

void Replay::pause() {
  std::lock_guard<std::mutex> lock(slot_mu_);
  paused_ = true;
  latest_.reset();  // no frame from before the pause
  slot_cv_.notify_all();
}

void Replay::resume() {
  {
    std::lock_guard<std::mutex> lock(mu_);
    pace_reset();  // no catching up on the time paused
  }
  std::lock_guard<std::mutex> lock(slot_mu_);
  paused_ = false;
  slot_cv_.notify_all();
}

void Replay::seek_relative_us(int64_t pts_us) {
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (!reader_) throw DepzError(DEPZ_E_INVALID_STATE, "the recording is not open");
    const auto &blocks = reader_->blocks(video_);
    // The target in the file's milliseconds, the nearest one: 499500 us is the frame at 500 ms, as half of a
    // recording's length is.
    const auto target_ms = static_cast<int64_t>(depz::py::round_half_even(static_cast<double>(pts_us) / 1000000.0 / 0.001));
    size_t i = 0;  // the packet at or before it (libav's backward seek; the first before it)
    for (size_t k = 0; k < blocks.size(); k++)
      if (blocks[k].time_ms <= target_ms) i = k;
    reposition_locked(i);
    advance_to(std::max<int64_t>(0, pts_us));  // said at once, before the frame is out: the target's
    // the frame it lands on: a step right after it, before that frame is out, goes on from there
    if (!frame_block_.empty()) {
      const auto after = std::upper_bound(frame_block_.begin(), frame_block_.end(), i);
      current_idx_ = std::max<int64_t>(0, after - frame_block_.begin() - 1);
    }
  }
  moved(true);
}

void Replay::seek_frame_locked(size_t idx) {
  reposition_locked(frame_block_[idx]);
  current_idx_ = static_cast<int64_t>(idx);
}

void Replay::seek_frame(int64_t idx) {
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (!reader_) throw DepzError(DEPZ_E_INVALID_STATE, "the recording is not open");
    if (frame_pts_.empty()) throw DepzError(DEPZ_E_INVALID_STATE, "the recording has no frame index");
    if (idx < 0 || idx >= static_cast<int64_t>(frame_pts_.size()))
      throw DepzError(DEPZ_E_INVALID_ARGUMENT,
                      "frame " + std::to_string(idx) + " is outside the recording's " +
                          std::to_string(frame_pts_.size()) + " frames",
                      "{\"frame\": " + std::to_string(idx) +
                          ", \"frame_count\": " + std::to_string(frame_pts_.size()) + "}");
    seek_frame_locked(static_cast<size_t>(idx));
  }
  moved(true);
}

void Replay::step(int32_t direction) {
  if (direction != 1 && direction != -1)
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "a step is +1 or -1", "{\"direction\": " + std::to_string(direction) + "}");
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (!reader_) throw DepzError(DEPZ_E_INVALID_STATE, "the recording is not open");
    if (frame_pts_.empty()) throw DepzError(DEPZ_E_INVALID_STATE, "the recording has no frame index");
    const int64_t target = current_idx_ + direction;
    if (direction < 0 && current_idx_ <= 0) return;                // at the first frame: nothing
    if (target >= static_cast<int64_t>(frame_pts_.size())) return;  // at the last frame: nothing
    seek_frame_locked(static_cast<size_t>(target));
  }
  moved(true);
}

int64_t Replay::current_frame() const {
  std::lock_guard<std::mutex> lock(mu_);
  return current_idx_;
}

}  // namespace depz::recording
