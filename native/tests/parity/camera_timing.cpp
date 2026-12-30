// SPDX-License-Identifier: Apache-2.0
//
// The camera-timing family (contracts/camera-timing/vectors.json, FORMAT.md):
// the timing code (UVC metadata, clock sync, the frame timer, the camera
// families' model), all of it open.
#include <cstdio>
#include <string>

#include "common/pynum.hpp"
#include "parity.hpp"
#include "timing/clock_sync.hpp"
#include "timing/exposure_model.hpp"
#include "timing/frame_timer.hpp"
#include "timing/uvc_meta.hpp"

namespace depz::parity {

namespace {

using timing::FrameTimer;
using timing::UvcFrameTime;

std::optional<uint32_t> opt_u32(const json &j) {
  if (j.is_null()) return std::nullopt;
  return j.get<uint32_t>();
}

UvcFrameTime frame_of(const json &row) {
  UvcFrameTime f;
  f.sequence = row[0].get<int64_t>();
  f.buffer_ns = row[1].get<int64_t>();
  f.headers = row[2].get<int64_t>();
  f.complete = row[3].get<bool>();
  f.pts = opt_u32(row[4]);
  f.first_data_stc = opt_u32(row[5]);
  f.eof_stc = opt_u32(row[6]);
  f.sync_stc = opt_u32(row[7]);
  if (!row[8].is_null()) f.sync_host_ns = row[8].get<int64_t>();
  return f;
}

json frame_json(const UvcFrameTime &f) {
  auto o = [](const std::optional<uint32_t> &v) { return v ? json(*v) : json(nullptr); };
  return {{"sequence", f.sequence},
          {"buffer_ns", f.buffer_ns},
          {"headers", f.headers},
          {"complete", f.complete},
          {"pts", o(f.pts)},
          {"first_data_stc", o(f.first_data_stc)},
          {"eof_stc", o(f.eof_stc)},
          {"sync_stc", o(f.sync_stc)},
          {"sync_host_ns", f.sync_host_ns ? json(*f.sync_host_ns) : json(nullptr)}};
}

std::vector<uint8_t> unhex(const std::string &h) {
  std::vector<uint8_t> out;
  for (size_t i = 0; i + 1 < h.size(); i += 2) out.push_back(static_cast<uint8_t>(std::stoi(h.substr(i, 2), nullptr, 16)));
  return out;
}

// A FrameTiming against the vector's: host times within tol_ns, the rest exact.
void check_timing(Check &c, const std::string &at, const timing::FrameTiming &t, const json &want, int64_t tol_ns) {
  c.close(at + " exposure_start_ns", static_cast<double>(t.exposure_start_ns),
          want["exposure_start_ns"].get<double>(), static_cast<double>(tol_ns), false, "host time ns");
  c.close(at + " exposure_end_ns", static_cast<double>(t.exposure_end_ns), want["exposure_end_ns"].get<double>(),
          static_cast<double>(tol_ns), false, "host time ns");
  c.equal(at + " exposure_ns", t.exposure_ns, want["exposure_ns"].get<int64_t>());
  c.equal(at + " row_time_ns", t.row_time_ns, want["row_time_ns"].get<int64_t>());
  c.equal(at + " timestamp_uncertainty_ns", t.timestamp_uncertainty_ns,
          want["timestamp_uncertainty_ns"].get<int64_t>());
  c.equal(at + " exposure_uncertainty_ns", t.exposure_uncertainty_ns, want["exposure_uncertainty_ns"].get<int64_t>());
  c.equal(at + " clock_domain", t.clock_domain, want["clock_domain"].get<std::string>());
  c.equal(at + " time_source", t.time_source, want["time_source"].get<std::string>());
  c.equal(at + " rows", static_cast<int64_t>(t.rows), want["rows"].get<int64_t>());
  const json &u = want["utc_offset_ns"];
  c.truth(at + " utc_offset_ns", u.is_null() ? !t.utc_offset_ns : (t.utc_offset_ns && *t.utc_offset_ns == u.get<int64_t>()));
  const json &g = want["gain"];
  c.truth(at + " gain", g.is_null() ? !t.gain : (t.gain && *t.gain == g.get<double>()));
}

}  // namespace

Result run_camera_timing(const std::filesystem::path &contracts) {
  Result r;
  const json v = load(contracts / "camera-timing" / "vectors.json");
  const json caps = load(contracts / "camera-timing" / "captures.json");
  const int64_t tol = v["tolerance_ns"].get<int64_t>();

  // models: the contract resolved per capture
  for (const json &m : v["models"]) {
    const std::string at = "models " + m["family"].get<std::string>() + " " + m["fourcc"].get<std::string>() + " " +
                           std::to_string(m["eye_h"].get<int>());
    Check c(r, at);
    const auto model = timing::timing_model(m["family"].get<std::string>(), m["fourcc"].get<std::string>(),
                                       m["eye_h"].get<int32_t>(), m["stereo"].get<bool>());
    if (!c.truth("no model", model.has_value())) continue;
    c.equal("ref", std::string(timing::ref_event_name(model->ref)), m["ref"].get<std::string>());
    c.equal("offset_ns", model->offset_ns, m["offset_ns"].get<int64_t>());
    c.close("row_time_ns", py::round_digits(model->row_time_ns, 3), m["row_time_ns"].get<double>(), 0.0);
    c.equal("clock_hz", model->clock_hz, m["clock_hz"].get<int64_t>());
  }

  // captures: the parse of raw buffers (open), the clock sync and the frame timing (the family's model)
  for (const json &cv : v["captures"]) {
    const std::string name = cv["name"].get<std::string>();
    const json *cap = nullptr;
    for (const json &c : caps["captures"])
      if (c["name"] == name) cap = &c;
    if (cap == nullptr) {
      Check c(r, "captures " + name);
      c.fail("not in captures.json");
      continue;
    }
    const int64_t hz = (*cap)["clock_hz"].get<int64_t>();
    {
      Check c(r, "captures " + name + " parsed_buffers");
      const json &raws = (*cap)["raw_buffers"];
      for (size_t i = 0; i < raws.size(); i++) {
        const json &rb = raws[i];
        const json &want = cv["parsed_buffers"][i];
        const auto bytes = unhex(rb["hex"].get<std::string>());
        const auto hs = timing::parse_meta_buffer(bytes.data(), bytes.size());
        json first = json::array();
        for (size_t k = 0; k < hs.size() && k < 3; k++)
          first.push_back({hs[k].host_ns, hs[k].flags, hs[k].pts ? json(*hs[k].pts) : json(nullptr),
                           hs[k].stc ? json(*hs[k].stc) : json(nullptr)});
        c.truth("headers_first of buffer " + std::to_string(i), first == want["headers_first"]);
        const auto ft = timing::frame_time(hs, rb["sequence"].get<int64_t>(), rb["buffer_ns"].get<int64_t>(), hz,
                                           rb["overflow"].get<bool>());
        c.truth("frame_time of buffer " + std::to_string(i) + ": " + frame_json(ft).dump() + " != " +
                    want["frame_time"].dump(),
                frame_json(ft) == want["frame_time"]);
      }
    }
    Check c(r, "captures " + name);
    const auto model = timing::timing_model((*cap)["family"].get<std::string>(), (*cap)["fourcc"].get<std::string>(),
                                       (*cap)["eye_h"].get<int32_t>(), (*cap)["stereo"].get<bool>());
    if (!c.truth("no model", model.has_value())) continue;
    std::vector<UvcFrameTime> frames;
    std::vector<int64_t> arrivals;
    for (const json &row : (*cap)["frames"]) {
      frames.push_back(frame_of(row));
      arrivals.push_back(row[9].get<int64_t>());
    }
    timing::ClockSync sync = timing::new_clock_sync(hz);
    const json &rows = cv["clock_sync"]["rows"];
    for (size_t i = 0; i < frames.size(); i++) {
      const UvcFrameTime &ft = frames[i];
      if (ft.sync_stc) sync.add(*ft.sync_stc, *ft.sync_host_ns);
      std::optional<uint32_t> ticks = model->ref == timing::RefEvent::pts          ? ft.pts
                                      : model->ref == timing::RefEvent::first_data ? ft.first_data_stc
                                                                                   : ft.eof_stc;
      const json &w = rows[i];
      const std::string at = "clock_sync row " + std::to_string(i);
      c.truth(at + " ticks", w[1].is_null() ? !ticks : (ticks && *ticks == w[1].get<uint32_t>()));
      if (ticks) {
        const auto host = sync.to_host_ns(*ticks);
        if (w[2].is_null()) c.truth(at + " host_ns", !host);
        else if (c.truth(at + " host_ns", host.has_value()))
          c.close(at + " host_ns", static_cast<double>(*host), w[2].get<double>(), static_cast<double>(tol), false,
                  "host time ns");
      }
      c.equal(at + " uncertainty_ns", sync.uncertainty_ns(), w[3].get<int64_t>());
      c.equal(at + " buckets", sync.buckets(), w[4].get<int64_t>());
    }
    c.close("drift_ppm", py::round_digits(sync.drift_ppm(), 3), cv["clock_sync"]["final"]["drift_ppm"].get<double>(), 1e-9);
    c.equal("restarts", sync.restarts, cv["clock_sync"]["final"]["restarts"].get<int64_t>());
    FrameTimer timer((*cap)["family"].get<std::string>(), (*cap)["fourcc"].get<std::string>(),
                     (*cap)["eye_h"].get<int32_t>(), (*cap)["stereo"].get<bool>(),
                     cv["nominal_period_ns"].get<int64_t>(), timing::Platform::linux, "linux_monotonic");
    const int64_t utc = cv["utc_offset_ns"].get<int64_t>();
    for (size_t k = 0; k < frames.size(); k++) {
      for (const json &ctl : cv["controls_noted"])
        if (ctl[0].get<size_t>() == k)
          timer.note_control(ctl[1].get<std::string>(), ctl[2].get<double>(), frames[k].sequence);
      const auto t = timer.frame(frames[k].sequence, arrivals[k], &frames[k], utc);
      check_timing(c, "frame " + std::to_string(k), t, cv["frame_timing"][k], tol);
    }
  }

  // synthetic_sync (open): wrap, drift, a gap, a restart
  {
    const json &s = v["synthetic_sync"];
    Check c(r, "synthetic_sync");
    timing::ClockSync sync = timing::new_clock_sync(s["clock_hz"].get<int64_t>());
    size_t i = 0;
    for (const json &row : s["rows"]) {
      const std::string at = "row " + std::to_string(i++);
      sync.add(row[0].get<int64_t>(), row[1].get<int64_t>());
      const auto host = sync.to_host_ns(row[0].get<int64_t>());
      if (c.truth(at + " to_host_ns", host.has_value()))
        c.close(at + " to_host_ns", static_cast<double>(*host), row[2].get<double>(), static_cast<double>(tol), false,
                "host time ns");
      c.equal(at + " uncertainty_ns", sync.uncertainty_ns(), row[3].get<int64_t>());
      c.equal(at + " buckets", sync.buckets(), row[4].get<int64_t>());
      c.equal(at + " restarts", sync.restarts, row[5].get<int64_t>());
    }
  }

  // synthetic_drift_change: the drift estimate and the uncertainty after a drift change
  for (const json &d : v["synthetic_drift_change"]) {
    Check c(r, "synthetic_drift_change " + d["what"].get<std::string>());
    timing::ClockSync sync = timing::new_clock_sync(d["clock_hz"].get<int64_t>());
    const json &feed = d["feed"];
    size_t k = 0;
    for (const json &st : d["states"]) {
      const int64_t upto = st[0].get<int64_t>();
      int64_t ticks = 0;
      for (; k <= static_cast<size_t>(upto); k++) {
        ticks = feed[k][0].get<int64_t>();
        sync.add(ticks, feed[k][1].get<int64_t>());
      }
      const std::string at = "sample " + std::to_string(upto);
      const auto host = sync.to_host_ns(ticks);
      if (c.truth(at + " to_host_ns", host.has_value()))
        c.close(at + " to_host_ns", static_cast<double>(*host), st[2].get<double>(), static_cast<double>(tol), false,
                "host time ns");
      c.equal(at + " uncertainty_ns", sync.uncertainty_ns(), st[3].get<int64_t>());
      c.equal(at + " buckets", sync.buckets(), st[4].get<int64_t>());
      c.equal(at + " restarts", sync.restarts, st[5].get<int64_t>());
      c.close(at + " drift_ppm", py::round_digits(sync.drift_ppm(), 3), st[6].get<double>(), 1e-9);
    }
  }

  // synthetic_dropped_sample: a frame whose sync sample is late is timed by its arrival
  {
    const json &d = v["synthetic_dropped_sample"];
    Check c(r, "synthetic_dropped_sample");
    FrameTimer timer(d["family"].get<std::string>(), d["fourcc"].get<std::string>(), d["eye_h"].get<int32_t>(),
                     d["stereo"].get<bool>(), d["nominal_period_ns"].get<int64_t>(), timing::Platform::linux,
                     d["clock_domain"].get<std::string>());
    size_t i = 0;
    for (const json &f : d["frames"]) {
      const UvcFrameTime ft = frame_of(f["device"]);
      const auto t = timer.frame(ft.sequence, f["arrival_ns"].get<int64_t>(), &ft);
      check_timing(c, "frame " + std::to_string(i++), t, f["timing"], tol);
    }
    if (c.truth("clock sync", timer.sync().has_value()))
      c.equal("restarts", timer.sync()->restarts, d["restarts"].get<int64_t>());
  }

  // synthetic_sequence_back: frame numbers that start over without a reset count no loss
  {
    const json &d = v["synthetic_sequence_back"];
    Check c(r, "synthetic_sequence_back");
    FrameTimer timer(d["family"].get<std::string>(), d["fourcc"].get<std::string>(), d["eye_h"].get<int32_t>(),
                     d["stereo"].get<bool>(), d["nominal_period_ns"].get<int64_t>(), timing::Platform::linux,
                     d["clock_domain"].get<std::string>());
    size_t i = 0;
    for (const json &f : d["frames"]) {
      timer.frame(f[0].get<int64_t>(), f[1].get<int64_t>());
      c.equal("frames_lost after " + std::to_string(i), timer.frames_lost(), d["frames_lost"][i].get<int64_t>());
      i++;
    }
  }

  // synthetic_overflow, synthetic_one_pts, synthetic_off_headers: next_pts
  for (const char *key : {"synthetic_overflow", "synthetic_one_pts", "synthetic_off_headers"}) {
    for (const json &o : v[key]) {
      Check c(r, std::string(key) + " " + o["what"].get<std::string>());
      FrameTimer timer(o["family"].get<std::string>(), o["fourcc"].get<std::string>(), o["eye_h"].get<int32_t>(),
                       o["stereo"].get<bool>(), o["nominal_period_ns"].get<int64_t>(), timing::Platform::linux,
                       "linux_monotonic");
      size_t k = 0;
      for (const json &row : o["frames"]) {
        const UvcFrameTime ft = frame_of(row);
        const auto t = timer.frame(ft.sequence, row[9].get<int64_t>(), &ft);
        check_timing(c, "frame " + std::to_string(k), t, o["frame_timing"][k], tol);
        k++;
      }
    }
  }

  // synthetic_frame_records: exposures from the camera's own records
  for (const json &s : v["synthetic_frame_records"]) {
    Check c(r, "synthetic_frame_records " + s["what"].get<std::string>());
    const bool automatic = s["auto"].get<bool>();
    const int64_t nominal = s["nominal_period_ns"].get<int64_t>();
    FrameTimer timer("odin", s["fourcc"].get<std::string>(), s["eye_h"].get<int32_t>(), false, nominal,
                     timing::Platform::linux, "linux_monotonic");
    timer.note_control("auto_exposure", automatic ? 3.0 : 1.0, 0);
    timer.note_control("exposure", automatic ? 157.0 : 300.0, 0);
    std::map<int64_t, const json *> records;
    for (const json &rec : s["records"]) records[rec["frame"].get<int64_t>()] = &rec;
    for (const json &f : s["frames"]) {
      const int64_t seq = f["sequence"].get<int64_t>();
      const std::string at = "frame " + std::to_string(seq);
      if (auto it = records.find(seq); it != records.end()) {
        const json &rec = *it->second;
        const auto b = unhex(rec["entry_hex"].get<std::string>());  // big endian: exposure lines at 5..6
        const int64_t lines = (int64_t{b[5]} << 8) | b[6], vts = (int64_t{b[7]} << 8) | b[8];
        const auto eu = timing::record_exposure(*timer.model(), lines);
        if (!c.truth(at + " record_exposure", eu.has_value())) continue;
        c.equal(at + " record exposure_ns", eu->first, rec["exposure_ns"].get<int64_t>());
        c.equal(at + " record uncertainty_ns", eu->second, rec["uncertainty_ns"].get<int64_t>());
        timer.note_frame_record(seq, eu->first, eu->second,
                                timing::CameraFrameRecord{seq, rec["counter"].get<int64_t>(), lines, vts});
      }
      const auto t = timer.frame(seq, f["arrival_ns"].get<int64_t>());
      check_timing(c, at, t, f["timing"], tol);
      const auto used = timer.last_frame_record();
      const json &w = f["frame_record"];
      c.truth(at + " frame_record", w.is_null() ? !used : (used && used->frame == w.get<int64_t>()));
    }
  }

  // synthetic_arrival: no camera clock, jittered arrivals - no period measured, the exposure unknown
  for (const json &s : v["synthetic_arrival"]) {
    Check c(r, "synthetic_arrival " + s["what"].get<std::string>());
    const std::string pf = s["platform"].get<std::string>();
    const timing::Platform platform = pf == "win32"    ? timing::Platform::win32
                                      : pf == "darwin" ? timing::Platform::darwin
                                                       : timing::Platform::linux;
    FrameTimer timer(s["family"].get<std::string>(), s["fourcc"].get<std::string>(), s["eye_h"].get<int32_t>(),
                     s["stereo"].get<bool>(), s["nominal_period_ns"].get<int64_t>(), platform,
                     s["clock_domain"].get<std::string>());
    for (const json &ctl : s["controls"])
      timer.note_control(ctl[1].get<std::string>(), ctl[2].get<double>(), ctl[0].get<int64_t>());
    for (const json &f : s["frames"]) {
      const int64_t seq = f["sequence"].get<int64_t>();
      const auto t = timer.frame(seq, f["arrival_ns"].get<int64_t>());
      check_timing(c, "frame " + std::to_string(seq), t, f["timing"], tol);
    }
    c.truth("no clock period", !timer.clock_period_ns().has_value());
  }

  // synthetic_anti_banding: the filter at the exposure's last successful write, the write latency
  for (const json &s : v["synthetic_anti_banding"]) {
    Check c(r, "synthetic_anti_banding " + s["what"].get<std::string>());
    const std::string pf = s["platform"].get<std::string>();
    const timing::Platform platform = pf == "win32"    ? timing::Platform::win32
                                      : pf == "darwin" ? timing::Platform::darwin
                                                       : timing::Platform::linux;
    FrameTimer timer(s["family"].get<std::string>(), s["fourcc"].get<std::string>(), s["eye_h"].get<int32_t>(),
                     s["stereo"].get<bool>(), s["nominal_period_ns"].get<int64_t>(), platform,
                     s["clock_domain"].get<std::string>());
    c.truth("anti_banding", (timer.anti_banding() != nullptr) == s["anti_banding"].get<bool>());
    const json &events = s["events"];
    size_t k = 0;
    for (const json &f : s["frames"]) {
      const int64_t seq = f["sequence"].get<int64_t>();
      for (; k < events.size() && events[k][0].get<int64_t>() <= seq; k++)
        timer.note_control(events[k][1].get<std::string>(), events[k][2].get<double>(), events[k][0].get<int64_t>(),
                           events[k][3].get<bool>(), std::nullopt, events[k].size() > 4 && events[k][4].get<bool>());
      const auto t = timer.frame(seq, f["arrival_ns"].get<int64_t>());
      check_timing(c, "frame " + std::to_string(seq), t, f["timing"], tol);
    }
  }

  // synthetic_latch: a manual write's start time against the camera's latch point;
  // synthetic_stale_pts: a PTS of the stream before, a step longer than any frame
  std::vector<std::pair<std::string, const json *>> written;
  for (const char *key : {"synthetic_latch", "synthetic_stale_pts"})
    for (const json &s : v.at(key)) written.emplace_back(key, &s);
  for (const auto &[key, item] : written) {
    const json &s = *item;
    Check c(r, key + " " + s["what"].get<std::string>());
    FrameTimer timer(s["family"].get<std::string>(), s["fourcc"].get<std::string>(), s["eye_h"].get<int32_t>(),
                     s["stereo"].get<bool>(), s["nominal_period_ns"].get<int64_t>(), timing::Platform::linux,
                     s["clock_domain"].get<std::string>());
    const json &events = s["events"];
    size_t k = 0, i = 0;
    for (const json &row : s["frames"]) {
      const UvcFrameTime ft = frame_of(row);
      for (; k < events.size() && events[k][0].get<int64_t>() <= ft.sequence; k++) {
        const json &e = events[k];
        timer.note_control(e[1].get<std::string>(), e[2].get<double>(), e[0].get<int64_t>(), e[3].get<bool>(),
                           e[4].is_null() ? std::optional<int64_t>() : e[4].get<int64_t>(),
                           e.size() > 5 && e[5].get<bool>());
      }
      const auto t = timer.frame(ft.sequence, row[9].get<int64_t>(), &ft);
      check_timing(c, "frame " + std::to_string(i), t, s["frame_timing"][i], tol);
      i++;
    }
  }

  // synthetic_pair: an exposure and a gain written together, each frame's gain
  for (const json &s : v["synthetic_pair"]) {
    Check c(r, "synthetic_pair " + s["family"].get<std::string>() + (s["stereo"].get<bool>() ? " two eyes " : " one eye ") +
               s["platform"].get<std::string>());
    const timing::Platform platform =
        s["platform"] == "win32" ? timing::Platform::win32 : timing::Platform::linux;
    FrameTimer timer(s["family"].get<std::string>(), s["fourcc"].get<std::string>(), s["eye_h"].get<int32_t>(),
                     s["stereo"].get<bool>(), s["nominal_period_ns"].get<int64_t>(), platform,
                     s["clock_domain"].get<std::string>());
    const json &events = s["events"];
    size_t k = 0;
    for (size_t i = 0; i < s["arrival_ns"].size(); i++) {
      const auto seq = static_cast<int64_t>(i);
      for (; k < events.size() && events[k][0].get<int64_t>() <= seq; k++) {
        const json &e = events[k];
        timer.note_control(e[1].get<std::string>(), e[2].get<double>(), e[0].get<int64_t>(), e[3].get<bool>(),
                           e[4].is_null() ? std::optional<int64_t>() : e[4].get<int64_t>(),
                           e.size() > 5 && e[5].get<bool>());
      }
      const auto t = timer.frame(seq, s["arrival_ns"][i].get<int64_t>());
      check_timing(c, "frame " + std::to_string(seq), t, s["frame_timing"][i], tol);
      const json &w = s["certain_setting"][i];
      const auto got = timer.last_setting();
      c.truth("certain_setting " + std::to_string(seq),
              w.is_null() ? !got : (got && got->first == w[0].get<int64_t>() && got->second == w[1].get<double>()));
    }
  }

  // the time of a stream's first picture
  for (const json &p : v["first_picture"]) {
    Check c(r, "first_picture " + p.dump());
    c.equal("time", timing::first_picture_ns(p[0].get<int64_t>(), p[1].get<int64_t>(),
                                             p[2].is_null() ? std::optional<int64_t>() : p[2].get<int64_t>()),
            p[3].get<int64_t>());
  }

  // exposure estimates
  for (const json &e : v["exposure"]) {
    Check c(r, "exposure " + e.dump());
    const auto model = timing::timing_model(e["family"].get<std::string>(), e["fourcc"].get<std::string>(),
                                       e["eye_h"].get<int32_t>(), true);
    auto opt_i = [](const json &j) { return j.is_null() ? std::optional<int64_t>() : j.get<int64_t>(); };
    const auto [ex, unc] = timing::exposure_estimate(
        model ? &*model : nullptr, e["auto"].get<bool>(),
        e["control_value"].is_null() ? std::optional<double>() : e["control_value"].get<double>(),
        opt_i(e["period_ns"]), opt_i(e["mode_period_ns"]));
    c.equal("exposure_ns", ex, e["exposure_ns"].get<int64_t>());
    c.equal("uncertainty_ns", unc, e["uncertainty_ns"].get<int64_t>());
  }
  // mains_rows: the readout, the exposure and the latency of the Sunplus families in every mode rate
  for (const json &q : v["mains_rows"]) {
    const int64_t period = q["nominal_period_ns"].get<int64_t>();
    Check c(r, "mains_rows " + q["family"].get<std::string>() + " " + q["fourcc"].dump() + q["eye_h"].dump() +
                   " stereo " + q["stereo"].dump() + " " + q["fps"].dump());
    const bool stereo = q["stereo"].get<bool>();
    const auto m = timing::timing_model(q["family"].get<std::string>(), q["fourcc"].get<std::string>(),
                                        q["eye_h"].get<int32_t>(), stereo, period);
    if (!c.truth("model", m.has_value())) continue;
    c.close("row_time_ns", m->row_time_ns, q["row_time_ns"].get<double>(), 0.001);
    c.equal("offset_ns", m->offset_ns, q["offset_ns"].get<int64_t>());
    c.equal("offset_uncertainty_ns", m->offset_uncertainty_ns, q["offset_uncertainty_ns"].get<int64_t>());
    c.equal("next_offset_ns", m->next_offset_ns.value_or(0), q["next_offset_ns"].get<int64_t>());
    c.equal("next_offset_uncertainty_ns", m->next_offset_uncertainty_ns,
            q["next_offset_uncertainty_ns"].get<int64_t>());
    const auto *ab = timing::anti_banding_of(&*m, period);
    const timing::ExposureLatency latency = timing::exposure_latency(&*m, stereo, period);
    c.equal("latency_frames", latency.frames, q["latency_frames"].get<int64_t>());
    c.equal("latency_first_eye", latency.first, q["latency_first_eye"].get<int64_t>());
    for (const json &x : q["manual"]) {
      const auto got = timing::anti_banding_exposure(&*m, ab, x[1].get<double>(), x[0].get<int64_t>());
      const timing::ExposureLatency after = timing::exposure_latency(&*m, stereo, period, got);
      c.equal("latency after " + x.dump(), after.frames, x[3].get<int64_t>());
      c.equal("... in its first eye " + x.dump(), after.first, x[4].get<int64_t>());
      if (!c.truth("manual " + x.dump(), got.has_value() == !x[2].is_null()) || !got) continue;
      c.equal("exposure_ns " + x.dump(), got->first, x[2][0].get<int64_t>());
      c.equal("uncertainty_ns " + x.dump(), got->second, x[2][1].get<int64_t>());
    }
    for (const json &a : q["auto"]) {
      const auto filt = a["filter"].is_null() ? std::optional<int64_t>() : a["filter"].get<int64_t>();
      const auto [e, u] =
          timing::exposure_estimate(&*m, true, 2496.0, a["period_ns"].get<int64_t>(), period, std::nullopt,
                                    timing::auto_longest_exposure(&*m, filt));
      c.equal("auto exposure_ns " + a.dump(), e, a["exposure_ns"].get<int64_t>());
      c.equal("auto uncertainty_ns " + a.dump(), u, a["uncertainty_ns"].get<int64_t>());
      c.equal("auto_frame_period_ns " + a.dump(), timing::auto_frame_period_ns(&*m, filt, period).value_or(-1),
              a["auto_frame_period_ns"].is_null() ? -1 : a["auto_frame_period_ns"].get<int64_t>());
    }
  }
  return r;
}

}  // namespace depz::parity
