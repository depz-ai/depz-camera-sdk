// SPDX-License-Identifier: Apache-2.0
//
// The records of frame timing (contracts/camera-timing/FORMAT.md), as the
// reference has them: FrameTiming (depz_camera_sdk.sources.types), the model
// of one capture (timing.exposure_model.TimingModel: its numbers and the
// family's exposure rules) and a camera's own
// record of a frame (CameraFrameRecord).
//
// Internal: never installed. The C form is depz_frame_timing_t.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace depz::timing {

namespace tables {
struct ExposureData;  // timing_tables.hpp
}

// A frame's reference event (FORMAT.md section 4).
enum class RefEvent { pts, first_data, eof, next_pts, arrival };

const char *ref_event_name(RefEvent e) noexcept;

// When a frame's rows were exposed, on the host clock (ns). Python: FrameTiming.
struct FrameTiming {
  int64_t exposure_start_ns = 0;
  int64_t exposure_end_ns = 0;
  int64_t exposure_ns = 0;
  int64_t row_time_ns = 0;
  int64_t timestamp_uncertainty_ns = 0;
  int64_t exposure_uncertainty_ns = 0;
  std::string clock_domain;
  std::optional<int64_t> utc_offset_ns;
  std::string time_source;  // "device_clock" or "arrival"
  int32_t rows = 0;
  std::optional<double> gain;  // the gain control's value, when certain
};

// The end of a frame's readout by the camera clock read by command (FORMAT.md section 6.1).
struct ReadoutEnd {
  int64_t host_ns = 0;
  int64_t uncertainty_ns = 0;
  int64_t period_ns = 0;  // the frame period the camera's PTS measured
};

// A family's exposure.frame_record (a camera's own records of frames: contracts/frame-info).
struct FrameRecordConfig {
  int64_t max_staleness_frames = 0;
  int64_t window_frames = 0;
  int64_t poll_ns = 0;
  int64_t manual_poll_ns = 0;
  int64_t interrupt_before_frame_ns = 0;
  int64_t interrupt_after_frame_ns = 0;
  int64_t record_lag_frames = 0;
  int64_t pair_agree = 3;
};

// The model of one capture: a family, a FourCC, a frame height (Python: TimingModel).
// Made by timing_model (exposure_model.hpp); `exposure` is the family's exposure data
// (tables::ExposureData of timing_tables.hpp), which only exposure_model.cpp reads.
struct TimingModel {
  std::string family;
  int64_t clock_hz = 0;
  RefEvent ref = RefEvent::pts;
  int64_t offset_ns = 0;  // offset_ns + offset_rows * row time of the readout
  int64_t offset_uncertainty_ns = 0;
  int32_t rows = 0;  // rows of the captured frame
  double row_time_ns = 0.0;
  double row_time_uncertainty_ns = 0.0;
  int64_t extra_uncertainty_ns = 0;  // eye offset (stereo) and a family's own
  std::optional<int64_t> next_offset_ns;
  int64_t next_offset_uncertainty_ns = 0;
  std::string fourcc;
  double readout_stretch = 1.0;  // how much slower this mode's readout is
  double sensor_row_ns = 0.0;    // per row of the sensor in this mode
  int64_t latency_frames = 3;  // exposure.latency_frames
  // the family's frame_record when it has a line time for this FourCC and height
  std::optional<FrameRecordConfig> frame_record;
  const tables::ExposureData *exposure = nullptr;  // the family's
};

// What a camera recorded itself about one frame (Python: CameraFrameRecord).
struct CameraFrameRecord {
  int64_t frame = 0;
  int64_t counter = 0;
  int64_t exposure_lines = 0;
  int64_t frame_length_lines = 0;
};

// The light of one frame as the camera itself wrote it into the frame (cameras/frame_block.hpp).
struct OwnExposure {
  int64_t exposure_ns = 0, uncertainty_ns = 0;
  std::optional<double> gain;  // the gain control's value
  std::optional<CameraFrameRecord> record;
};

// `t` with the exposure and the gain of `own`: when its rows were read out stays.
void take_exposure(FrameTiming &t, const OwnExposure &own) noexcept;

}  // namespace depz::timing
