// SPDX-License-Identifier: Apache-2.0
#include "timing/exposure_model.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdexcept>
#include <vector>

#include "common/pynum.hpp"

namespace depz::timing {

namespace {

std::string upper(std::string_view s) {
  std::string out(s);
  for (char &c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return out;
}

const tables::ExposureData &exposure_of(const TimingModel &m) {
  return *m.exposure;
}

// The line time the firmware counts the rows of a mains half period with: the sensor's row time, but
// for a firmware that turns one sensor's picture in the modes of mains_rows.turned_eyes_lines.
double mains_line(const tables::ExposureData &ex, double sensor_row_ns, int32_t eye_h, bool stereo,
                  std::optional<int64_t> nominal_period_ns, bool turned_eyes) {
  if (turned_eyes && ex.anti_banding && nominal_period_ns && *nominal_period_ns != 0) {
    const tables::MainsRowsData &mr = ex.anti_banding->mains_rows;
    for (int32_t i = 0; i < mr.n_turned_eyes_lines; i++) {
      const tables::TurnedEyesLine &m = mr.turned_eyes_lines[i];
      if (m.eye_h == eye_h && m.stereo == stereo &&
          std::abs(static_cast<double>(*nominal_period_ns) - 1e9 / m.fps) < 100000.0)
        return m.line_ns;
    }
  }
  return sensor_row_ns;
}

// units / units_per_half_period mains half periods as the firmware makes them: whole sensor rows
// out of the whole rows of one half period.
int64_t rows_exposure_ns(const TimingModel &m, const tables::AntiBandingData &ab, int64_t half_period_ns,
                         int64_t units) {
  const tables::MainsRowsData &mr = ab.mains_rows;
  const int64_t rows_per_half = py::trunc_int(static_cast<double>(half_period_ns) / m.mains_line_ns);
  const int64_t rows = std::max(mr.min_rows, units * rows_per_half / mr.units_per_half_period);
  return py::round_int(static_cast<double>(rows) * m.sensor_row_ns);
}

std::optional<int64_t> half_period(const tables::AntiBandingData &ab, int64_t filter) {
  for (int32_t i = 0; i < ab.n_halves; i++)
    if (ab.halves[i].filter == filter) return ab.halves[i].half_period_ns;
  return std::nullopt;
}

}  // namespace

const tables::FamilyData *family_table(std::string_view family) noexcept {
  for (const tables::FamilyData &f : tables::kFamilies)
    if (family == f.name) return &f;
  return nullptr;
}

const tables::FamilyData *mode_table(std::string_view family, int32_t eye_h,
                                     std::optional<int64_t> nominal_period_ns) noexcept {
  if (nominal_period_ns && *nominal_period_ns != 0)
    for (const tables::FastModeData &m : tables::kFastModes)
      if (family == m.table.name && m.eye_h == eye_h &&
          std::abs(static_cast<double>(*nominal_period_ns) - 1e9 / m.fps) < 100000.0)
        return &m.table;
  return family_table(family);
}

double readout_stretch(const tables::FamilyData *t, std::optional<int64_t> nominal_period_ns) {
  if (t == nullptr || t->readout_period_ns == 0 || !nominal_period_ns ||
      *nominal_period_ns <= t->readout_period_ns + 100'000)
    return 1.0;
  return py::true_div(*nominal_period_ns, t->readout_period_ns);
}

std::optional<TimingModel> timing_model(std::string_view family, std::string_view fourcc, int32_t eye_h,
                                        bool stereo, std::optional<int64_t> nominal_period_ns,
                                        bool turned_eyes) {
  const tables::FamilyData *t = mode_table(family, eye_h, nominal_period_ns);
  if (t == nullptr || eye_h <= 0) return std::nullopt;
  const std::string fc = upper(fourcc);
  const tables::ReadoutData *ro = nullptr;
  for (int32_t i = 0; i < t->n_readout; i++)
    if (fc == t->readout[i].fourcc) ro = &t->readout[i];
  if (ro == nullptr) return std::nullopt;
  const double k = readout_stretch(t, nominal_period_ns);
  const double scale = py::true_div(t->sensor_rows, eye_h) * static_cast<double>(ro->row_time_factor) * k;
  const double row_time = t->row_time_ns * scale;
  const double eye = stereo ? t->eye_offset_uncertainty_ns : 0.0;
  TimingModel m;
  m.family = std::string(family);
  m.clock_hz = t->device_clock_hz;
  m.ref = ro->ref;
  double offset_rows = ro->offset_rows;  // the height's own (offset_rows_by_eye_h) when it has one
  for (int32_t i = 0; i < ro->n_offset_rows_by_h; i++)
    if (ro->offset_rows_by_h[i].eye_h == eye_h) offset_rows = ro->offset_rows_by_h[i].offset_rows;
  m.offset_ns = py::round_int(static_cast<double>(ro->offset_ns) * k + offset_rows * row_time);
  m.offset_uncertainty_ns = py::round_int(static_cast<double>(ro->offset_uncertainty_ns) * k);
  m.rows = eye_h;
  m.row_time_ns = row_time;
  m.row_time_uncertainty_ns = t->row_time_uncertainty_ns * scale;
  m.extra_uncertainty_ns = py::trunc_int(std::hypot(eye, t->extra_uncertainty_ns));
  if (t->next_pts) {
    double off = static_cast<double>(t->next_pts->offset_ns);
    double unc = static_cast<double>(t->next_pts->offset_uncertainty_ns);
    if (k != 1.0) {
      const double longer = static_cast<double>(*nominal_period_ns - t->readout_period_ns);
      off += t->next_pts->offset_per_period * longer;
      unc += t->next_pts->offset_uncertainty_per_period * longer;
    }
    m.next_offset_ns = py::round_int(off);
    m.next_offset_uncertainty_ns = py::round_int(unc);
  }
  m.fourcc = fc;
  m.readout_stretch = k;
  m.sensor_row_ns = t->row_time_ns * static_cast<double>(ro->row_time_factor) * k;
  m.mains_line_ns = mains_line(t->exposure, m.sensor_row_ns, eye_h, stereo, nominal_period_ns, turned_eyes);
  m.latency_frames = t->exposure.latency_frames;
  m.exposure = &t->exposure;
  if (const auto &fr = t->exposure.frame_record; fr && record_line_time(m)) {
    FrameRecordConfig c;
    c.max_staleness_frames = fr->max_staleness_frames;
    c.window_frames = fr->window_frames;
    c.poll_ns = fr->poll_ns;
    c.manual_poll_ns = fr->manual_poll_ns;
    c.interrupt_before_frame_ns = fr->interrupt_before_frame_ns;
    c.interrupt_after_frame_ns = fr->interrupt_after_frame_ns;
    c.record_lag_frames = fr->record_lag_frames;
    c.pair_agree = fr->pair_agree;
    m.frame_record = c;
  }
  return m;
}

std::optional<std::pair<double, double>> record_line_time(const TimingModel &model) {
  if (model.exposure == nullptr) return std::nullopt;
  const auto &fr = exposure_of(model).frame_record;
  if (!fr) return std::nullopt;
  for (int32_t i = 0; i < fr->n_line_times; i++) {
    const tables::LineTimeData &l = fr->line_times[i];
    if (model.fourcc == l.fourcc && model.rows == l.rows) return std::make_pair(l.line_time_ns, l.uncertainty_ns);
  }
  return std::nullopt;
}

std::optional<std::pair<int64_t, int64_t>> record_exposure(const TimingModel &model, int64_t exposure_lines) {
  const auto got = record_line_time(model);
  if (!got) return std::nullopt;
  const auto [lt, unc] = *got;
  const double lines = static_cast<double>(exposure_lines);
  return std::make_pair(py::round_int(lines * lt), py::round_int(lines * unc + lt / 2));
}

const tables::AntiBandingData *anti_banding_of(const TimingModel *model, std::optional<int64_t> nominal_period_ns) {
  if (model == nullptr || model->exposure == nullptr || !nominal_period_ns || *nominal_period_ns == 0)
    return nullptr;
  const auto &ab = exposure_of(*model).anti_banding;
  return ab ? &*ab : nullptr;
}

std::optional<tables::PeriodRuleData> period_rule_of(const TimingModel *model) {
  if (model == nullptr || model->exposure == nullptr) return std::nullopt;
  std::optional<tables::PeriodRuleData> rule = exposure_of(*model).period_rule;
  if (rule && rule->scales_with_readout && model->readout_stretch != 1.0) {
    const double k = model->readout_stretch;
    for (int64_t *v :
         {&rule->nominal_period_ns, &rule->overhead_ns, &rule->overhead_uncertainty_ns, &rule->max_in_frame_ns})
      *v = py::round_int(static_cast<double>(*v) * k);
  }
  return rule;
}

std::optional<std::pair<int64_t, int64_t>> anti_banding_exposure(const TimingModel *model,
                                                                  const tables::AntiBandingData *ab,
                                                                  std::optional<double> control_value,
                                                                  std::optional<int64_t> filter_value) {
  if (model == nullptr || ab == nullptr || !control_value || !filter_value) return std::nullopt;
  const std::optional<int64_t> half = half_period(*ab, *filter_value);
  if (!half || *control_value != std::trunc(*control_value)) return std::nullopt;
  const tables::MainsRowsData &mr = ab->mains_rows;
  auto v = static_cast<int64_t>(*control_value);
  if (v < 1) return std::nullopt;
  for (int32_t i = 0; i < mr.n_ignored_values; i++)
    if (mr.ignored_values[i] == v) return std::nullopt;
  int64_t units = 1;
  if (v <= mr.one_half_period_to) {
    while (units <= v / 2) units *= 2;  // the power of two not above the value
  } else {
    units = mr.units_per_half_period;
    for (; v > mr.one_half_period_to; v /= 2) units += mr.units_per_half_period;
  }
  return std::make_pair(rows_exposure_ns(*model, *ab, *half, units),
                        py::round_int(static_cast<double>(ab->level_uncertainty_ns) + model->sensor_row_ns));
}

std::optional<double> uvc_exposure_value(double value, Platform platform) {
  // to the nearest, a half to the even one (Windows sends 312 for -5: 312.5)
  if (platform == Platform::win32)
    value = py::round_half_even(std::pow(2.0, value) * 1e9 / static_cast<double>(kDirectshowUvcUnitNs));
  if (!(value >= 1 && value < 2147483648.0)) return std::nullopt;
  return value;
}

ExposureLatency exposure_latency(const TimingModel *model, bool stereo, std::optional<int64_t> nominal_period_ns,
                                 std::optional<std::pair<int64_t, int64_t>> before) {
  if (model == nullptr || model->exposure == nullptr) {
    const int64_t n = model != nullptr ? model->latency_frames : 3;
    return {n, n};
  }
  const tables::ExposureData &ex = exposure_of(*model);
  const auto rule = period_rule_of(model);
  if (!ex.write_latency || !rule || !nominal_period_ns || *nominal_period_ns == 0)
    return {ex.latency_frames, ex.latency_frames};
  int64_t frame = rule->nominal_period_ns;
  if (before) frame = std::max(frame, before->first + rule->overhead_ns);
  const tables::WriteLatencyEyes &eyes = stereo ? ex.write_latency->both_eyes : ex.write_latency->one_eye;
  const double blanking = static_cast<double>(frame) - static_cast<double>(model->rows) * model->row_time_ns;
  const int64_t n = blanking >= static_cast<double>(eyes.needs_ns) ? eyes.frames_fit : eyes.frames;
  const bool one = eyes.first_eye_needs_ns && blanking >= static_cast<double>(*eyes.first_eye_needs_ns);
  return {n, one ? eyes.frames_fit : n};
}

std::optional<std::pair<int64_t, int64_t>> auto_longest_exposure(const TimingModel *model,
                                                                  std::optional<int64_t> filter_value) {
  if (model == nullptr || model->exposure == nullptr || !filter_value || *filter_value < 0 || *filter_value > 2)
    return std::nullopt;
  const tables::ExposureData &ex = exposure_of(*model);
  if (!ex.anti_banding) return std::nullopt;
  const tables::MainsRowsData &mr = ex.anti_banding->mains_rows;
  const std::optional<int64_t> half = half_period(*ex.anti_banding, *filter_value);
  if (!half) return std::nullopt;
  return std::make_pair(rows_exposure_ns(*model, *ex.anti_banding, *half,
                                         mr.auto_longest_half_periods[*filter_value] * mr.units_per_half_period),
                        ex.auto_longest_uncertainty_ns);
}

std::optional<int64_t> auto_frame_period_ns(const TimingModel *model, std::optional<int64_t> filter_value,
                                           std::optional<int64_t> nominal_period_ns) {
  const auto longest = auto_longest_exposure(model, filter_value);
  if (!longest || !nominal_period_ns || *nominal_period_ns == 0) return std::nullopt;
  const auto rule = period_rule_of(model);
  if (!rule) return *nominal_period_ns;
  return std::max(*nominal_period_ns, longest->first + rule->overhead_ns);
}

std::pair<int64_t, int64_t> exposure_estimate(const TimingModel *model, std::optional<bool> auto_exposure,
                                              std::optional<double> control_value, std::optional<int64_t> period_ns,
                                              std::optional<int64_t> mode_period_ns,
                                              std::optional<std::pair<int64_t, int64_t>> snapped,
                                              std::optional<std::pair<int64_t, int64_t>> auto_longest) {
  static const tables::ExposureData kNone{std::nullopt, 0.0,          false,       3, std::nullopt,
                                          std::nullopt, std::nullopt, std::nullopt};
  const tables::ExposureData &ex = (model != nullptr && model->exposure != nullptr) ? exposure_of(*model) : kNone;
  // the exposure whatever the period: the camera stretches the frame to it
  if (auto_exposure == false && snapped) return *snapped;
  const std::optional<double> unit = ex.unit_ns;
  const double row = model != nullptr ? model->row_time_ns : 0.0;
  std::optional<double> limit;
  if (period_ns) limit = static_cast<double>(*period_ns);
  std::optional<tables::PeriodRuleData> rule = period_rule_of(model);
  double longer = 2 * row;  // than the rule's own frame by more than this: another frame
  if (rule && mode_period_ns && *mode_period_ns != 0 && *mode_period_ns < rule->nominal_period_ns + 100000)
    longer = std::max(longer, static_cast<double>(*mode_period_ns - rule->nominal_period_ns));  // "90 fps" is 90.7
  if (rule && mode_period_ns && *mode_period_ns != 0 &&
      static_cast<double>(*mode_period_ns) > static_cast<double>(rule->nominal_period_ns) + longer) {
    rule.reset();  // the mode sets the period
    limit = static_cast<double>(*mode_period_ns);
  }
  const bool has_period = period_ns && *period_ns != 0;
  std::optional<double> e, u;
  const bool readable = control_value && unit && *unit != 0 &&
                        (auto_exposure == false || (auto_exposure == true && ex.readback_under_auto));
  if (readable) {
    e = *control_value * *unit;
    u = *e * ex.unit_rel_uncertainty + row / 2;
  } else if (rule && auto_exposure && has_period) {
    if (static_cast<double>(*period_ns) > static_cast<double>(rule->nominal_period_ns) + longer) {
      e = static_cast<double>(*period_ns - rule->overhead_ns);
      u = static_cast<double>(rule->overhead_uncertainty_ns);
    } else {
      limit = static_cast<double>(rule->max_in_frame_ns);
    }
  }
  if (!e) {
    if (!limit && rule) limit = static_cast<double>(rule->max_in_frame_ns);
    if (auto_exposure == true && auto_longest && limit &&
        static_cast<double>(auto_longest->first + auto_longest->second) < *limit)
      limit = static_cast<double>(auto_longest->first + auto_longest->second);
    if (!limit) return {0, 0};
    e = u = *limit / 2;
  }
  if (has_period) {
    e = std::min(*e, static_cast<double>(*period_ns));
    u = std::min(*u, static_cast<double>(*period_ns));
  }
  return {py::round_int(*e), py::round_int(*u)};
}

FrameTiming frame_timing(const TimingModel *model, RefEvent ref, int64_t ref_host_ns, int64_t ref_uncertainty_ns,
                         int64_t exposure_ns, int64_t exposure_uncertainty_ns, const std::string &clock_domain,
                         std::optional<int64_t> utc_offset_ns, Platform platform, std::optional<double> gain) {
  const int32_t rows = model != nullptr ? model->rows : 1;
  const double rt = model != nullptr ? model->row_time_ns : 0.0;
  const double span = static_cast<double>(rows - 1) * rt;
  std::vector<double> parts = {static_cast<double>(ref_uncertainty_ns)};
  double row0 = 0.0;
  std::string source;
  if (ref == RefEvent::arrival) {
    const FallbackData &fb = fallback(platform);
    const int64_t last = ref_host_ns + fb.last_row_offset_ns;
    row0 = static_cast<double>(last) - span;
    parts.push_back(static_cast<double>(fb.uncertainty_ns));
    source = "arrival";
  } else {
    if (model == nullptr) throw std::invalid_argument("a camera-clock reference needs the family's model");
    if (ref == RefEvent::next_pts) {
      if (!model->next_offset_ns) throw std::invalid_argument("the camera family has no next_pts");
      row0 = static_cast<double>(ref_host_ns + *model->next_offset_ns) - span;
      parts.push_back(static_cast<double>(model->next_offset_uncertainty_ns));
    } else {
      if (ref == RefEvent::eof)
        row0 = static_cast<double>(ref_host_ns + model->offset_ns) - span;
      else
        row0 = static_cast<double>(ref_host_ns + model->offset_ns);
      parts.push_back(static_cast<double>(model->offset_uncertainty_ns));
    }
    source = "device_clock";
  }
  if (model != nullptr) {
    parts.push_back(static_cast<double>(rows - 1) * model->row_time_uncertainty_ns);
    parts.push_back(static_cast<double>(model->extra_uncertainty_ns));
  }
  // row 0 rounded once (an integer stays exact: host times are below 2^53 ns)
  const int64_t r0 = py::round_int(row0);
  double ss = 0.0;
  for (double p : parts) ss += p * p;
  FrameTiming t;
  t.exposure_start_ns = r0 - exposure_ns;
  t.exposure_end_ns = r0 + py::round_int(span);
  t.exposure_ns = exposure_ns;
  t.row_time_ns = py::round_int(rt);
  t.timestamp_uncertainty_ns = py::round_int(std::sqrt(ss));
  t.exposure_uncertainty_ns = exposure_uncertainty_ns;
  t.clock_domain = clock_domain;
  t.utc_offset_ns = utc_offset_ns;
  t.time_source = source;
  t.rows = model != nullptr ? model->rows : 0;
  t.gain = gain;
  return t;
}

}  // namespace depz::timing
