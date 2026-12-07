// SPDX-License-Identifier: Apache-2.0
//
// FrameRecordPoller (frame_records.hpp). Python: cameras/frame_info.py FrameRecordPoller.
#include "sources/frame_records.hpp"
#include "common/thread_name.hpp"

#include <chrono>
#include <exception>
#include <vector>

namespace depz::sources {

namespace fi = depz::cameras::frame_info;

namespace {
constexpr size_t kWaitingMax = 64;  // the reference's deque(maxlen=64)
}

FrameRecordPoller::FrameRecordPoller(std::unique_ptr<FrameRecords> records, const timing::FrameRecordConfig &config,
                                     OnRecord on_record, std::function<void()> on_reset,
                                     std::function<std::optional<bool>()> is_auto, std::function<int64_t()> clock,
                                     Log log, bool dense, int max_failures)
    : records_(std::move(records)),
      config_(config),
      pairing_(config.interrupt_before_frame_ns, config.interrupt_after_frame_ns, config.pair_agree,
               config.record_lag_frames),
      on_record_(std::move(on_record)),
      on_reset_(std::move(on_reset)),
      is_auto_(std::move(is_auto)),
      clock_(std::move(clock)),
      log_(std::move(log)),
      dense_(dense),
      max_failures_(max_failures) {}

FrameRecordPoller::~FrameRecordPoller() { stop(); }

void FrameRecordPoller::note_frame(int64_t frame, int64_t t_ns) {
  std::lock_guard<std::mutex> lock(mu_);
  pairing_.note_frame(frame, t_ns);
}

void FrameRecordPoller::start() {
  std::lock_guard<std::mutex> lock(stop_mu_);
  if (thread_.joinable() || stop_) return;
  running_ = true;
  thread_ = std::thread([this] { run(); });
}

void FrameRecordPoller::stop() {
  {
    std::lock_guard<std::mutex> lock(stop_mu_);
    stop_ = true;
  }
  stop_cv_.notify_all();
  if (thread_.joinable() && thread_.get_id() != std::this_thread::get_id()) thread_.join();
}

bool FrameRecordPoller::running() const { return running_.load(); }

int64_t FrameRecordPoller::interval_ns() const {
  if (dense_) return 1000000000;
  const std::optional<bool> automatic = is_auto_ ? is_auto_() : std::nullopt;
  return automatic == false ? config_.manual_poll_ns : config_.poll_ns;
}

std::optional<int64_t> FrameRecordPoller::offset() {
  std::lock_guard<std::mutex> lock(mu_);
  return pairing_.offset;
}

int64_t FrameRecordPoller::poll_once() {
  fi::FrameRingReader &reader = records_->reader();
  std::vector<std::pair<int64_t, fi::FrameRecord>> got;
  try {
    got = dense_ ? reader.poll_counted() : reader.poll_newest();
  } catch (const std::exception &e) {  // a read the system refused, the camera's lock not had
    failures++;
    if (log_)
      log_(DEPZ_LOG_DEBUG, "frame ring poll failed (" + std::to_string(failures) + " in a row): " + e.what());
    return 0;
  }
  failures = 0;
  polls++;
  const char *event = "";
  std::optional<int64_t> offset;
  std::vector<std::pair<int64_t, fi::FrameRecord>> out;  // (counter, record), paired
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (reader.newest && reader.head_read_ns)
      pairing_.note_sample(reader.head_read_ns->first, reader.head_read_ns->second, *reader.newest);
    event = pairing_.resolve(clock_());
    offset = pairing_.offset;
    for (auto &g : got) {
      waiting_.push_back(std::move(g));
      if (waiting_.size() > kWaitingMax) waiting_.pop_front();
    }
    if (offset) {
      out.assign(waiting_.begin(), waiting_.end());
      waiting_.clear();
    }
  }
  const std::string ev = event;
  if (ev == "slipped") {
    if (log_)
      log_(DEPZ_LOG_WARNING, "frame ring: the camera's frame counter slipped against the stream (now frame = counter - " +
                                 std::to_string(*offset) + "); records paired again");
    if (on_reset_) on_reset_();
  } else if (ev == "anchored") {
    if (log_) log_(DEPZ_LOG_INFO, "frame ring paired: frame = counter - " + std::to_string(*offset));
  }
  for (const auto &[counter, rec] : out) {
    const int64_t frame = counter - *offset;
    if (frame >= 0) {
      on_record_(frame, counter, rec);
      handed++;
    }
  }
  return static_cast<int64_t>(out.size());
}

void FrameRecordPoller::run() {
  const depz::threads::Named thread_name(depz::threads::kFrameRecords);
  try {
    for (;;) {
      {
        std::lock_guard<std::mutex> lock(stop_mu_);
        if (stop_) break;
      }
      poll_once();
      if (failures >= max_failures_) {
        gave_up_ = true;
        if (log_)
          log_(DEPZ_LOG_WARNING, "frame ring: " + std::to_string(failures) +
                                     " polls in a row failed - the exposure is taken from the controls from now on");
        break;
      }
      std::unique_lock<std::mutex> lock(stop_mu_);
      stop_cv_.wait_for(lock, std::chrono::nanoseconds(interval_ns()), [&] { return stop_; });
    }
  } catch (const std::exception &e) {  // a thread must not die loudly
    gave_up_ = true;
    if (log_)
      log_(DEPZ_LOG_ERROR, std::string("frame ring poller crashed - the exposure is taken from the controls: ") +
                               e.what());
  }
  running_ = false;
}

}  // namespace depz::sources
