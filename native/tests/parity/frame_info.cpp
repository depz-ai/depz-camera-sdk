// SPDX-License-Identifier: Apache-2.0
//
// contracts/frame-info/vectors.json: the entries of the ring, polls of the
// ring, poll_newest, the counter pairing (depz_camera_sdk.cameras.frame_info) and a live
// Odin's stream through the poller and the frame timer (CameraSource._make_record_poller).
#include <algorithm>
#include <map>
#include <memory>

#include "cameras/frame_info.hpp"
#include "parity.hpp"
#include "sources/frame_records.hpp"
#include "timing/exposure_model.hpp"
#include "timing/frame_timer.hpp"

namespace depz::parity {

namespace fi = depz::cameras::frame_info;

namespace {

std::vector<uint8_t> unhex(const std::string &h) {
  std::vector<uint8_t> out;
  for (size_t i = 0; i + 1 < h.size(); i += 2)
    out.push_back(static_cast<uint8_t>(std::stoi(h.substr(i, 2), nullptr, 16)));
  return out;
}

json rec_json(const fi::FrameRecord &r) {
  return {{"counter", r.counter}, {"tick", r.tick}, {"exposure_lines", r.exposure_lines},
          {"frame_length_lines", r.frame_length_lines}};
}

// The XDATA a ring snapshot holds: the head and the ring (0xFF elsewhere).
struct Snapshot {
  int32_t head = 0;
  std::vector<uint8_t> ring;
  int32_t read(int32_t a) const {
    if (a == fi::kHead) return head;
    const int32_t i = a - fi::kRing;
    return (i >= 0 && static_cast<size_t>(i) < ring.size()) ? ring[static_cast<size_t>(i)] : 0xFF;
  }
};

Snapshot snapshot(const json &j) { return {j["head"].get<int32_t>(), unhex(j["ring_hex"].get<std::string>())}; }

// live: the reference's stream (make_frame_info_vectors.py live()) replayed through the native
// FrameRecordPoller and FrameTimer wired as the camera capture's make_record_poller wires them.
void run_live(Result &r, const json &l) {
  Check c(r, "live");
  const json &fw = l["firmware"];
  const int64_t period = l["nominal_period_ns"].get<int64_t>();
  timing::FrameTimer timer(l["family"].get<std::string>(), l["fourcc"].get<std::string>(), l["eye_h"].get<int32_t>(),
                           l["stereo"].get<bool>(), period, timing::Platform::linux,
                           l["clock_domain"].get<std::string>());
  for (const json &ctl : l["controls"])
    timer.note_control(ctl[0].get<std::string>(), ctl[1].get<double>(), ctl[2].get<int64_t>());
  if (!c.truth("record_config", timer.record_config().has_value() && timer.model().has_value())) return;
  auto mem = std::make_shared<std::map<int32_t, int32_t>>();
  auto clock_times = std::make_shared<std::vector<int64_t>>();
  struct Ring final : sources::FrameRecords {
    fi::FrameRingReader rd;
    Ring(std::shared_ptr<std::map<int32_t, int32_t>> m, std::shared_ptr<std::vector<int64_t>> times)
        : rd([m](int32_t a) { auto it = m->find(a); return it == m->end() ? 0xFF : it->second; }, {},
             [times] {
               const int64_t t = times->front();
               times->erase(times->begin());
               return t;
             }) {}
    fi::FrameRingReader &reader() override { return rd; }
  };
  int64_t now = 0;
  const timing::TimingModel model = *timer.model();
  sources::FrameRecordPoller poller(
      std::make_unique<Ring>(mem, clock_times), *timer.record_config(),
      [&timer, model](int64_t frame, int64_t counter, const fi::FrameRecord &rec) {
        const auto got = timing::record_exposure(model, rec.exposure_lines);
        if (!got) return;
        timer.note_frame_record(frame, got->first, got->second,
                                timing::CameraFrameRecord{frame, counter, rec.exposure_lines, rec.frame_length_lines});
      },
      [&timer] { timer.clear_frame_records(); }, [&timer] { return timer.auto_exposure(); }, [&now] { return now; });
  const int64_t t0 = fw["t0_ns"].get<int64_t>(), lag = fw["lag_frames"].get<int64_t>(),
                before = fw["before_ns"].get<int64_t>(), n = fw["frames"].get<int64_t>();
  std::vector<std::pair<int64_t, int64_t>> writes;  // (time, frame)
  for (int64_t f = 0; f < n; f++) writes.emplace_back(t0 + (f + lag) * period - before, f);
  std::sort(writes.begin(), writes.end());
  size_t w = 0;
  auto firmware = [&](int64_t until) {
    for (; w < writes.size() && writes[w].first <= until; w++) {
      const int64_t f = writes[w].second;
      const int64_t cnt = fw["counter_base"].get<int64_t>() + f;
      const int32_t slot = static_cast<int32_t>((cnt - 1) % fi::kSlots);
      fi::FrameRecord rec{};
      rec.counter = static_cast<decltype(rec.counter)>(cnt & 0xFFFF);
      rec.tick = static_cast<decltype(rec.tick)>((fw["tick_base"].get<int64_t>() + fw["tick_step"].get<int64_t>() * f) &
                                                 0xFFFFFF);
      rec.exposure_lines = static_cast<decltype(rec.exposure_lines)>(
          fw["exposure_lines_base"].get<int64_t>() +
          fw["exposure_lines_step"].get<int64_t>() * (f % fw["exposure_lines_mod"].get<int64_t>()));
      rec.frame_length_lines = static_cast<decltype(rec.frame_length_lines)>(fw["frame_length_lines"].get<int64_t>());
      const auto e = fi::entry_bytes(rec);
      for (int32_t i = 0; i < fi::kEntry; i++) (*mem)[fi::kRing + slot * fi::kEntry + i] = e[static_cast<size_t>(i)];
      (*mem)[fi::kHead] = static_cast<int32_t>(cnt % fi::kSlots);
    }
  };
  std::map<int64_t, const json *> want_frames, want_polls;
  for (const json &f : l["frames"]) want_frames[f["sequence"].get<int64_t>()] = &f;
  for (const json &p : l["polls"]) want_polls[p["after_frame"].get<int64_t>()] = &p;
  for (int64_t k = 0; k < n; k++) {
    const int64_t tk = t0 + k * period;
    if (auto it = want_frames.find(k); it != want_frames.end()) {
      const json &want = *it->second;
      firmware(tk);
      poller.note_frame(k, tk);
      const auto t = timer.frame(k, want["arrival_ns"].get<int64_t>());
      const auto got = timer.last_frame_record();
      const std::string at = "frame " + std::to_string(k) + " ";
      c.equal(at + "exposure_ns", t.exposure_ns, want["exposure_ns"].get<int64_t>());
      c.equal(at + "exposure_uncertainty_ns", t.exposure_uncertainty_ns, want["exposure_uncertainty_ns"].get<int64_t>());
      const json &wr = want["frame_record"];
      if (c.truth(at + "frame_record", got.has_value() == !wr.is_null()) && got) {
        c.equal(at + "record.frame", got->frame, wr["frame"].get<int64_t>());
        c.equal(at + "record.counter", got->counter, wr["counter"].get<int64_t>());
        c.equal(at + "record.exposure_lines", got->exposure_lines, wr["exposure_lines"].get<int64_t>());
        c.equal(at + "record.frame_length_lines", got->frame_length_lines, wr["frame_length_lines"].get<int64_t>());
      }
    }
    if (auto it = want_polls.find(k); it != want_polls.end()) {
      const json &want = *it->second;
      const int64_t a = want["head_read_ns"][0].get<int64_t>();
      firmware(a);
      now = want["resolve_ns"].get<int64_t>();
      clock_times->assign({a, want["head_read_ns"][1].get<int64_t>()});
      const int64_t handed = poller.poll_once();
      const std::string at = "poll after frame " + std::to_string(k) + " ";
      c.equal(at + "handed", handed, want["handed"].get<int64_t>());
      const json &off = want["offset"];
      c.truth(at + "offset", off.is_null() ? !poller.offset().has_value()
                                           : poller.offset() == std::optional<int64_t>(off.get<int64_t>()));
    }
  }
}

}  // namespace

Result run_frame_info(const std::filesystem::path &contracts) {
  Result r;
  const json v = load(contracts / "frame-info" / "vectors.json");
  {
    Check c(r, "constants");
    c.equal("head", fi::kHead, v["head"].get<int32_t>());
    c.equal("ring", fi::kRing, v["ring"].get<int32_t>());
    c.equal("slots", fi::kSlots, v["slots"].get<int32_t>());
    c.equal("entry", fi::kEntry, v["entry"].get<int32_t>());
    c.equal("check_seed", fi::kCheckSeed, v["check_seed"].get<int32_t>());
  }
  for (const json &e : v["entries"]) {
    Check c(r, "entries " + e["hex"].get<std::string>());
    const auto b = unhex(e["hex"].get<std::string>());
    const auto rec = fi::parse_entry(b.data(), b.size());
    if (e["record"].is_null()) {
      c.truth("parsed an entry that is not one", !rec.has_value());
      continue;
    }
    if (!c.truth("not parsed", rec.has_value())) continue;
    c.truth("record " + rec_json(*rec).dump(), rec_json(*rec) == e["record"]);
    const auto again = fi::entry_bytes(*rec);
    c.truth("entry_bytes", std::vector<uint8_t>(again.begin(), again.end()) == b);
  }
  // one reader over both snapshots, as the firmware wrote them
  Snapshot mem = snapshot(v["polls"][0]["ring"]);
  fi::FrameRingReader reader([&mem](int32_t a) { return mem.read(a); });
  size_t k = 0;
  for (const json &p : v["polls"]) {
    Check c(r, "polls[" + std::to_string(k++) + "]");
    mem = snapshot(p["ring"]);
    json got = json::array();
    for (const auto &rec : reader.poll()) got.push_back(rec_json(rec));
    c.truth("records " + got.dump().substr(0, 200), got == p["records"]);
  }
  {
    Check c(r, "newest");
    const json &n = v["newest"];
    const Snapshot s2 = snapshot(v["polls"][1]["ring"]);
    fi::FrameRingReader nr([&s2](int32_t a) { return s2.read(a); });
    nr.seed(n["seed"]["head"].get<int64_t>(), n["seed"]["counter"].get<int64_t>());
    json got = json::array();
    for (const auto &[cnt, rec] : nr.poll_newest()) got.push_back({cnt, rec_json(rec)});
    c.truth("returns " + got.dump(), got == n["returns"]);
    c.truth("newest", n["newest"].is_null() ? !nr.newest : (nr.newest && *nr.newest == n["newest"].get<int64_t>()));
  }
  {
    Check c(r, "pairing");
    const json &p = v["pairing"];
    fi::CounterPairing pair(p["before_ns"].get<int64_t>(), p["after_ns"].get<int64_t>(), p["agree"].get<int64_t>(),
                            p["lag"].get<int64_t>());
    for (const json &f : p["frames"]) pair.note_frame(f[0].get<int64_t>(), f[1].get<int64_t>());
    size_t i = 0;
    for (const json &s : p["samples"]) {
      pair.note_sample(s["a_ns"].get<int64_t>(), s["b_ns"].get<int64_t>(), s["counter"].get<int64_t>());
      const std::string ev = pair.resolve(s["b_ns"].get<int64_t>());
      const std::string at = "sample " + std::to_string(i++);
      c.equal(at + " event", ev, s["event"].get<std::string>());
      c.truth(at + " offset", s["offset"].is_null() ? !pair.offset
                                                     : (pair.offset && *pair.offset == s["offset"].get<int64_t>()));
    }
    c.equal("slips", pair.slips, p["slips"].get<int64_t>());
  }
  if (v.contains("live")) run_live(r, v["live"]);
  return r;
}

}  // namespace depz::parity
