// SPDX-License-Identifier: Apache-2.0
#include "timing/frame_timer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

#include "common/pynum.hpp"
#include "timing/exposure_model.hpp"

namespace depz::timing {

namespace {

constexpr int64_t kU32 = int64_t{1} << 32;
constexpr int64_t kAutoManual = 1;  // V4L2_EXPOSURE_MANUAL
constexpr size_t kRecordsKept = 256;
constexpr size_t kControlsKept = 16;

int64_t grid_rms_ns() { return py::round_int(static_cast<double>(kUvcMeta.scr_grid_ns) / std::sqrt(12.0)); }

// Python's `a or b` of two optional integers (0 is false).
std::optional<int64_t> or_else(std::optional<int64_t> a, std::optional<int64_t> b) {
  return (a && *a != 0) ? a : b;
}

}  // namespace

ClockSync new_clock_sync(int64_t clock_hz) { return ClockSync(clock_hz, kClockSync); }

FrameTimer::FrameTimer(std::string_view family, std::string_view fourcc, int32_t eye_h, bool stereo,
                       std::optional<int64_t> nominal_period_ns, Platform platform, std::string clock_domain)
    : platform_(platform),
      clock_domain_(std::move(clock_domain)),
      nominal_period_(nominal_period_ns),
      delay_(kUvcMeta.completion_delay_ns),
      delay_unc_(kUvcMeta.completion_delay_uncertainty_ns) {
  model_ = timing_model(family, fourcc, eye_h, stereo, nominal_period_ns);
  anti_banding_ = anti_banding_of(model_ ? &*model_ : nullptr, platform, stereo, nominal_period_ns);
  latency_frames_ = mode_latency_frames(model_ ? &*model_ : nullptr, platform, stereo, nominal_period_ns);
  gain_latency_frames_ = timing::gain_latency_frames(model_ ? &*model_ : nullptr, anti_banding_ != nullptr, latency_frames_);
  rule_unc_ = period_rule_uncertainty(model_ ? &*model_ : nullptr, platform, stereo, nominal_period_ns);
  if (model_) {
    sync_.emplace(new_clock_sync(model_->clock_hz));
    record_config_ = model_->frame_record;
  }
  reset_locked();
}

void FrameTimer::reset() {
  std::lock_guard<std::mutex> lock(mu_);
  reset_locked();
}

void FrameTimer::reset_locked() {
  if (sync_) sync_->reset();
  controls_.clear();
  last_end_.reset();
  filter_.reset();
  prev_seq_.reset();
  prev_ref_.reset();
  prev_ref_ticks_.reset();
  pts_end_.reset();
  pts_step_.reset();
  clock_period_.reset();
  frames_lost_ = 0;
  records_.clear();
  auto_latest_.reset();
  last_frame_record_.reset();
}

std::optional<int64_t> FrameTimer::period_ns() {
  std::lock_guard<std::mutex> lock(mu_);
  return or_else(clock_period_, nominal_period_);
}

std::optional<int64_t> FrameTimer::clock_period_ns() {
  std::lock_guard<std::mutex> lock(mu_);
  return clock_period_;
}

int64_t FrameTimer::frames_lost() {
  std::lock_guard<std::mutex> lock(mu_);
  return frames_lost_;
}

std::optional<CameraFrameRecord> FrameTimer::last_frame_record() {
  std::lock_guard<std::mutex> lock(mu_);
  return last_frame_record_;
}

// ---- controls -------------------------------------------------------------------

void FrameTimer::note_control(std::string_view name, std::optional<double> value, int64_t frame, bool written,
                              std::optional<int64_t> at_ns) {
  if ((name != "auto_exposure" && name != "exposure" && name != "power_line_frequency" && name != "gain") || !value)
    return;
  std::lock_guard<std::mutex> lock(mu_);
  if (name == "power_line_frequency") {
    filter_ = py::trunc_int(*value);
    return;
  }
  note_control_locked(name, *value, frame, written, at_ns);
}

std::optional<bool> FrameTimer::auto_exposure() {
  std::lock_guard<std::mutex> lock(mu_);
  return auto_latest_;
}

namespace {

// Whether manual exposure `nw` (of value nv) is shorter than `old` (of value ov).
bool shorter(const std::optional<Snap> &nw, const std::optional<Snap> &old, double nv, double ov) {
  if (!nw || !old) return false;
  if (old->kind == SnapKind::above) return nw->kind != SnapKind::above || nv < ov;
  return nw->kind != SnapKind::above && nw->e < old->e;
}

}  // namespace

std::optional<std::pair<int64_t, std::optional<int64_t>>> FrameTimer::latch_frame(int64_t at_ns) const {
  if (anti_banding_ == nullptr || !anti_banding_->latch || !last_end_ || !clock_period_ || *clock_period_ == 0)
    return std::nullopt;
  const auto [last, end] = *last_end_;
  const int64_t p = *clock_period_;
  const int64_t x = at_ns - (end - anti_banding_->latch->before_last_row_ns);
  const int64_t k = py::floordiv(x, p);
  const int64_t n = last + k + 1;
  const int64_t d = x - k * p;
  const int64_t unc = anti_banding_->latch->uncertainty_ns;
  std::optional<int64_t> other;
  if (d < unc)
    other = n - 1;
  else if (p - d < unc)
    other = n + 1;
  return std::make_pair(n, other);
}

void FrameTimer::note_control_locked(std::string_view name, double value, int64_t frame, bool written,
                                     std::optional<int64_t> at_ns) {
  if (name == "auto_exposure") auto_latest_ = py::trunc_int(value) != kAutoManual;
  if (name == "exposure" && platform_ == Platform::win32) {
    // DirectShow gives log2 seconds, made from the UVC value in the UVC spec's unit: back to it
    value = py::round_digits(std::pow(2.0, value) * 1e9 / static_cast<double>(kDirectshowUvcUnitNs), 6);
  }
  auto &hist = controls_[std::string(name)];
  int64_t latency = name == "gain" ? gain_latency_frames_ : latency_frames_;
  std::optional<int64_t> filt;
  std::optional<int64_t> other;
  if (name == "exposure" && anti_banding_ != nullptr) {
    if (written) filt = filter_;
    if (written && auto_latest_ == false) {
      latency = anti_banding_->latency_frames;
      if (!hist.empty()) {
        const std::optional<Snap> old = anti_banding_exposure(anti_banding_, hist.back().value, hist.back().filter);
        const std::optional<Snap> nw = anti_banding_exposure(anti_banding_, value, filt);
        if (stretches_frame(model_ ? &*model_ : nullptr, old) && shorter(nw, old, value, hist.back().value))
          latency = anti_banding_->shorten_from_stretch_latency_frames;
      }
      if (at_ns) {
        // further from the source's frame than the camera's timing can move it: the clocks
        // disagree (a stale last frame, another clock) - the source's frame
        if (const auto got = latch_frame(*at_ns);
            got && std::llabs(got->first - frame) <= anti_banding_->latch->max_shift_frames) {
          frame = got->first;
          other = got->second;
        }
      }
    }
  }
  const double effective =
      hist.empty() ? -std::numeric_limits<double>::infinity() : static_cast<double>(frame + latency);
  if (!hist.empty() && hist.back().value == value && (!written || hist.back().filter == filt))
    return;  // no change: a read-back of the same value, or the same write again
  std::optional<double> other_eff;
  if (other && !hist.empty()) other_eff = static_cast<double>(*other + latency);
  hist.push_back(Control{effective, value, filt, other_eff});
  if (hist.size() > kControlsKept) hist.erase(hist.begin(), hist.end() - kControlsKept);
}

const FrameTimer::Control *FrameTimer::entry_at(const std::string &name, int64_t frame) const {
  const Control *got = nullptr;
  auto it = controls_.find(name);
  if (it == controls_.end()) return got;
  for (const Control &c : it->second)
    if (c.effective <= static_cast<double>(frame)) got = &c;
  return got;
}

std::optional<std::pair<std::optional<FrameTimer::Entry>, FrameTimer::Entry>> FrameTimer::doubt_at(
    const std::string &name, int64_t frame) const {
  auto it = controls_.find(name);
  if (it == controls_.end()) return std::nullopt;
  const std::vector<Control> &hist = it->second;
  for (size_t i = 0; i < hist.size(); i++) {
    const Control &c = hist[i];
    if (c.other && std::min(c.effective, *c.other) <= static_cast<double>(frame) &&
        static_cast<double>(frame) < std::max(c.effective, *c.other)) {
      std::optional<Entry> before;
      if (i > 0) before = Entry{hist[i - 1].value, hist[i - 1].filter};
      return std::make_pair(before, Entry{c.value, c.filter});
    }
  }
  return std::nullopt;
}

std::pair<int64_t, int64_t> FrameTimer::estimate(const std::optional<Entry> &entry, std::optional<bool> automatic,
                                                 std::optional<int64_t> period) const {
  const TimingModel *m = model_ ? &*model_ : nullptr;
  const std::optional<double> value = entry ? std::optional<double>(entry->value) : std::nullopt;
  const std::optional<Snap> snapped =
      (entry && automatic == false) ? anti_banding_exposure(anti_banding_, value, entry->filter) : std::nullopt;
  return exposure_estimate(m, automatic, value, period, nominal_period_, snapped, rule_unc_,
                           automatic == true ? auto_longest_exposure(m, filter_) : std::nullopt);
}

std::optional<double> FrameTimer::gain_at(int64_t sequence) {
  std::lock_guard<std::mutex> lock(mu_);
  return control_at("gain", sequence);
}

std::optional<double> FrameTimer::control_at(const std::string &name, int64_t frame) const {
  const Control *c = entry_at(name, frame);
  return c ? std::optional<double>(c->value) : std::nullopt;
}

// ---- the camera's own records ---------------------------------------------------

void FrameTimer::note_frame_record(int64_t sequence, int64_t exposure_ns, int64_t exposure_uncertainty_ns,
                                   std::optional<CameraFrameRecord> record) {
  std::lock_guard<std::mutex> lock(mu_);
  records_[sequence] = Record{exposure_ns, exposure_uncertainty_ns, record};
  while (records_.size() > kRecordsKept) records_.erase(records_.begin());
}

void FrameTimer::clear_frame_records() {
  std::lock_guard<std::mutex> lock(mu_);
  records_.clear();
}

std::optional<FrameTimer::Record> FrameTimer::record_for(int64_t sequence, std::optional<bool> auto_exposure) const {
  if (auto it = records_.find(sequence); it != records_.end()) return it->second;
  if (!record_config_ || auto_exposure == false || records_.empty()) return std::nullopt;
  const int64_t stale = record_config_->max_staleness_frames;
  // the nearest record (the later one on a tie)
  int64_t nearest = records_.begin()->first;
  for (const auto &[k, r] : records_) {
    const int64_t d = std::llabs(k - sequence), dn = std::llabs(nearest - sequence);
    if (d < dn || (d == dn && k > nearest)) nearest = k;
  }
  if (std::llabs(nearest - sequence) > stale) return std::nullopt;
  const int64_t lo = sequence - record_config_->window_frames;
  std::vector<int64_t> keys;
  for (const auto &[k, r] : records_)
    if (lo <= k && k <= sequence + stale) keys.push_back(k);
  if (keys.size() < 2) return std::nullopt;  // how fast the exposure moves is not known yet
  double rate = 0.0;
  for (size_t i = 1; i < keys.size(); i++) {
    const int64_t j = keys[i - 1], k = keys[i];
    const double r = static_cast<double>(std::llabs(records_.at(k).e - records_.at(j).e)) / static_cast<double>(k - j);
    if (i == 1 || r > rate) rate = r;
  }
  Record out = records_.at(nearest);
  out.u += static_cast<int64_t>(std::ceil(rate * static_cast<double>(std::llabs(nearest - sequence))));
  return out;
}

// ---- frames -----------------------------------------------------------------------

std::optional<int64_t> FrameTimer::readout_end_ticks(int64_t sequence, const UvcFrameTime &device) {
  if (!device.pts) return std::nullopt;
  const int64_t pts = *device.pts;
  const int64_t b = device.first_data_stc ? 1 : 2;
  const int64_t i = sequence - b;
  if (pts_end_ && i == pts_end_->first + 1) {
    const int64_t d = py::mod(pts - pts_end_->second, kU32);
    if (0 < d && d < kU32 / 2) pts_step_ = d;
  }
  pts_end_ = std::make_pair(i, pts);
  if (!pts_step_) return std::nullopt;
  return py::mod(pts + b * *pts_step_, kU32);
}

FrameTiming FrameTimer::frame(int64_t sequence, int64_t arrival_ns, const UvcFrameTime *device,
                              std::optional<int64_t> utc_offset_ns) {
  std::lock_guard<std::mutex> lock(mu_);
  const TimingModel *m = model_ ? &*model_ : nullptr;
  if (prev_seq_ && sequence > *prev_seq_ + 1) frames_lost_ += sequence - *prev_seq_ - 1;
  const bool consecutive = prev_seq_ && sequence == *prev_seq_ + 1;

  RefEvent ref = RefEvent::arrival;
  int64_t ref_host = arrival_ns;
  int64_t ref_unc = 0;
  std::optional<int64_t> ref_ticks;
  if (m != nullptr && device != nullptr && sync_) {
    bool dropped = false;
    if (device->sync_stc && device->sync_host_ns) {
      sync_->add(*device->sync_stc, *device->sync_host_ns);
      dropped = sync_->dropped;
    }
    RefEvent event = m->ref;
    std::optional<int64_t> ticks;
    switch (m->ref) {
      case RefEvent::pts: ticks = device->pts; break;
      case RefEvent::first_data: ticks = device->first_data_stc; break;
      case RefEvent::eof:
        if (device->complete) ticks = device->eof_stc;
        break;
      default: break;
    }
    if (m->next_offset_ns) {
      const std::optional<int64_t> end = readout_end_ticks(sequence, *device);
      if (!ticks && end) {
        event = RefEvent::next_pts;
        ticks = end;
      }
    }
    if (ticks && sync_->synced() && !dropped) {
      ref = event;
      ref_ticks = ticks;
      ref_host = *sync_->to_host_ns(*ticks) - delay_;
      const int64_t grid = (event == RefEvent::pts || event == RefEvent::next_pts) ? 0 : grid_rms_ns();
      const int64_t u = sync_->uncertainty_ns();
      ref_unc = py::trunc_int(std::sqrt(static_cast<double>(u * u + grid * grid + delay_unc_ * delay_unc_)));
    }
  }

  // the frame period: from the camera clock only (consecutive frames timed by the same
  // event; next_pts: the PTS step), else the mode's nominal one. Never from arrivals:
  // their jitter is the host's, and a period rule would turn it into an exposure
  if (ref == RefEvent::next_pts) {
    clock_period_ = sync_->ticks_to_ns(*pts_step_);
  } else if (ref_ticks && prev_ref_ticks_ && consecutive && prev_ref_ == ref) {
    clock_period_ = sync_->ticks_to_ns(py::mod(*ref_ticks - *prev_ref_ticks_, kU32));
  }
  prev_ref_ = ref;
  prev_ref_ticks_ = ref_ticks;
  prev_seq_ = sequence;
  const std::optional<int64_t> period = or_else(clock_period_, nominal_period_);

  const std::optional<double> auto_v = control_at("auto_exposure", sequence);
  std::optional<bool> automatic;
  if (auto_v) automatic = py::trunc_int(*auto_v) != kAutoManual;
  std::optional<Record> got;
  if (!records_.empty()) got = record_for(sequence, automatic);
  int64_t e = 0, e_unc = 0;
  if (got) {
    e = got->e;
    e_unc = got->u;
    last_frame_record_ = got->rec;
  } else {
    last_frame_record_.reset();
    const Control *entry = entry_at("exposure", sequence);
    std::optional<Entry> in_force;
    if (entry != nullptr) in_force = Entry{entry->value, entry->filter};
    std::tie(e, e_unc) = estimate(in_force, automatic, period);
    if (const auto doubt = doubt_at("exposure", sequence)) {
      // in force from one of two frames: this frame has either value - both covered
      const auto a = estimate(doubt->first, automatic, period);
      const auto b = estimate(doubt->second, automatic, period);
      const int64_t lo = std::min(a.first - a.second, b.first - b.second);
      const int64_t hi = std::max(a.first + a.second, b.first + b.second);
      e = py::floordiv(lo + hi, 2);
      e_unc = py::floordiv(hi - lo + 1, 2);
    }
  }
  FrameTiming t = frame_timing(m, ref, ref_host, ref_unc, e, e_unc, clock_domain_, utc_offset_ns, platform_);
  if (ref != RefEvent::arrival) last_end_ = std::make_pair(sequence, t.exposure_end_ns);
  return t;
}

}  // namespace depz::timing
