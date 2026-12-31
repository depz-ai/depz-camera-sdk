// SPDX-License-Identifier: Apache-2.0
//
// Times every frame of one capture (contracts/camera-timing/FORMAT.md section
// 5). Python: depz_camera_sdk.timing.frame_timer.FrameTimer, a straight port.
// One per stream (reset when the stream restarts). The family's model is
// timing/exposure_model.hpp; a family without one is timed by its frames'
// arrival (section 6) and its exposure is unknown (half the period).
//
// Thread-safe as the reference's: frame() from the capture thread,
// note_control() from any thread that wrote or read a control,
// note_frame_record() from the thread that reads the camera's records.
//
// Internal: never installed.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "timing/clock_sync.hpp"
#include "timing/exposure_model.hpp"
#include "timing/timing_data.hpp"
#include "timing/timing_tables.hpp"
#include "timing/types.hpp"
#include "timing/uvc_meta.hpp"

namespace depz::timing {

// A ClockSync with the contract's parameters.
ClockSync new_clock_sync(int64_t clock_hz);

class FrameTimer {
 public:
  FrameTimer(std::string_view family, std::string_view fourcc, int32_t eye_h, bool stereo,
             std::optional<int64_t> nominal_period_ns = std::nullopt, Platform platform = this_platform(),
             std::string clock_domain = host_clock(this_platform()).clock_domain);

  void reset();  // a new stream: forget the clock, the periods and the controls seen

  const std::optional<TimingModel> &model() const noexcept { return model_; }
  // The family's frame_record when this capture can use the camera's own records.
  const std::optional<FrameRecordConfig> &record_config() const noexcept { return record_config_; }

  // The source saw control `name` ("auto_exposure", "exposure", "power_line_frequency" or "gain") at
  // `value` while frame `frame` was being read out; in force from frame + latency_frames.
  // `written`: a write the camera took (never a refused one); else a read-back. The mains
  // filter changes no exposure by itself: the one in force at an exposure's write counts.
  // `at_ns`: when the write started (host clock): with the anti-banding latch and the camera
  // clock's time of the last frame, the frame the write counts from is the camera's.
  // `at_start`: read back right after the stream's start, nothing written since. A camera with
  // anti-banding writes the manual exposure it holds to its sensors there, so with both eyes that
  // value has the filter seen (tell auto_exposure and the filter first; FORMAT.md section 5 step 3).
  void note_control(std::string_view name, std::optional<double> value, int64_t frame, bool written = false,
                    std::optional<int64_t> at_ns = std::nullopt, bool at_start = false);
  // note_control of a write that starts now, before the camera has answered. Returns what takes it
  // back when the camera refuses it (while this timer lives).
  std::function<void()> note_write(std::string_view name, double value, int64_t frame, std::optional<int64_t> at_ns);
  // Frames from the frame read out to the one a new exposure is in force for (the mode's).
  int64_t latency_frames() const noexcept { return latency_frames_; }
  // (exposure_ns, the gain control's value) of the last frame when both are certain, else none.
  std::optional<std::pair<int64_t, double>> last_setting();
  // The family's anti-banding when this capture is one of its modes, else null.
  const tables::AntiBandingData *anti_banding() const noexcept { return anti_banding_; }
  std::optional<bool> auto_exposure();

  // The camera recorded that frame `sequence` was exposed exposure_ns (the last 256 kept).
  void note_frame_record(int64_t sequence, int64_t exposure_ns, int64_t exposure_uncertainty_ns,
                         std::optional<CameraFrameRecord> record = std::nullopt);
  void clear_frame_records();

  // The timing of the frame numbered `sequence`, handed over at arrival_ns.
  // readout_end: by the camera clock read by command, used where device gives no event.
  // own: the frame's light by its own frame block, in place of what the records and the controls say; last_setting
  // stays the controls' (the SDK's automatic exposure compares it with what it wrote).
  FrameTiming frame(int64_t sequence, int64_t arrival_ns, const UvcFrameTime *device = nullptr,
                    std::optional<int64_t> utc_offset_ns = std::nullopt, const ReadoutEnd *readout_end = nullptr,
                    const OwnExposure *own = nullptr);
  // The camera made `n` pictures more than the frames' sequence says: lost.
  void note_missing(int64_t n);

  std::optional<int64_t> period_ns();        // measured by the camera clock, else nominal
  std::optional<int64_t> clock_period_ns();  // measured by the camera clock
  int64_t frames_lost();
  std::optional<CameraFrameRecord> last_frame_record();  // the record the last frame's exposure came from

  const std::optional<ClockSync> &sync() const noexcept { return sync_; }

