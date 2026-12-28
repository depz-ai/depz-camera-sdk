// SPDX-License-Identifier: Apache-2.0
//
// The exposure model of a DEPZ camera family (open, owner 2026-12-03):
// from a frame's reference event to when each of its rows was exposed.
// contracts/camera-timing/FORMAT.md section 4; Python:
// depz_camera_sdk.timing.exposure_model, a straight port.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "timing/timing_data.hpp"
#include "timing/timing_tables.hpp"
#include "timing/types.hpp"

namespace depz::timing {

// The contract's entry of `family` ('like' resolved), or null.
const tables::FamilyData *family_table(std::string_view family) noexcept;
// The same for a mode: a fast mode (timing.json fast_modes) of that height and rate has a table of its own.
const tables::FamilyData *mode_table(std::string_view family, int32_t eye_h,
                                     std::optional<int64_t> nominal_period_ns) noexcept;

// nominal_period_ns: the mode's; a family whose readout scales with the frame period
// (readout_period_ns) reads out slower in a slower mode (row time, offsets scale).
// turned_eyes: the camera's firmware turns one sensor's picture (a Varius V on firmware 3 and later).
std::optional<TimingModel> timing_model(std::string_view family, std::string_view fourcc, int32_t eye_h,
                                        bool stereo, std::optional<int64_t> nominal_period_ns = std::nullopt,
                                        bool turned_eyes = false);

// How much slower the family's sensor reads out in a mode of this nominal period: nominal /
// readout_period_ns when the readout scales and the period is longer by more than 0.1 ms, else 1.
double readout_stretch(const tables::FamilyData *t, std::optional<int64_t> nominal_period_ns);

// (line_time_ns, uncertainty_ns) of a frame record's lines in this capture, or none.
std::optional<std::pair<double, double>> record_line_time(const TimingModel &model);

// (exposure_ns, uncertainty_ns) of a frame whose record says exposure_lines; none
// without a line time.
std::optional<std::pair<int64_t, int64_t>> record_exposure(const TimingModel &model, int64_t exposure_lines);

// The family's anti-banding (the firmware's arithmetic, the same in every mode) when the mode's
// rate is known (FORMAT.md section 4 step 1), or null.
const tables::AntiBandingData *anti_banding_of(const TimingModel *model, std::optional<int64_t> nominal_period_ns);

// (exposure_ns, uncertainty_ns) the camera makes of a manual control_value under the filter in
// force at its write (FORMAT.md section 4 step 1), or none when not known.
std::optional<std::pair<int64_t, int64_t>> anti_banding_exposure(const TimingModel *model,
                                                                  const tables::AntiBandingData *ab,
                                                                  std::optional<double> control_value,
                                                                  std::optional<int64_t> filter_value);

// The family's period rule in this capture: one with scales_with_readout has its times grown
// by the mode's readout stretch; none without a rule.
std::optional<tables::PeriodRuleData> period_rule_of(const TimingModel *model);

// The UVC value (exposure_time_absolute) behind a value of the platform's exposure control:
// DirectShow gives log2 seconds, made by the UVC spec's unit (not the family's).
std::optional<double> uvc_exposure_value(double value, Platform platform);

// Frames from the one read out to the one a write of the exposure or the gain is in force for
// (FORMAT.md section 5 step 3): by whether the camera's write fits the blanking of the running
// frame, the frame of the exposure `before` it (none: one that does not stretch the frame); else
// the family's latency_frames. `first`: in the first eye, less only on a family where a shorter
// blanking takes one of the two sensors' writes (the Minima): the eyes differ in the frames between.
struct ExposureLatency {
  int64_t frames, first;
};
ExposureLatency exposure_latency(const TimingModel *model, bool stereo, std::optional<int64_t> nominal_period_ns,
                                 std::optional<std::pair<int64_t, int64_t>> before = std::nullopt);

// (exposure_ns, uncertainty_ns): the auto exposure's longest with the mains filter in force
// (mains_rows.auto_longest_half_periods), or none.
std::optional<std::pair<int64_t, int64_t>> auto_longest_exposure(const TimingModel *model,
                                                                  std::optional<int64_t> filter_value);

// The frame period of a capture whose auto exposure is at its longest (a dim scene): the longest
// plus the period rule's overhead when longer than the nominal period, else the nominal; none
// when not known.
std::optional<int64_t> auto_frame_period_ns(const TimingModel *model, std::optional<int64_t> filter_value,
                                           std::optional<int64_t> nominal_period_ns);

// snapped: what the camera makes of a manual value (anti_banding_exposure) - the exposure whatever
// the period: the camera stretches the frame to it.
std::pair<int64_t, int64_t> exposure_estimate(const TimingModel *model, std::optional<bool> auto_exposure,
                                              std::optional<double> control_value, std::optional<int64_t> period_ns,
                                              std::optional<int64_t> mode_period_ns,
                                              std::optional<std::pair<int64_t, int64_t>> snapped = std::nullopt,
                                              std::optional<std::pair<int64_t, int64_t>> auto_longest = std::nullopt);

// Throws std::invalid_argument for a camera-clock reference without a model (or
// next_pts of a family without one).
FrameTiming frame_timing(const TimingModel *model, RefEvent ref, int64_t ref_host_ns, int64_t ref_uncertainty_ns,
                         int64_t exposure_ns, int64_t exposure_uncertainty_ns, const std::string &clock_domain,
                         std::optional<int64_t> utc_offset_ns, Platform platform,
                         std::optional<double> gain = std::nullopt);

}  // namespace depz::timing
