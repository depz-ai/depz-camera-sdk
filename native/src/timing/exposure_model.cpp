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
  return *static_cast<const tables::ExposureData *>(m.exposure);
}

}  // namespace

const tables::FamilyData *family_table(std::string_view family) noexcept {
  for (const tables::FamilyData &f : tables::kFamilies)
    if (family == f.name) return &f;
  return nullptr;
}

double readout_stretch(const tables::FamilyData *t, std::optional<int64_t> nominal_period_ns) {
  if (t == nullptr || t->readout_period_ns == 0 || !nominal_period_ns ||
      *nominal_period_ns <= t->readout_period_ns + 100'000)
    return 1.0;
  return py::true_div(*nominal_period_ns, t->readout_period_ns);
}

std::optional<TimingModel> timing_model(std::string_view family, std::string_view fourcc, int32_t eye_h,
                                        bool stereo, std::optional<int64_t> nominal_period_ns) {
  const tables::FamilyData *t = family_table(family);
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
    if (k != 1.0)
      off += t->next_pts->offset_per_period * static_cast<double>(*nominal_period_ns - t->readout_period_ns);
    m.next_offset_ns = py::round_int(off);
    m.next_offset_uncertainty_ns = t->next_pts->offset_uncertainty_ns;
  }
  m.fourcc = fc;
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

const tables::AntiBandingData *anti_banding_of(const TimingModel *model, Platform platform, bool stereo,
                                               std::optional<int64_t> nominal_period_ns) {
  if (model == nullptr || model->exposure == nullptr || !nominal_period_ns || *nominal_period_ns == 0)
    return nullptr;
  const auto &ab = exposure_of(*model).anti_banding;
  if (!ab) return nullptr;
  for (int32_t i = 0; i < ab->n_modes; i++) {
    const tables::AntiBandingMode &m = ab->modes[i];
    if (platform == m.platform && model->fourcc == m.fourcc && model->rows == m.eye_h && stereo == m.stereo &&
        std::abs(static_cast<double>(*nominal_period_ns) - 1e9 / m.fps) < 100000.0)
      return &*ab;
  }
  return nullptr;
}

std::optional<Snap> anti_banding_exposure(const tables::AntiBandingData *ab, std::optional<double> control_value,
                                          std::optional<int64_t> filter_value) {
  if (ab == nullptr || !control_value || !filter_value) return std::nullopt;
  std::optional<int64_t> half;
  for (int32_t i = 0; i < ab->n_halves; i++)
    if (ab->halves[i].filter == *filter_value) half = ab->halves[i].half_period_ns;
  if (!half || *control_value != std::trunc(*control_value)) return std::nullopt;
  const auto v = static_cast<int64_t>(*control_value);
  for (int32_t i = 0; i < ab->n_levels; i++)
    if (ab->levels[i].from <= v && v <= ab->levels[i].to)
      return Snap{SnapKind::level, py::round_int(ab->levels[i].half_periods * static_cast<double>(*half)),
                  ab->level_uncertainty_ns};
  if (ab->n_levels > 0 && v < ab->levels[0].from) {
    for (int32_t i = 0; i < ab->n_below_levels; i++) {
      const tables::AntiBandingBelowLevel &lv = ab->below_levels[i];
      if (lv.filter == *filter_value && lv.from <= v && v <= lv.to)
        return Snap{SnapKind::level, lv.exposure_ns, ab->below_uncertainty_ns};
    }
    const int64_t first = py::round_int(ab->levels[0].half_periods * static_cast<double>(*half));
    return Snap{SnapKind::below, first / 2, first - first / 2};
  }
  if (ab->n_levels > 0 && v > ab->levels[ab->n_levels - 1].to) return Snap{SnapKind::above, 0, 0};
  return std::nullopt;
}

bool stretches_frame(const TimingModel *model, const std::optional<Snap> &snapped) {
  if (!snapped) return false;
  if (snapped->kind == SnapKind::above) return true;
  if (model == nullptr || model->exposure == nullptr) return false;
  const auto &rule = exposure_of(*model).period_rule;
  return rule && snapped->kind == SnapKind::level && snapped->e > rule->max_in_frame_ns;
}

int64_t mode_latency_frames(const TimingModel *model, Platform platform, bool stereo,
                            std::optional<int64_t> nominal_period_ns) {
  if (model == nullptr || model->exposure == nullptr) return model != nullptr ? model->latency_frames : 3;
  const tables::ExposureData &ex = exposure_of(*model);
  if (nominal_period_ns && *nominal_period_ns != 0) {
    for (int32_t i = 0; i < ex.n_latency_modes; i++) {
      const tables::LatencyMode &m = ex.latency_modes[i];
      if (platform == m.platform && model->fourcc == m.fourcc && model->rows == m.eye_h && stereo == m.stereo &&
          std::abs(static_cast<double>(*nominal_period_ns) - 1e9 / m.fps) < 100000.0)
        return m.latency_frames;
    }
  }
  return ex.latency_frames;
}

std::optional<int64_t> period_rule_uncertainty(const TimingModel *model, Platform platform, bool stereo,
                                               std::optional<int64_t> nominal_period_ns) {
  if (model == nullptr || model->exposure == nullptr) return std::nullopt;
  const tables::ExposureData &ex = exposure_of(*model);
  if (!ex.period_rule) return std::nullopt;
  if (nominal_period_ns && *nominal_period_ns != 0) {
    for (int32_t i = 0; i < ex.n_rule_modes; i++) {
      const tables::RuleMode &m = ex.rule_modes[i];
      if (platform == m.platform && model->fourcc == m.fourcc && model->rows == m.eye_h && stereo == m.stereo &&
          std::abs(static_cast<double>(*nominal_period_ns) - 1e9 / m.fps) < 100000.0)
        return m.overhead_uncertainty_ns;
    }
  }
  return ex.period_rule->overhead_uncertainty_ns;
}

std::optional<std::pair<int64_t, int64_t>> auto_longest_exposure(const TimingModel *model,
                                                                  std::optional<int64_t> filter_value) {
  if (model == nullptr || model->exposure == nullptr || !filter_value || *filter_value < 0 || *filter_value > 2)
    return std::nullopt;
  const tables::ExposureData &ex = exposure_of(*model);
  const int64_t got = ex.auto_longest_ns[*filter_value];
  if (got == 0) return std::nullopt;
  return std::make_pair(got, ex.auto_longest_uncertainty_ns);
}

std::optional<int64_t> auto_frame_period_ns(const TimingModel *model, std::optional<int64_t> filter_value,
                                           std::optional<int64_t> nominal_period_ns) {
  const auto longest = auto_longest_exposure(model, filter_value);
  if (!longest || !nominal_period_ns || *nominal_period_ns == 0) return std::nullopt;
  const auto &rule = exposure_of(*model).period_rule;
  if (!rule) return *nominal_period_ns;
  return std::max(*nominal_period_ns, longest->first + rule->overhead_ns);
}

int64_t gain_latency_frames(const TimingModel *model, bool in_anti_banding_mode, int64_t mode_latency) {
  if (in_anti_banding_mode && model != nullptr && model->exposure != nullptr) {
    const int64_t g = exposure_of(*model).gain_latency_frames;
    if (g != 0) return g;
  }
  return mode_latency;
}

std::pair<int64_t, int64_t> exposure_estimate(const TimingModel *model, std::optional<bool> auto_exposure,
                                              std::optional<double> control_value, std::optional<int64_t> period_ns,
                                              std::optional<int64_t> mode_period_ns,
                                              std::optional<Snap> snapped,
                                              std::optional<int64_t> rule_uncertainty_ns,
                                              std::optional<std::pair<int64_t, int64_t>> auto_longest) {
  static const tables::ExposureData kNone{std::nullopt, 0.0,          false,   3, std::nullopt,
                                          std::nullopt, std::nullopt, nullptr, 0};
  const tables::ExposureData &ex = (model != nullptr && model->exposure != nullptr) ? exposure_of(*model) : kNone;
  const std::optional<double> unit = ex.unit_ns;
  const double row = model != nullptr ? model->row_time_ns : 0.0;
  std::optional<double> limit;
  if (period_ns) limit = static_cast<double>(*period_ns);
  std::optional<tables::PeriodRuleData> rule = ex.period_rule;
  if (rule && mode_period_ns && *mode_period_ns != 0 &&
      static_cast<double>(*mode_period_ns) > static_cast<double>(rule->nominal_period_ns) + 2 * row) {
    rule.reset();  // the mode sets the period
    limit = static_cast<double>(*mode_period_ns);
  }
  const bool has_period = period_ns && *period_ns != 0;
  std::optional<double> e, u;
  // the manual snap as plain values (GCC's -Wmaybe-uninitialized trips on a copied optional)
  const bool has_snap = auto_exposure == false && snapped.has_value();
  const SnapKind snap_kind = has_snap ? snapped->kind : SnapKind::level;
  const int64_t snap_e = has_snap ? snapped->e : 0;
  const int64_t snap_u = has_snap ? snapped->u : 0;
  const bool above = has_snap && snap_kind == SnapKind::above;
  const bool by_period = auto_exposure == true || above;
  const bool readable = control_value && unit && *unit != 0 &&
                        ((auto_exposure == false && !above) || (auto_exposure == true && ex.readback_under_auto));
  if (readable) {
    e = *control_value * *unit;
    u = *e * ex.unit_rel_uncertainty + row / 2;
    if (has_snap && snap_kind == SnapKind::level) {
      e = static_cast<double>(snap_e);
      if (snap_u > 0) u = static_cast<double>(snap_u);
    } else if (has_snap && snap_kind == SnapKind::below) {
      e = static_cast<double>(snap_e);
      u = static_cast<double>(snap_u);
    }
  } else if (rule && by_period && has_period) {
    if (static_cast<double>(*period_ns) > static_cast<double>(rule->nominal_period_ns) + 2 * row) {
      e = static_cast<double>(*period_ns - rule->overhead_ns);
      u = static_cast<double>(rule_uncertainty_ns ? *rule_uncertainty_ns : rule->overhead_uncertainty_ns);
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
                         std::optional<int64_t> utc_offset_ns, Platform platform) {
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
  return t;
}

}  // namespace depz::timing
