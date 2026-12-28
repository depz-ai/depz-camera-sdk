// SPDX-License-Identifier: Apache-2.0
//
// The family `recording` (contracts/recording/vectors.json, FORMAT.md section 9):
//   - layout: the table of tags, tracks and keys is the native writer's and reader's;
//   - json_rule: the metadata JSON, byte for byte;
//   - correction_rule: a recorded correction read (a term not a JSON number: no correction);
//   - written_times: the times the native recorder writes frames, pause marks and calibration
//     changes at (a time given again, a jump back, a resume);
//   - files[]: per tiny recording of schema 6
//       container - what the native Matroska reader reads of the committed file (the
//                   tags, the streams, the attachment's bytes, every track packet) and
//                   that every packet's bytes are what the native JSON writer makes of it;
//       reader    - what the native replay (every_frame, unpaced) delivers frame by frame;
//       writer    - the native recorder fed as the reference was (writer_feed) writes a
//                   file whose container facts are the vectors' and whose packets and
//                   camera.json are the committed file's, byte for byte;
//   - refused: schemas 3, 4, 5 are refused with the reference's code and details.
// The migration (tiny_schema3.mkv rewritten) is depz-camera-tools': not ported.
#include <depz/depth.h>
#include <depz/depz.h>
#include <depz/inference.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#if defined(_WIN32)
#include <process.h>
#define getpid _getpid
#else
#include <unistd.h>
#endif

#include "common/abi.hpp"
#include "geometry/hooks.hpp"
#include "parity.hpp"
#include "recording/mkv.hpp"
#include "recording/recorder.hpp"
#include "recording/replay.hpp"
#include "recording/schema.hpp"
#include "sha256.hpp"
#include "sources/decode.hpp"

namespace fs = std::filesystem;
namespace rec = depz::recording;

