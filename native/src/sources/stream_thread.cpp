// SPDX-License-Identifier: Apache-2.0
#include "sources/stream_thread.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <exception>
#include <mutex>
#include <nlohmann/json.hpp>
#include <optional>
#include <thread>
#include <utility>

#include "common/abi.hpp"
#include "common/pin_library.hpp"
#include "common/thread_name.hpp"

namespace depz::sources {

namespace {

using platform::CaptureStream;
using platform::StreamFrame;
using std::chrono::milliseconds;

struct Shared {
  std::mutex mu;
  std::condition_variable changed;
  bool opened = false, stop = false, ended = false;
  std::exception_ptr error;  // of the opening, or what broke the stream off
  std::deque<StreamFrame> frames;
  int32_t width = 0, height = 0;
  std::string fourcc;
  const char *clock_domain = "";
};

void run(Shared &s, const std::function<std::unique_ptr<CaptureStream>()> &open) {
  try {
    const std::unique_ptr<CaptureStream> stream = open();
    {
      std::lock_guard<std::mutex> lock(s.mu);
      s.width = stream->width();
      s.height = stream->height();
      s.fourcc = stream->fourcc();
      s.clock_domain = stream->clock_domain();
      s.opened = true;
      s.changed.notify_all();
    }
    try {
      for (;;) {
        {
          std::lock_guard<std::mutex> lock(s.mu);
          if (s.stop) break;
        }
        std::optional<StreamFrame> frame = stream->next(50);
        if (!frame) continue;
        frame->payload = stream->trim_payload(std::move(frame->payload));
        std::lock_guard<std::mutex> lock(s.mu);
        s.frames.push_back(std::move(*frame));
        s.changed.notify_all();
      }
    } catch (...) {
      std::lock_guard<std::mutex> lock(s.mu);
      s.error = std::current_exception();
      s.changed.notify_all();
    }
    stream->close();
  } catch (...) {
    std::lock_guard<std::mutex> lock(s.mu);
    if (!s.error) s.error = std::current_exception();
  }
}

class ThreadStream final : public CaptureStream {
 public:
  ThreadStream(std::shared_ptr<Shared> s, std::thread worker) : s_(std::move(s)), worker_(std::move(worker)) {}
  ~ThreadStream() override { close(); }

  // The stream open, or its refusal; none: not back in time.
  bool opened(int64_t timeout_ms) {
    std::unique_lock<std::mutex> lock(s_->mu);
    s_->changed.wait_for(lock, milliseconds(std::max<int64_t>(timeout_ms, 0)), [&] { return s_->opened || s_->ended; });
    if (!s_->opened && s_->error) std::rethrow_exception(s_->error);
    return s_->opened;
  }
  void leave() {  // without waiting for it
    if (!worker_.joinable()) return;
    {
      std::lock_guard<std::mutex> lock(s_->mu);
      s_->stop = true;
    }
    detail::pin_library();
    worker_.detach();
  }

  std::optional<StreamFrame> next(int32_t timeout_ms) override {
    std::unique_lock<std::mutex> lock(s_->mu);
    s_->changed.wait_for(lock, milliseconds(std::max(timeout_ms, 0)), [&] { return !s_->frames.empty() || s_->error; });
    if (!s_->frames.empty()) {
      StreamFrame f = std::move(s_->frames.front());
      s_->frames.pop_front();
      return f;
    }
    if (s_->error) std::rethrow_exception(s_->error);
    return std::nullopt;
  }
  void close() override {
    if (!worker_.joinable()) return;
    bool ended;
    {
      std::unique_lock<std::mutex> lock(s_->mu);
      s_->stop = true;
      ended = s_->changed.wait_for(lock, milliseconds(kStreamCloseMs), [&] { return s_->ended; });
    }
    if (ended) worker_.join();
    else leave();
  }
  int32_t width() const noexcept override { return s_->width; }
  int32_t height() const noexcept override { return s_->height; }
  std::string fourcc() const override { return s_->fourcc; }
  const char *clock_domain() const noexcept override { return s_->clock_domain; }

 private:
  std::shared_ptr<Shared> s_;
  std::thread worker_;
};

}  // namespace

std::unique_ptr<CaptureStream> open_within(std::function<std::unique_ptr<CaptureStream>()> open, const std::string &os_id,
                                           int64_t timeout_ms) {
  const auto shared = std::make_shared<Shared>();
  std::thread worker([shared, open = std::move(open)] {
    const threads::Named thread_name(threads::kFirstFrames);
    run(*shared, open);
    std::lock_guard<std::mutex> lock(shared->mu);
    shared->ended = true;
    shared->changed.notify_all();
  });
  auto stream = std::make_unique<ThreadStream>(shared, std::move(worker));
  if (stream->opened(timeout_ms)) return stream;
  stream->leave();
  char seconds[32];
  std::snprintf(seconds, sizeof seconds, "%.1f", static_cast<double>(timeout_ms) / 1000);
  throw detail::DepzError(DEPZ_E_CAMERA_BUSY, std::string("the camera's stream did not open within ") + seconds + " s",
                          nlohmann::json{{"os_id", os_id}}.dump());
}

}  // namespace depz::sources