 private:
  struct Record {
    int64_t e, u;
    std::optional<CameraFrameRecord> rec;
  };
  void reset_locked();
  struct Control {
    double effective;
    std::optional<double> value;    // none: not known (a value the control cannot mean)
    std::optional<int64_t> filter;  // the filter in force at its write (none: not written here, or unknown)
    std::optional<double> other;    // the other frame it may be in force from (a write near the latch)
    bool operator==(const Control &) const = default;
  };
  struct Entry {
    std::optional<double> value;
    std::optional<int64_t> filter;
  };
  void note_control_locked(std::string_view name, std::optional<double> value, int64_t frame, bool written,
                           std::optional<int64_t> at_ns, bool at_start = false);
  struct Write {  // one of the exposure or the gain in manual exposure
    std::string name;
    int64_t frame;                 // the frame being read out
    int64_t counts;                // the frame it counts from
    std::optional<int64_t> other;  // or this one (the latch point)
    bool in_long;                  // a frame lengthened by its exposure ran
    bool operator==(const Write &) const = default;
  };
  bool pair_locked(const Write &second);  // exposure.write_pair; false: they are no such pair
  // the row of writes the camera is busy with (exposure.write_queue)
  struct Row {
    struct Entries {
      size_t count = 0;  // the last ones of the control's history are the row's
      size_t kept = 0;   // of them, the oldest keep the first frame they may be in force in
      bool operator==(const Entries &) const = default;
    };
    int64_t first, last;  // the camera takes the last write from one of these frames
    std::map<std::string, Entries> entries;
    bool any_long;  // a frame lengthened by its exposure is in it
    bool operator==(const Row &) const = default;
  };
  void row_locked(const Write &write);
  ExposureLatency latency_in(const Entry &exposure) const;  // of a write while frames of `exposure` run
  // the gain control's value frame `sequence` was taken with, when certain
  std::optional<double> gain_for(int64_t sequence, std::optional<bool> automatic) const;
  std::optional<std::pair<int64_t, std::optional<int64_t>>> latch_frame(int64_t at_ns) const;
  // the entries `frame` may have, oldest first, where a write may or may not be in force yet (near the latch
  // point, in the stream's first frames); empty: no doubt
  std::vector<Entry> doubt_at(const std::string &name, int64_t frame) const;
  std::pair<int64_t, int64_t> estimate(const std::optional<Entry> &entry, std::optional<bool> automatic,
                                       std::optional<int64_t> period) const;
  std::optional<double> control_at(const std::string &name, int64_t frame) const;
  const Control *entry_at(const std::string &name, int64_t frame) const;
  struct ReadoutEndTicks {
    int64_t ticks;
    int64_t off;  // the frame's last packet from it
  };
  // next_pts (FORMAT.md section 5)
  std::optional<ReadoutEndTicks> readout_end_ticks(int64_t sequence, const UvcFrameTime &device);
  // whose a buffer's one PTS is: 1 the frame's own, 2 the frame before's, none: not proven
  std::optional<int64_t> pts_age(const UvcFrameTime &device, std::optional<int64_t> eof) const;
  std::optional<Record> record_for(int64_t sequence, std::optional<bool> auto_exposure) const;

  std::optional<TimingModel> model_;
  Platform platform_;
  std::string clock_domain_;
  std::optional<int64_t> nominal_period_;
  int64_t delay_, delay_unc_;
  std::optional<ClockSync> sync_;
  std::optional<FrameRecordConfig> record_config_;
  std::optional<int64_t> longest_ticks_;  // the longest frame the camera makes (longest_period_ns)
  std::mutex mu_;

  const tables::AntiBandingData *anti_banding_ = nullptr;
  int64_t latency_frames_ = 3, first_eye_ = 3;  // ... in the first eye
  int64_t late_frames_ = 0;  // more, while no frame was timed by the camera clock
  bool stereo_ = false;
  std::optional<std::pair<int64_t, int64_t>> last_end_;  // (frame, its last row's readout: camera clock)
  // effective -inf for the first value seen
  std::map<std::string, std::vector<Control>> controls_;
  std::optional<int64_t> filter_;
  std::map<std::string, Row> rows_;  // by control where the two do not wait for each other, else ""
  std::optional<int64_t> prev_seq_;
  int64_t timed_ = 0;  // frames timed since the stream's start
  std::optional<RefEvent> prev_ref_;
  std::optional<int64_t> prev_ref_ticks_;
  std::optional<std::pair<int64_t, int64_t>> pts_end_;  // (frame i, the end of its readout)
  std::optional<int64_t> pts_step_;
  std::optional<int64_t> clock_period_;
  int64_t frames_lost_ = 0;
  std::map<int64_t, Record> records_;
  std::optional<bool> auto_latest_;
  std::optional<CameraFrameRecord> last_frame_record_;
  std::optional<Write> last_write_;
  std::optional<std::pair<int64_t, double>> last_setting_;
};

}  // namespace depz::timing
