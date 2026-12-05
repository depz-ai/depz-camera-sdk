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

// nominal_period_ns: the mode's; a family whose readout scales with the frame period
// (readout_period_ns) reads out slower in a slower mode (row time, offsets scale).
std::optional<TimingModel> timing_model(std::string_view family, std::string_view fourcc, int32_t eye_h,
                                        bool stereo, std::optional<int64_t> nominal_period_ns = std::nullopt);

// How much slower the family's sensor reads out in a mode of this nominal period: nominal /
// readout_period_ns when the readout scales and the period is longer by more than 0.1 ms, else 1.
double readout_stretch(const tables::FamilyData *t, std::optional<int64_t> nominal_period_ns);

// (line_time_ns, uncertainty_ns) of a frame record's lines in this capture, or none.
std::optional<std::pair<double, double>> record_line_time(const TimingModel &model);

// (exposure_ns, uncertainty_ns) of a frame whose record says exposure_lines; none
// without a line time.
std::optional<std::pair<int64_t, int64_t>> record_exposure(const TimingModel &model, int64_t exposure_lines);

// The family's anti-banding when the capture is one of its modes (FORMAT.md section 4 step 1), or null.
const tables::AntiBandingData *anti_banding_of(const TimingModel *model, Platform platform, bool stereo,
                                               std::optional<int64_t> nominal_period_ns);

// What the filter in force at the write makes of a manual control_value (FORMAT.md section 4 step 1).
enum class SnapKind { level, below, above };
struct Snap {
  SnapKind kind;
  int64_t e;  // level: the exposure; below: half the first level's
  int64_t u;  // level: its uncertainty (0: the linear model's); below: the rest of the first level's
};
std::optional<Snap> anti_banding_exposure(const tables::AntiBandingData *ab, std::optional<double> control_value,
                                          std::optional<int64_t> filter_value);

// Whether a manual exposure stretches the frame: above the last level, or a level longer
// than the period rule's max_in_frame_ns.
bool stretches_frame(const TimingModel *model, const std::optional<Snap> &snapped);

// Frames from the one read out to the one a new exposure is in force for, in this capture:
// the family's latency_modes entry of the mode, else its latency_frames.
int64_t mode_latency_frames(const TimingModel *model, Platform platform, bool stereo,
                            std::optional<int64_t> nominal_period_ns);

// The period rule's overhead uncertainty in this capture: its measured_modes entry of the
// mode, else the rule's own; none without a period rule.
std::optional<int64_t> period_rule_uncertainty(const TimingModel *model, Platform platform, bool stereo,
                                               std::optional<int64_t> nominal_period_ns);

// (exposure_ns, uncertainty_ns): the auto exposure's longest with the mains filter in force
// (exposure.auto_longest_ns), or none.
std::optional<std::pair<int64_t, int64_t>> auto_longest_exposure(const TimingModel *model,
                                                                  std::optional<int64_t> filter_value);

// The frame period of a capture whose auto exposure is at its longest (a dim scene): the longest
// plus the period rule's overhead when longer than the nominal period, else the nominal; none
// when not known.
std::optional<int64_t> auto_frame_period_ns(const TimingModel *model, std::optional<int64_t> filter_value,
                                           std::optional<int64_t> nominal_period_ns);

// Frames from the one read out to the one a gain write is in force for: the family's
// gain.latency_frames in its anti-banding modes, else the mode's exposure latency.
int64_t gain_latency_frames(const TimingModel *model, bool in_anti_banding_mode, int64_t mode_latency);

// snapped: the anti-banding's view of a manual value - a level replaces value x unit_ns (the
// uncertainty stays), below the first level: its e +- u, above the last: the period rule.
std::pair<int64_t, int64_t> exposure_estimate(const TimingModel *model, std::optional<bool> auto_exposure,
                                              std::optional<double> control_value, std::optional<int64_t> period_ns,
                                              std::optional<int64_t> mode_period_ns,
                                              std::optional<Snap> snapped = std::nullopt,
                                              std::optional<int64_t> rule_uncertainty_ns = std::nullopt,
                                              std::optional<std::pair<int64_t, int64_t>> auto_longest = std::nullopt);

// Throws std::invalid_argument for a camera-clock reference without a model (or
// next_pts of a family without one).
FrameTiming frame_timing(const TimingModel *model, RefEvent ref, int64_t ref_host_ns, int64_t ref_uncertainty_ns,
                         int64_t exposure_ns, int64_t exposure_uncertainty_ns, const std::string &clock_domain,
                         std::optional<int64_t> utc_offset_ns, Platform platform);

}  // namespace depz::timing