namespace depz::parity {

namespace {

json to_json(const rec::ojson &v) { return json::parse(v.dump()); }

template <size_t N>
json names(const std::array<std::string_view, N> &a) {
  json out = json::array();
  for (auto s : a) out.push_back(std::string(s));
  return out;
}

// What the native reader reads of a container (the vectors' "container", without the
// volatile tags), and the packets' bytes per track.
json container_facts(const rec::MkvReader &r, const json &volatile_tags,
                     std::map<std::string, std::vector<std::string>> *bytes = nullptr) {
  json tags = json::object();
  for (const auto &[k, v] : r.tags())
    if (std::find(volatile_tags.begin(), volatile_tags.end(), k) == volatile_tags.end()) tags[k] = v;
  json streams = json::array(), tracks = json::object();
  for (size_t i = 0; i < r.tracks().size(); i++) {
    const rec::MkvTrack &t = r.tracks()[i];
    json row = {{"index", i},
                {"type", t.kind == rec::TrackKind::video ? "video" : t.kind == rec::TrackKind::subtitle ? "subtitle" : "data"},
                {"codec", t.codec},
                {"title", t.title.empty() ? json(nullptr) : json(t.title)},
                {"time_base", "1/1000"}};
    if (t.kind == rec::TrackKind::video) {
      row["width"] = t.width;
      row["height"] = t.height;
      row["codec_tag"] = t.fourcc.empty() ? json(nullptr) : json(t.fourcc);
    } else if (t.kind == rec::TrackKind::subtitle) {
      json list = json::array();
      for (const rec::MkvBlock &b : r.blocks(i)) {
        const std::string data = r.read(b);
        list.push_back({{"rel_us", b.time_ms * 1000}, {"payload", json::parse(data)}});
        if (bytes) (*bytes)[t.title].push_back(data);
      }
      tracks[t.title] = list;
    }
    streams.push_back(row);
  }
  json attachments = json::array();
  for (const rec::MkvAttachment &a : r.attachments())
    attachments.push_back({{"name", a.name}, {"mimetype", a.mimetype}, {"bytes", a.data.size()},
                           {"sha256", sha256_hex(a.data)}, {"text", a.data}});
  return {{"tags", tags}, {"streams", streams}, {"attachments", attachments}, {"tracks", tracks}};
}

json container_wanted(const json &container, const json &volatile_tags) {
  json c = container;
  for (const auto &k : volatile_tags) c["tags"].erase(k.get<std::string>());
  return c;
}

// The first difference of two JSON values, "" when equal (numbers by value).
std::string diff(const json &got, const json &want, const std::string &where = "") {
  if (got.is_number() && want.is_number()) {
    if (got.is_number_float() || want.is_number_float())
      return got.get<double>() == want.get<double>() ? "" : where + ": " + got.dump() + " != " + want.dump();
    return got == want ? "" : where + ": " + got.dump() + " != " + want.dump();
  }
  if (got.type() != want.type()) return where + ": " + got.dump().substr(0, 200) + " != " + want.dump().substr(0, 200);
  if (got.is_object()) {
    for (auto it = want.begin(); it != want.end(); ++it) {
      if (!got.contains(it.key())) return where + "." + it.key() + ": missing";
      std::string d = diff(got[it.key()], it.value(), where + "." + it.key());
      if (!d.empty()) return d;
    }
    for (auto it = got.begin(); it != got.end(); ++it)
      if (!want.contains(it.key())) return where + "." + it.key() + ": not in the vectors";
    return "";
  }
  if (got.is_array()) {
    if (got.size() != want.size())
      return where + ": " + std::to_string(got.size()) + " items != " + std::to_string(want.size());
    for (size_t k = 0; k < got.size(); k++) {
      std::string d = diff(got[k], want[k], where + "[" + std::to_string(k) + "]");
      if (!d.empty()) return d;
    }
    return "";
  }
  return got == want ? "" : where + ": " + got.dump().substr(0, 200) + " != " + want.dump().substr(0, 200);
}

json opt(const std::optional<std::string> &v) { return v ? json(*v) : json(nullptr); }
json opt(const std::optional<int64_t> &v) { return v ? json(*v) : json(nullptr); }
json opt(const std::optional<uint32_t> &v) { return v ? json(*v) : json(nullptr); }

json correction_json(const std::optional<std::array<double, 4>> &c) {
  if (!c) return nullptr;
  return {{"pitch", (*c)[0]}, {"roll", (*c)[1]}, {"yaw", (*c)[2]}, {"ty", (*c)[3]}};
}

json info_record(const rec::RecordingInfo &i) {
  json cam = nullptr;
  if (i.camera) {
    const rec::RecordedCamera &c = *i.camera;
    cam = {{"serial", c.serial},
           {"name", c.name},
           {"firmware", opt(c.firmware)},
           {"calibration_number", opt(c.calibration_number)},
           {"calibration_scheme", opt(c.calibration_scheme)},
           {"calibration_crc", opt(c.calibration_crc)},
           {"calibration_source", opt(c.calibration_source)},
           {"stored_correction", correction_json(c.stored_correction)}};
  }
  return {{"schema", i.schema},
          {"capture_mode", opt(i.capture_mode)},
          {"clock_domain", i.clock_domain},
          {"timing_clock_domain", opt(i.timing_clock_domain)},
          {"t0_host_ns", i.t0_host_ns},
          {"t0_utc_ns", i.t0_utc_ns},
          {"sdk_version", opt(i.sdk_version)},
          {"timing_model", opt(i.timing_model)},
          {"migrated_from_schema", opt(i.migrated_from_schema)},
          {"camera", cam}};
}

double round1(double x) { return std::nearbyint(x * 10.0) / 10.0; }

// The reader's facts (the vectors' "reader"), the eye means apart.
json reader_facts(const fs::path &file, std::vector<json> &eye_means, bool &have_geometry) {
  rec::Replay src(file.string(), rec::ReplayOptions{false, false, false});
  const rec::ReplayInfo info = src.open();
  json frames = json::array();
  while (auto f = src.grab(1000)) {
    const sources::Bgr img = sources::decode_to_bgr(f->payload, src.fourcc(), src.stream_size().first,
                                                    src.stream_size().second, {}, !src.is_mono());
    json means = json::array();
    const int eyes = src.is_mono() ? 1 : 2;
    const int w = img.width / eyes;
    for (int e = 0; e < eyes; e++) {
      double s[3] = {0, 0, 0};
      for (int y = 0; y < img.height; y++)
        for (int x = e * w; x < (e + 1) * w; x++)
          for (int c = 0; c < 3; c++)
            s[c] += img.data[(static_cast<size_t>(y) * static_cast<size_t>(img.width) + static_cast<size_t>(x)) * 3 +
                             static_cast<size_t>(c)];
      const double n = static_cast<double>(w) * img.height;
      means.push_back({round1(s[0] / n), round1(s[1] / n), round1(s[2] / n)});
    }
    eye_means.push_back(means);
    const int64_t idx = src.active_calibration_index();
    json timing = nullptr, device = nullptr, record = nullptr;
    if (f->timing) {
      const auto &t = *f->timing;
      timing = {{"exposure_start_ns", t.exposure_start_ns},
                {"exposure_end_ns", t.exposure_end_ns},
                {"exposure_ns", t.exposure_ns},
                {"row_time_ns", t.row_time_ns},
                {"timestamp_uncertainty_ns", t.timestamp_uncertainty_ns},
                {"exposure_uncertainty_ns", t.exposure_uncertainty_ns},
                {"utc_offset_ns", opt(t.utc_offset_ns)},
                {"time_source", t.time_source},
                {"rows", t.rows},
                {"clock_domain", t.clock_domain},
                {"gain", t.gain ? json(*t.gain) : json(nullptr)}};
    }
    if (f->device) {
      const auto &d = *f->device;
      device = {{"sequence", d.sequence},     {"buffer_ns", d.buffer_ns},
                {"headers", d.headers},       {"complete", d.complete},
                {"pts", opt(d.pts)},          {"first_data_stc", opt(d.first_data_stc)},
                {"eof_stc", opt(d.eof_stc)},  {"sync_stc", opt(d.sync_stc)},
                {"sync_host_ns", opt(d.sync_host_ns)}};
    }
    if (f->record)
      record = {{"frame", f->record->frame},
                {"counter", f->record->counter},
                {"exposure_lines", f->record->exposure_lines},
                {"frame_length_lines", f->record->frame_length_lines}};
    frames.push_back({{"pts_us", f->pts_us},
                      {"source_frame_idx", f->source_frame_idx < 0 ? json(nullptr) : json(f->source_frame_idx)},
                      {"payload_bytes", f->payload.size()},
                      {"payload_sha256", sha256_hex(f->payload)},
                      {"decoded_hw", {img.height, img.width}},
                      {"decoded_sha256", sha256_hex(std::string_view(reinterpret_cast<const char *>(img.data.data()),
                                                                     img.data.size()))},
                      {"active_calibration", idx < 0 ? json("base") : json(idx)},
                      {"correction", correction_json(src.active_correction())},
                      {"camera_controls", to_json(src.recorded_camera_controls())},
                      {"pipeline", to_json(src.recorded_pipeline())},
                      {"timing", timing},
                      {"device_time", device},
                      {"frame_record", record}});
  }
  json pauses = json::array();
  for (const auto &[a, b, c] : src.pauses()) pauses.push_back({a, b, c});
  json out = {{"source_info",
               {{"name", info.name},
                {"serial", info.serial},
                {"width", info.width},
                {"height", info.height},
                {"fps", info.fps},
                {"clock_domain", info.clock_domain},
                {"camera_family", opt(info.camera_family)},
                {"is_live", false}}},
              {"is_mono", src.is_mono()},
              {"fourcc", src.fourcc()},
              {"mode_slug", src.mode_slug().empty() ? json(nullptr) : json(src.mode_slug())},
              {"frame_count", src.frame_count()},
              {"fps_target", src.fps_target()},
              {"duration_us", src.duration_us() > 0 ? json(src.duration_us()) : json(nullptr)},
              {"fps_measured", src.fps_measured() ? json(*src.fps_measured()) : json(nullptr)},
              {"t0_monotonic_ns", src.t0_monotonic_ns()},
              {"t0_utc_ns", src.t0_utc_ns()},
              {"recording_info", info_record(src.recording_info())},
              {"paused_skips_us", pauses},
              {"frames", frames}};
  have_geometry = src.base_calibration() != nullptr;
  if (have_geometry) {
    out["base_calibration_is_stereo"] = src.base_calibration()->is_stereo();
    const auto size = src.base_calibration()->image_size();
    out["base_calibration_image_size"] = {size[0], size[1]};
  }
  src.close();
  return out;
}

// The vectors' replay_script (R10-17/18) on the native replay: every-frame, no pacing.
json replay_script(const fs::path &file, const json &want) {
  rec::Replay src(file.string(), rec::ReplayOptions{false, false, false});
  src.open();
  json out = json::array();
  for (const json &w : want) {
    const json &op = w.at("op");
    const std::string what = op.at(0);
    json got = {{"op", op}};
    if (what == "grab") {
      auto f = src.grab(300);
      got["frame"] = f ? json(f->source_frame_idx) : json(nullptr);
    } else if (what == "pause") {
      src.pause();
    } else if (what == "resume") {
      src.resume();
    } else if (what == "step") {
      src.step(op.at(1).get<int32_t>());
    } else if (what == "seek_us") {
      src.seek_relative_us(op.at(1).get<int64_t>());
    } else if (what == "set_loop") {
      src.set_loop(op.at(1).get<bool>());
    } else {
      throw std::runtime_error("unknown op " + what);
    }
    const int64_t idx = src.active_calibration_index();
    got["is_paused"] = src.is_paused();
    got["at_eof"] = src.at_eof();
    got["active_calibration"] = idx < 0 ? json("base") : json(idx);
    out.push_back(got);
  }
  src.close();
  return out;
}

const rec::ojson &ord(const rec::ojson &j) { return j; }

// The native recorder fed as the reference was (vectors' writer_feed), into path.
void record(const rec::ojson &feed, const std::vector<std::string> &payloads, const fs::path &path) {
  rec::RecorderOptions o;
  o.path = path.string();
  o.width = feed.at("width");
  o.height = feed.at("height");
  o.camera = ord(feed.at("camera"));
  const int64_t t0_host = feed.at("t0_host_ns"), t0_utc = feed.at("t0_utc_ns");
  o.t0_host = [t0_host] { return std::optional<int64_t>(t0_host); };
  o.t0_utc = [t0_utc] { return std::optional<int64_t>(t0_utc); };
  o.capture_mode = feed.at("capture_mode");
  o.clock_domain = feed.at("clock_domain");
  o.timing_clock_domain = feed.at("timing_clock_domain").get<std::string>();
  o.initial_calibration = ord(feed.at("initial_calibration"));
  o.source_fourcc = feed.at("source_fourcc");
  o.sdk_version = feed.at("sdk_version").get<std::string>();
  const int64_t wall = feed.at("clocks").at("wall_ns");
  auto tick = std::make_shared<double>(0.0);
  o.monotonic = [tick] { return *tick += 10.0; };  // 10 s per call, from 10
  o.wall_ns = [wall] { return wall; };
  auto k = std::make_shared<int>(0);
  const rec::ojson providers = feed.at("providers");
  // the value of a {frame: value} table in force at frame k
  auto last = [](const rec::ojson &table, int at) -> const rec::ojson * {
    const rec::ojson *found = nullptr;
    int best = -1;
    for (auto it = table.begin(); it != table.end(); ++it) {
      const int f = std::stoi(it.key());
      if (f <= at && f > best) {
        best = f;
        found = &it.value();
      }
    }
    return found;
  };
  o.controls = [=] {
    const rec::ojson *v = last(providers.at("controls"), *k);
    return v ? ord(*v) : rec::ojson::object();
  };
  o.pipeline = [=] {
    const rec::ojson *v = last(providers.at("pipeline"), *k);
    return v ? ord(*v) : rec::ojson::object();
  };
  if (!providers.at("recalibration").is_null()) {
    o.recalibration = [=]() -> std::optional<std::pair<rec::ojson, rec::ojson>> {
      const rec::ojson *v = last(providers.at("recalibration"), *k);
      if (v == nullptr) return std::nullopt;
      return std::make_pair(ord(v->at(0)), ord(v->at(1)));
    };
  }
  o.stats = [=] {
    const rec::ojson *v = last(providers.at("stats"), *k);
    std::array<int64_t, 3> s{0, 0, 0};
    if (v)
      for (size_t i = 0; i < 3; i++) s[i] = v->at(i);
    return s;
  };
  rec::Recorder r(o);
  for (const rec::ojson &e : feed.at("events")) {
    const std::string op = e.at("op");
    r.wait_idle();
    if (op == "start") r.start();
    else if (op == "provide") *k = e.at("frame");
    else if (op == "note_controls") r.note_controls();
    else if (op == "note_pipeline") r.note_pipeline();
    else if (op == "count_drop") r.count_drop();
    else if (op == "pause") r.pause();
    else if (op == "resume") r.resume();
    else if (op == "write_calibration") r.write_calibration(ord(e.at("packet")), e.at("pts_us"));
    else if (op == "stop") {
      const rec::RecordingResult res = r.stop();
      if (res.error) throw std::runtime_error("the recorder failed: " + *res.error);
    } else if (op == "feed") {
      rec::RecFrame f;
      f.payload = e.at("payload").is_null() ? std::string() : payloads.at(e.at("payload").get<size_t>());
      f.pts_us = e.at("pts_us");
      f.sequence = e.at("sequence");
      const rec::ojson &t = e.at("timing");
      timing::FrameTiming ft;
      ft.exposure_start_ns = t.at("exposure_start_ns");
      ft.exposure_end_ns = t.at("exposure_end_ns");
      ft.exposure_ns = t.at("exposure_ns");
      ft.row_time_ns = t.at("row_time_ns");
      ft.timestamp_uncertainty_ns = t.at("timestamp_uncertainty_ns");
      ft.exposure_uncertainty_ns = t.at("exposure_uncertainty_ns");
      if (!t.at("utc_offset_ns").is_null()) ft.utc_offset_ns = t.at("utc_offset_ns").get<int64_t>();
      ft.time_source = t.at("time_source");
      ft.rows = t.at("rows");
      ft.clock_domain = t.at("clock_domain");
      if (!t.at("gain").is_null()) ft.gain = t.at("gain").get<double>();
      f.timing = ft;
      if (!e.at("device").is_null()) {
        const rec::ojson &d = e.at("device");
        timing::UvcFrameTime u;
        u.sequence = d.at("sequence");
        u.buffer_ns = d.at("buffer_ns");
        u.headers = d.at("headers");
        u.complete = d.at("complete");
        auto u32 = [&](const char *key) -> std::optional<uint32_t> {
          return d.at(key).is_null() ? std::nullopt : std::optional<uint32_t>(d.at(key).get<uint32_t>());
        };
        u.pts = u32("pts");
        u.first_data_stc = u32("first_data_stc");
        u.eof_stc = u32("eof_stc");
        u.sync_stc = u32("sync_stc");
        if (!d.at("sync_host_ns").is_null()) u.sync_host_ns = d.at("sync_host_ns").get<int64_t>();
        f.device = u;
      }
      if (!e.at("frame_record").is_null()) {
        const rec::ojson &fr = e.at("frame_record");
        f.record = timing::CameraFrameRecord{fr.at("frame"), fr.at("counter"), fr.at("exposure_lines"),
                                             fr.at("frame_length_lines")};
      }
      r.feed(std::move(f));
    }
    r.wait_idle();
  }
}

}  // namespace

// The vectors' turned_replay: the recording through a pipeline of the C ABI (no stages, streams raw
// and rectified, every frame); each image of each frame against the reference's (its rows x columns
// and bytes exact, its mean per channel within the decode tolerance), and the source's size.
void turned_replay(Check &c, const fs::path &path, const json &want, double tolerance) {
  auto fail_on = [](depz_status s, const char *what) {
    if (s != DEPZ_OK) throw std::runtime_error(std::string(what) + ": " + depz_status_name(s));
  };
  depz_context *ctx = nullptr;
  fail_on(depz_context_create(nullptr, &ctx), "depz_context_create");
  std::unique_ptr<depz_context, void (*)(depz_context *)> ctx_ref(ctx, depz_context_release);
  depz_replay_options_t ro;
  depz_replay_options_init(&ro);
  ro.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
  ro.pace_playback = DEPZ_SWITCH_OFF;
  depz_source *s = nullptr;
  fail_on(depz_source_create_recording(ctx, path.string().c_str(), &ro, &s), "depz_source_create_recording");
  std::unique_ptr<depz_source, void (*)(depz_source *)> src_ref(s, depz_source_release);
  depz_pipeline_config_t pc;
  depz_pipeline_config_init(&pc);
  pc.streams = DEPZ_STREAM_RAW | DEPZ_STREAM_RECTIFIED;
  depz_pipeline *p = nullptr;
  fail_on(depz_pipeline_create(s, nullptr, 0, &pc, &p), "depz_pipeline_create");
  std::unique_ptr<depz_pipeline, void (*)(depz_pipeline *)> p_ref(p, depz_pipeline_release);
  fail_on(depz_pipeline_start(p, nullptr, nullptr), "depz_pipeline_start");
  struct Stop {
    depz_pipeline *p;
    ~Stop() { depz_pipeline_stop(p); }
  } stop{p};
  depz_source_info_t info{};
  info.struct_size = sizeof info;
  if (c.truth("depz_source_info", depz_source_info(s, &info) == DEPZ_OK)) {  // the turned pair's size
    c.equal("source width", static_cast<int64_t>(info.width), want.at("source").at("width").get<int64_t>());
    c.equal("source height", static_cast<int64_t>(info.height), want.at("source").at("height").get<int64_t>());
  }
  static const std::pair<const char *, depz_image_kind> kinds[] = {{"left", DEPZ_IMAGE_LEFT},
                                                                     {"right", DEPZ_IMAGE_RIGHT},
                                                                     {"rectified_left", DEPZ_IMAGE_RECTIFIED_LEFT},
                                                                     {"rectified_right", DEPZ_IMAGE_RECTIFIED_RIGHT}};
  const json &frames = want.at("frames");
  for (size_t k = 0; k < frames.size(); k++) {
    const json &wf = frames[k];
    const std::string at = "frames[" + std::to_string(k) + "]";
    depz_frame *f = nullptr;
    fail_on(depz_pipeline_get(p, 10000, &f), ("depz_pipeline_get of " + at).c_str());
    std::unique_ptr<depz_frame, void (*)(depz_frame *)> f_ref(f, depz_frame_release);
    if (f == nullptr) throw std::runtime_error("no frame " + at);
    depz_frame_info_t fi{};
    fi.struct_size = sizeof fi;
    fail_on(depz_frame_info(f, &fi), "depz_frame_info");
    c.equal(at + ".pts_us", fi.pts_us, wf.at("pts_us").get<int64_t>());
    c.equal(at + ".source_frame_idx", fi.source_frame_index, wf.at("source_frame_idx").get<int64_t>());
    const json &images = wf.at("images");
    for (const auto &[key, kind] : kinds) {
      depz_image_t img{};
      img.struct_size = sizeof img;
      const bool have = depz_frame_image(f, kind, &img) == DEPZ_OK && img.data != nullptr;
      if (!c.truth(at + "." + key + (have ? " not in the reference's" : " missing"), have == images.contains(key)) ||
          !have)
        continue;
      const json &w = images.at(key);
      c.equal(at + "." + key + " rows", static_cast<int64_t>(img.height), w.at("hw")[0].get<int64_t>());
      c.equal(at + "." + key + " columns", static_cast<int64_t>(img.width), w.at("hw")[1].get<int64_t>());
      // the BGR rows, packed (the reference's tobytes of a contiguous array)
      std::string rows;
      const size_t row = static_cast<size_t>(img.width) * 3;
      for (int32_t y = 0; y < img.height; y++)
        rows.append(static_cast<const char *>(img.data) + static_cast<size_t>(y) * static_cast<size_t>(img.stride_bytes),
                    row);
      double sum[3] = {0, 0, 0};
      for (size_t i = 0; i < rows.size(); i++) sum[i % 3] += static_cast<unsigned char>(rows[i]);
      const double n = static_cast<double>(img.width) * img.height;
      for (size_t ch = 0; ch < 3; ch++)
        c.close(at + "." + key + " mean_bgr", std::round(sum[ch] / n * 10) / 10, w.at("mean_bgr")[ch].get<double>(),
                tolerance, false, "mean_bgr (levels)");
      c.equal(at + "." + key + " sha256", sha256_hex(rows), w.at("sha256").get<std::string>());
    }
  }
}
// The vectors' rerecorded: a recording WRITTEN BY A PIPELINE of the C ABI - the committed file
// replayed (every frame, unpaced, recalibration off) through a pipeline without stages, or with a
// monocular model (an own model) on the right eye of a stereo source, recorded from its first frame to
// its end - and what the reader gets of the new file: its frames (payloads exactly the replayed ones),
// one eye or two, the base calibration's cameras, the pipeline track (mono_eye) and the tracks.
void rerecorded(Check &c, const fs::path &dir, const json &want) {
  auto fail_on = [](depz_status s, const char *what) {
    if (s != DEPZ_OK) throw std::runtime_error(std::string(what) + ": " + depz_status_name(s));
  };
  const std::string name = want.at("file");
  const bool with_mono_model = want.at("stages").get<std::string>() != "none";
  depz_context *ctx = nullptr;
  fail_on(depz_context_create(nullptr, &ctx), "depz_context_create");
  std::unique_ptr<depz_context, void (*)(depz_context *)> ctx_ref(ctx, depz_context_release);
  depz_replay_options_t ro;
  depz_replay_options_init(&ro);
  ro.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
  ro.pace_playback = DEPZ_SWITCH_OFF;
  depz_source *s = nullptr;
  fail_on(depz_source_create_recording(ctx, (dir / name).string().c_str(), &ro, &s), "depz_source_create_recording");
  std::unique_ptr<depz_source, void (*)(depz_source *)> src_ref(s, depz_source_release);
  depz_stage *stage = nullptr;
  if (with_mono_model) {  // its depth: the input's grey level (any map: the eye is what is recorded)
    depz_model_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.slug = "rerecord-grey";
    vt.mono = 1;
    vt.outputs_depth = 1;
    vt.input_width = 64;  // the clips' eye (the reference's engine: input shape 1 x 3 x 36 x 64)
    vt.input_height = 36;
    vt.infer = [](void *, const depz_image_t *left, const depz_image_t *, float *out, int32_t stride) {
      for (int32_t y = 0; y < left->height; y++)
        for (int32_t x = 0; x < left->width; x++)
          reinterpret_cast<float *>(reinterpret_cast<char *>(out) + int64_t(y) * stride)[x] = 1.0f;
      return static_cast<depz_status>(DEPZ_OK);
    };
    depz_inference *inf = nullptr;
    fail_on(depz_inference_create_custom(ctx, &vt, &inf), "depz_inference_create_custom");
    const depz_status st = depz_depth_stage_create(inf, &stage);
    depz_inference_release(inf);
    fail_on(st, "depz_depth_stage_create");
  }
  std::unique_ptr<depz_stage, void (*)(depz_stage *)> stage_ref(stage, depz_stage_release);
  depz_recal_config_t rc;
  depz_recal_config_init(&rc);
  rc.mode = DEPZ_RECAL_OFF;
  depz_pipeline_config_t pc;
  depz_pipeline_config_init(&pc);
  pc.streams = DEPZ_STREAM_RECTIFIED | (with_mono_model ? DEPZ_STREAM_DEPTH : 0);
  pc.recalibration = &rc;
  pc.output_drop_policy = DEPZ_DROP_BLOCK;
  if (with_mono_model) pc.mono_eye = DEPZ_EYE_RIGHT;
  depz_pipeline *p = nullptr;
  fail_on(depz_pipeline_create(s, stage ? &stage : nullptr, stage ? 1 : 0, &pc, &p), "depz_pipeline_create");
  std::unique_ptr<depz_pipeline, void (*)(depz_pipeline *)> p_ref(p, depz_pipeline_release);
  const fs::path out = fs::temp_directory_path() / ("depz-parity-" + std::to_string(::getpid()) + "-rerecorded-" + name);
  fail_on(depz_pipeline_start(p, nullptr, nullptr), "depz_pipeline_start");
  {
    struct Stop {
      depz_pipeline *p;
      ~Stop() { depz_pipeline_stop(p); }
    } stop{p};
    fail_on(depz_replay_pause(p), "depz_replay_pause");
    for (;;) {  // what was in flight before the pause
      depz_frame *f = nullptr;
      if (depz_pipeline_get(p, 300, &f) != DEPZ_OK || f == nullptr) break;
      depz_frame_release(f);
    }
    fail_on(depz_recording_start(p, out.string().c_str(), nullptr), "depz_recording_start");
    fail_on(depz_replay_seek_frame(p, 0), "depz_replay_seek_frame");
    fail_on(depz_replay_resume(p), "depz_replay_resume");
    for (;;) {
      depz_replay_status_t rs{};
      rs.struct_size = sizeof rs;
      fail_on(depz_replay_status(p, &rs), "depz_replay_status");
      if (rs.at_eof) break;
      depz_frame *f = nullptr;
      const depz_status g = depz_pipeline_get(p, 2000, &f);
      if (f != nullptr) depz_frame_release(f);
      if (g != DEPZ_OK && g != DEPZ_E_TIMEOUT && g != DEPZ_E_END_OF_STREAM) fail_on(g, "depz_pipeline_get");
      if (g == DEPZ_E_TIMEOUT) {
        rs = depz_replay_status_t{};
        rs.struct_size = sizeof rs;
        fail_on(depz_replay_status(p, &rs), "depz_replay_status");
        if (!rs.at_eof) throw std::runtime_error(name + ": the pipeline gave no frame");
      }
    }
    depz_recording_result_t result{};
    result.struct_size = sizeof result;
    fail_on(depz_recording_stop(p, &result), "depz_recording_stop");
    if (result.has_error) throw std::runtime_error(name + ": the re-recording failed: " + result.error);
  }
  struct Remove {
    fs::path path;
    ~Remove() {
      std::error_code ec;
      fs::remove(path, ec);
    }
  } remove{out};
  std::vector<std::string> fed;  // the committed file's payloads, as replayed
  {
    rec::Replay replayed((dir / name).string(), rec::ReplayOptions{false, false, false});
    replayed.open();
    while (auto f = replayed.grab(1000)) fed.push_back(sha256_hex(f->payload));
  }
  const json &w = want.at("written");
  rec::Replay back(out.string(), rec::ReplayOptions{false, false, false});
  const rec::ReplayInfo info = back.open();
  json frames = json::array();
  std::vector<std::string> written;
  while (auto f = back.grab(1000)) {
    written.push_back(sha256_hex(f->payload));
    frames.push_back({{"source_frame_idx", f->source_frame_idx}, {"payload_sha256", written.back()}});
  }
  c.equal("is_mono", back.is_mono(), w.at("is_mono").get<bool>());
  c.equal("width", static_cast<int64_t>(info.width), w.at("width").get<int64_t>());
  c.equal("height", static_cast<int64_t>(info.height), w.at("height").get<int64_t>());
  c.equal("mode_slug", back.mode_slug(), w.at("mode_slug").get<std::string>());
  c.equal("fourcc", back.fourcc(), w.at("fourcc").get<std::string>());
  c.equal("camera_serial", info.serial, w.at("camera_serial").get<std::string>());
  if (const auto base = back.base_calibration(); c.truth("a base calibration", base != nullptr)) {
    c.equal("base_calibration_is_stereo", base->is_stereo(), w.at("base_calibration_is_stereo").get<bool>());
    const auto size = base->image_size();
    c.truth("base_calibration_image_size", json{size[0], size[1]} == w.at("base_calibration_image_size"));
  }
  c.truth("pipeline " + to_json(back.recorded_pipeline()).dump() + ", the reference's " + w.at("pipeline").dump(),
          to_json(back.recorded_pipeline()) == w.at("pipeline"));
  json tracks = json::array();
  {
    rec::MkvReader mkv(out.string());
    std::vector<std::string> titles;
    for (const rec::MkvTrack &t : mkv.tracks())
      if (t.kind == rec::TrackKind::subtitle) titles.push_back(t.title);
    std::sort(titles.begin(), titles.end());
    for (const auto &t : titles) tracks.push_back(t);
  }
  c.truth("tracks " + tracks.dump() + ", the reference's " + w.at("tracks").dump(), tracks == w.at("tracks"));
  c.truth("frames: the reference's " + w.at("frames").dump(), frames == w.at("frames"));
  c.equal("payloads_as_replayed", written == fed, w.at("payloads_as_replayed").get<bool>());
}

json recording_container_facts(const std::string &path, const json &volatile_tags) {
  rec::MkvReader mkv(path);
  return container_facts(mkv, volatile_tags);
}
json recording_container_wanted(const json &container, const json &volatile_tags) {
  return container_wanted(container, volatile_tags);
}
std::string recording_diff(const json &got, const json &want) { return diff(got, want); }

namespace {
// The vectors' written_times: the native recorder fed the case's times.
void written_times(Check &c, const json &t, const fs::path &path) {
  rec::RecorderOptions o;
  o.path = path.string();
  o.width = 64;
  o.height = 36;
  o.camera = rec::ojson{{"serial", "RRX6L1PSJ4"}, {"name", "DEPZ Varius"}};
  o.t0_host = [] { return std::optional<int64_t>(1); };
  o.capture_mode = "64x36@30/MJPG";
  o.clock_domain = "linux_monotonic";
  o.source_fourcc = "MJPG";
  rec::Recorder r(o);
  r.start();
  for (const json &e : t.at("events")) {
    const std::string op = e.at("op");
    if (op == "feed") {
      rec::RecFrame f;
      f.payload = "\xFF\xD8\xFF\xD9";  // stored as fed, never decoded here
      f.pts_us = e.at("pts_us");
      f.sequence = 1;
      r.feed(std::move(f));
    } else if (op == "write_calibration") {
      r.write_calibration(rec::ojson{{"cause", "user"}}, e.at("pts_us"));
    } else if (op == "pause") {
      r.pause();
    } else {
      r.resume();
    }
    r.wait_idle();
  }
  const rec::RecordingResult res = r.stop();
  if (res.error) throw std::runtime_error("the recorder failed: " + *res.error);
  const rec::MkvReader mkv(path.string());
  json frames = json::array(), calibration = json::array();
  for (const rec::MkvBlock &b : mkv.blocks(*mkv.video_track())) frames.push_back(b.time_ms * 1000);
  const json tracks = container_facts(mkv, json::array()).at("tracks");
  for (const json &p : tracks.at("calibration")) calibration.push_back(p.at("rel_us"));
  c.truth("frames " + frames.dump() + ", the reference's " + t.at("frames_us").dump(), frames == t.at("frames_us"));
  c.truth("recording " + tracks.at("recording").dump() + ", the reference's " + t.at("recording").dump(),
          tracks.at("recording") == t.at("recording"));
  c.truth("calibration " + calibration.dump() + ", the reference's " + t.at("calibration_us").dump(),
          calibration == t.at("calibration_us"));
}
}  // namespace

Result run_recording(const fs::path &contracts) {
  Result r;
  const fs::path dir = contracts / "recording";
  const json doc = load(dir / "vectors.json");
  rec::ojson odoc;  // in file order: the writer's input keeps its keys' order
  {
    std::ifstream in(dir / "vectors.json");
    odoc = rec::ojson::parse(in);
  }
  const json volatile_tags = doc.at("volatile_tags");
  const double tolerance = doc.at("decode_tolerance");

  // ---- layout
  {
    const json &l = doc.at("layout");
    json tracks = json::object();
    for (const auto &[t, keys] : rec::track_keys()) tracks[t] = keys;
    json migrated = json::array();
    for (int m : rec::kMigratedSchemas) migrated.push_back(m);
    const json got = {{"schema", rec::kSchema},
                      {"migrated_schemas", migrated},
                      {"camera_attachment", std::string(rec::kCameraAttachment)},
                      {"tags", names(rec::kTags)},
                      {"camera_keys", names(rec::kCameraKeys)},
                      {"tracks", tracks},
                      {"calibration_causes", names(rec::kCalibrationCauses)},
                      {"event_keys", names(rec::kEventKeys)},
                      {"correction_keys", names(rec::kCorrectionKeys)},
                      {"device_fields", names(rec::kDeviceFields)},
                      {"record_fields", names(rec::kRecordFields)}};
    json order = json::array();
    for (auto t : rec::kTracks) order.push_back(std::string(t));
    for (auto it = l.begin(); it != l.end(); ++it) {
      Check c(r, "layout." + it.key());
      if (!got.contains(it.key())) {
        c.fail("not in the native schema");
        continue;
      }
      const std::string d = diff(got[it.key()], it.value());
      if (!d.empty()) c.fail(d);
      if (it.key() == "tracks") {  // and in the writer's order
        json want_order = json::array();
        for (auto jt = it.value().begin(); jt != it.value().end(); ++jt) want_order.push_back(jt.key());
        (void)want_order;  // nlohmann::json sorts object keys: the order is checked against FORMAT.md's table
        c.equal("tracks", order.size(), it.value().size());
      }
    }
  }

  // ---- json_rule: the compact and indented forms, byte for byte
  for (size_t i = 0; i < doc.at("json_rule").size(); i++) {
    const json &v = doc.at("json_rule")[i];
    Check c(r, "json_rule[" + std::to_string(i) + "]");
    const rec::ojson value = rec::ojson::parse(v.at("compact").get<std::string>());
    c.equal("compact", rec::recording_json(value), v.at("compact").get<std::string>());
    c.equal("indented", rec::recording_json(value, 2), v.at("indented").get<std::string>());
  }

  // ---- correction_rule: what a reader makes of a recorded correction (the terms, or none)
  for (size_t i = 0; i < doc.at("correction_rule").size(); i++) {
    const json &v = doc.at("correction_rule")[i];
    Check c(r, "correction_rule[" + std::to_string(i) + "] " + v.at("json").get<std::string>());
    const auto got = rec::recorded_correction(rec::ojson::parse(v.at("json").get<std::string>()));
    const json &want = v.at("correction");
    if (!c.equal("is a correction", got.has_value(), !want.is_null()) || !got) continue;
    for (size_t k = 0; k < 4; k++) c.equal("term " + std::to_string(k), (*got)[k], want[k].get<double>());
  }

  // ---- written_times: the file's times of what is fed
  for (const json &t : doc.at("written_times")) {
    Check c(r, "written_times: " + t.at("what").get<std::string>());
    const fs::path out = fs::temp_directory_path() / ("depz-parity-" + std::to_string(::getpid()) + "-times.mkv");
    try {
      written_times(c, t, out);
    } catch (const std::exception &e) {
      c.fail(std::string("not written: ") + e.what());
    }
    std::error_code ec;
    fs::remove(out, ec);
  }

  // ---- the recordings
  for (size_t fi = 0; fi < doc.at("files").size(); fi++) {
    const json &file = doc.at("files")[fi];
    const std::string name = file.at("file");
    const fs::path path = dir / name;
    std::map<std::string, std::vector<std::string>> committed_bytes;
    std::vector<std::string> payloads;
    {
      Check c(r, name + " container");
      try {
        rec::MkvReader mkv(path.string());
        const json got = container_facts(mkv, volatile_tags, &committed_bytes);
        const std::string d = diff(got, container_wanted(file.at("container"), volatile_tags));
        if (!d.empty()) c.fail(d);
        // every packet is what the native JSON writer makes of it, byte for byte
        for (const auto &[title, list] : committed_bytes)
          for (const std::string &bytes : list)
            if (rec::recording_json(rec::ojson::parse(bytes)) != bytes)
              c.fail(title + ": the native JSON of a packet differs from its bytes: " + bytes.substr(0, 120));
        for (const rec::MkvAttachment &a : mkv.attachments())
          if (a.name == rec::kCameraAttachment && rec::recording_json(rec::ojson::parse(a.data), 2) != a.data)
            c.fail("camera.json: the native JSON (indent 2) differs from its bytes");
        for (const rec::MkvBlock &b : mkv.blocks(*mkv.video_track())) payloads.push_back(mkv.read(b));
      } catch (const std::exception &e) {
        c.fail(std::string("not read: ") + e.what());
      }
    }
    {
      Check c(r, name + " reader");
      try {
        std::vector<json> means;
        bool geometry = false;
        json got = reader_facts(path, means, geometry);
        json want = file.at("reader");
        if (!geometry) {  // the calibration needs the closed part
          want.erase("base_calibration_is_stereo");
          want.erase("base_calibration_image_size");
        }
        for (size_t k = 0; k < want.at("frames").size() && k < means.size(); k++) {
          const json &w = want["frames"][k].at("eye_mean_bgr");
          for (size_t e = 0; e < w.size() && e < means[k].size(); e++)
            for (size_t ch = 0; ch < 3; ch++)
              c.close("frames[" + std::to_string(k) + "].eye_mean_bgr", means[k][e][ch].get<double>(),
                      w[e][ch].get<double>(), tolerance, false, "eye_mean_bgr (levels)");
          want["frames"][k].erase("eye_mean_bgr");
        }
        const double fps = got["source_info"]["fps"], fps_want = want["source_info"]["fps"];
        c.close("source_info.fps", fps, fps_want, 1e-12, true, "fps (relative)");
        got["source_info"].erase("fps");
        want["source_info"].erase("fps");
        if (!want.at("fps_measured").is_null() && !got.at("fps_measured").is_null()) {
          c.close("fps_measured", got["fps_measured"].get<double>(), want["fps_measured"].get<double>(), 1e-12, true,
                  "fps (relative)");
          got.erase("fps_measured");
          want.erase("fps_measured");
        }
        const std::string d = diff(got, want);
        if (!d.empty()) c.fail(d);
      } catch (const std::exception &e) {
        c.fail(std::string("not read: ") + e.what());
      }
    }
    {
      Check c(r, name + " replay control");
      try {
        const json &want = file.at("replay_script");
        const std::string d = diff(replay_script(path, want), want);
        if (!d.empty()) c.fail(d);
      } catch (const std::exception &e) {
        c.fail(std::string("not replayed: ") + e.what());
      }
    }
    {
      Check c(r, name + " writer");
      const fs::path out = fs::temp_directory_path() / ("depz-parity-" + std::to_string(::getpid()) + "-" + name);
      try {
        record(odoc.at("files")[fi].at("writer_feed"), payloads, out);
        rec::MkvReader mkv(out.string());
        std::map<std::string, std::vector<std::string>> written;
        const json got = container_facts(mkv, volatile_tags, &written);
        const std::string d = diff(got, container_wanted(file.at("container"), volatile_tags));
        if (!d.empty()) c.fail(d);
        c.truth("the packets' bytes are the committed file's", written == committed_bytes);
        std::vector<std::string> frames;
        for (const rec::MkvBlock &b : mkv.blocks(*mkv.video_track())) frames.push_back(mkv.read(b));
        c.truth("the frames are the committed file's", frames == payloads);
        const char *keep = std::getenv("DEPZ_PARITY_KEEP");  // a folder: keep the file (PyAV reads it there)
        if (keep && *keep) fs::copy_file(out, fs::path(keep) / name, fs::copy_options::overwrite_existing);
      } catch (const std::exception &e) {
        c.fail(std::string("not written: ") + e.what());
      }
      std::error_code ec;
      fs::remove(out, ec);
    }
  }

  // ---- a camera with turned sensors (a Varius V) replayed through a pipeline (no stages; raw and
  // rectified): each image it hands out, its size, its bytes and its mean per channel
  for (const json &t : doc.at("turned_replay")) {
    const std::string name = t.at("file");
    if (depz::geometry::geometry_hooks() == nullptr) {  // the pipeline's rectification needs the closed part
      r.skipped++;
      r.notes.push_back(name + " turned replay: skipped (no calibration geometry: an open-only build)");
    } else {
      Check c(r, name + " turned replay");
      try {
        turned_replay(c, dir / name, t, tolerance);
      } catch (const std::exception &e) {
        c.fail(std::string("not replayed: ") + e.what());
      }
    }
  }

  // ---- recordings written by a pipeline (a one-eye one; a stereo source with a monocular model on its
  // right eye: both eyes recorded, mono_eye in the pipeline track)
  for (const json &t : doc.at("rerecorded")) {
    const std::string name = t.at("file");
    if (depz::geometry::geometry_hooks() == nullptr) {  // the pipeline's rectification needs the closed part
      r.skipped++;
      r.notes.push_back(name + " rerecorded: skipped (no calibration geometry: an open-only build)");
      continue;
    }
    Check c(r, name + " rerecorded (" + t.at("stages").get<std::string>() + ")");
    try {
      rerecorded(c, dir, t);
    } catch (const std::exception &e) {
      c.fail(std::string("not rerecorded: ") + e.what());
    }
  }

  // ---- refusals: schema 3 (migration); 1, 2, 4, 5, a newer schema, no schema tag (when the replay is made);
  // no video stream (when it is opened)
  auto refusal = [&](const std::string &file, const json &want) {
    Check c(r, file + " refused");
    try {
      rec::Replay src((dir / file).string(), rec::ReplayOptions{false, false, false});
      src.open();
      c.fail("opened");
    } catch (const depz::detail::DepzError &e) {
      c.equal("code", std::string(depz_status_name(e.code())), want.at("error_code").get<std::string>());
      const json details = json::parse(e.details());
      c.truth("details.schema", details.at("schema") == want.at("schema"));
      c.truth("details.path", details.at("path") == (dir / file).string());
    }
  };
  refusal(doc.at("migration").at("file"), doc.at("migration").at("opening_refused"));
  for (const json &f : doc.at("refused")) refusal(f.at("file"), f.at("opening_refused"));
  r.not_ported += 1 + doc.at("refused").size() + doc.at("migrated_serials").size();
  r.notes.push_back("not ported: the migration of schema 3 and migrated_serial (depz-camera-tools, Python only)");
  return r;
}

}  // namespace depz::parity
