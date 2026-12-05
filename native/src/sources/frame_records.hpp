// SPDX-License-Identifier: Apache-2.0
//
// A camera's own records of its frames beside a stream (a DEPZ Odin with the firmware
// feature frame-info, contracts/frame-info): the ring the system opened (FrameRecords:
// opened by the closed part, which holds the camera's extension unit and its lock) and
// the source's thread that reads it and hands every paired entry to the frame timer
// (FrameRecordPoller). Python: depz_camera_sdk.cameras.frame_info (LinuxFrameRecords,
// FrameRecordPoller) and CameraSource._open_frame_records / _make_record_poller.
//
// Internal: never installed.
#pragma once

#include <depz/depz.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>

#include "cameras/frame_info.hpp"
#include "timing/types.hpp"

namespace depz::sources {

// The ring of one camera, opened before its stream starts (Python: LinuxFrameRecords):
// a seeded reader that takes the camera's lock around each head read and each entry read,
// with the host clock of its head reads. Closed with the object.
struct FrameRecords {
  virtual ~FrameRecords() = default;
  virtual cameras::frame_info::FrameRingReader &reader() = 0;
};

// The thread (depz-frame-records) that reads the ring beside the stream and hands every
// paired entry to on_record(frame, counter, record). Under auto exposure (is_auto() not
// false) every config.poll_ns the head and the newest entry only; under manual exposure
// every manual_poll_ns; dense: every new entry once a second. on_reset(): the pairing
// slipped (the records handed so far are dropped). The source tells it each frame
// (note_frame). It gives up (logged once) after max_failures failed polls in a row.
// Entries read before the pairing is known are kept (up to 64) and handed over once it is.
class FrameRecordPoller {
 public:
  using OnRecord = std::function<void(int64_t frame, int64_t counter, const cameras::frame_info::FrameRecord &)>;
  using Log = std::function<void(depz_log_level, const std::string &)>;

  FrameRecordPoller(std::unique_ptr<FrameRecords> records, const timing::FrameRecordConfig &config, OnRecord on_record,
                    std::function<void()> on_reset, std::function<std::optional<bool>()> is_auto,
                    std::function<int64_t()> clock, Log log = {}, bool dense = false, int max_failures = 20);
  ~FrameRecordPoller();  // stops the thread
  FrameRecordPoller(const FrameRecordPoller &) = delete;
  FrameRecordPoller &operator=(const FrameRecordPoller &) = delete;

  // the source's side
  void note_frame(int64_t frame, int64_t t_ns);
  void start();
  void stop();  // the thread finishes the read it is in
  bool running() const;
  bool gave_up() const { return gave_up_.load(); }

  int64_t interval_ns() const;
  // One poll (the thread's loop; tests call it): the records handed over.
  int64_t poll_once();
  // The pairing's offset (frame = counter - offset), none before it is known (Python: pairing.offset).
  std::optional<int64_t> offset();

  int64_t polls = 0, failures = 0, handed = 0;  // the thread's

 private:
  void run();

  std::unique_ptr<FrameRecords> records_;
  timing::FrameRecordConfig config_;
  cameras::frame_info::CounterPairing pairing_;
  OnRecord on_record_;
  std::function<void()> on_reset_;
  std::function<std::optional<bool>()> is_auto_;
  std::function<int64_t()> clock_;
  Log log_;
  bool dense_;
  int max_failures_;

  std::mutex mu_;  // the pairing and the entries waiting for it
  std::deque<std::pair<int64_t, cameras::frame_info::FrameRecord>> waiting_;
  std::mutex stop_mu_;
  std::condition_variable stop_cv_;
  bool stop_ = false;
  std::atomic<bool> running_{false}, gave_up_{false};
  std::thread thread_;
};

}  // namespace depz::sources
