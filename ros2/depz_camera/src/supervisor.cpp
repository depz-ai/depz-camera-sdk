// Copyright 2026 DEPZ
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include "supervisor.hpp"

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include <rclcpp/rclcpp.hpp>

namespace depz_ros2
{
namespace
{

// A camera that went, was another program's, or sent nothing can come back; what needs a person
// (rights, firmware, calibration, a model that does not build) does not, and waiting for it would
// hide it. Rights are the exception for a camera that has streamed: a device node that has just
// appeared may be refused for the moment udev takes to set them.
bool comes_back(depz::ErrorCode code, bool streamed)
{
  using depz::ErrorCode;
  switch (code) {
    case ErrorCode::CAMERA_PERMISSION_DENIED:
      return streamed;
    case ErrorCode::CAPTURE_STOPPED:
    case ErrorCode::CAMERA_NOT_FOUND:
    case ErrorCode::CAMERA_BUSY:
    case ErrorCode::NO_FRAMES:
    case ErrorCode::USB_BANDWIDTH:
    case ErrorCode::IO_ERROR:
    case ErrorCode::TIMEOUT:
    case ErrorCode::ENGINE_STALLED:
      return true;
    default:
      return false;
  }
}

// A recording may be silent for longer than a camera: it waits for SLAM's first answer, 30 s at
// most (depz/slam.h, frames_at_start).
constexpr double kRecordingSilenceS = 40.0;

int64_t steady_ns() {return std::chrono::steady_clock::now().time_since_epoch().count();}

bool paused(const depz::Source & recording)
{
  const depz_replay_info_t file = recording.replay_info();
  return file.is_paused && !file.at_eof;
}

}  // namespace

Supervisor::Supervisor(const rclcpp::Logger & log, const NodeConfig & config, Hooks hooks)
: log_(log),
  from_ros_(config.from_ros),
  replay_(config.replay()),
  reliability_(config.reliability),
  hooks_(std::move(hooks)),
  serial_(config.serial) {}

Supervisor::~Supervisor()
{
  stop();
  join();
}

void Supervisor::start()
{
  wait_ = reliability_.reconnect_period_s;
  last_frame_ns_ = steady_ns();
  seen_at_ = Clock::now();
  thread_ = std::thread([this] {run();});
}

void Supervisor::stop()
{
  {
    std::lock_guard<std::mutex> lock(wake_m_);
    running_ = false;
  }
  wake_.notify_all();
}

void Supervisor::join()
{
  if (thread_.joinable()) {thread_.join();}
}

std::shared_ptr<Connection> Supervisor::connection() const
{
  std::lock_guard<std::mutex> lock(m_);
  return conn_;
}

// The numbers of /diagnostics: the connection's metrics and the counts of frames, the state and the
// totals since the start.
StreamReport Supervisor::report()
{
  const std::shared_ptr<Connection> now = connection();
  StreamReport report;
  {
    std::lock_guard<std::mutex> lock(m_);
    report.totals = retired_;
    report.error = last_error_;
    report.hardware_id = serial_;
    report.publish_error = last_publish_error_;
  }
  if (now) {
    try {
      const depz::PipelineMetrics m = now->pipeline.metrics();
      report.camera_hz = m.camera_fps;
      report.totals.camera_drops += m.camera_drops;
      report.totals.output_drops += m.output_drops;
      report.totals.usb_frames_lost += now->source.stats().frames_lost;
      if (report.error.empty()) {
        if (const std::optional<depz::DepzError> e = now->pipeline.last_error()) {
          report.error = e->what();
        }
      }
      // the pipeline is ending: the counters of the last report stand
    } catch (const depz::DepzError &) {
    }
  }
  const Clock::time_point at = Clock::now();
  const double dt = std::max(1e-3, std::chrono::duration<double>(at - seen_at_).count());
  const int64_t frames = frames_, depths = depths_;
  report.published_hz = static_cast<double>(frames - seen_frames_) / dt;
  report.depth_hz = static_cast<double>(depths - seen_depths_) / dt;
  seen_frames_ = frames;
  seen_depths_ = depths;
  seen_at_ = at;

  report.state = state_;
  report.silent_s = silence();
  report.from_ros = from_ros_;
  report.reconnects = reconnects_;
  report.publish_errors = publish_errors_;
  return report;
}

// The capture thread: connect, stream, and when the camera goes drop the pipeline and connect
// again.
void Supervisor::run()
{
  while (running_ && rclcpp::ok()) {
    try {
      std::shared_ptr<Connection> now = connection();
      if (!now) {now = connect();}
      if (now) {stream(*now);}
    } catch (const depz::DepzError & e) {
      if (e.code() == depz::ErrorCode::END_OF_STREAM) {return end();}
      if (replay_ || !comes_back(e.code(), streamed_)) {return fail(e.what());}
      if (!retry(e)) {return;}
    } catch (const std::exception & e) {
      return fail(e.what());
    }
  }
}

// The connection the node makes: the camera by its serial again (the device node may have changed),
// or the first pair from ROS.
std::shared_ptr<Connection> Supervisor::connect()
{
  attempts_++;
  const std::shared_ptr<Connection> connection = hooks_.connect(serial_);
  if (!connection) {return nullptr;}
  last_frame_ns_ = steady_ns();  // the silence is counted from here: the warm-up is not a stall
  std::lock_guard<std::mutex> lock(m_);
  if (serial_.empty() && !replay_ && !from_ros_) {
    // a camera that comes back is this one
    serial_ = connection->serial;
  }
  conn_ = connection;
  return connection;
}

// Frames out as they come. Returns when the node stops; throws what ended the camera (a silent one:
// NO_FRAMES, or USB_BANDWIDTH).
void Supervisor::stream(Connection & now)
{
  const int32_t poll_ms =
    // a stall is seen at half its time
    static_cast<int32_t>(std::clamp(reliability_.stall_timeout_s * 500.0, 5.0, 200.0));
  while (running_ && rclcpp::ok()) {
    try {
      const depz::Frame f = now.pipeline.next(poll_ms);
      frame_in(f.has_image(DEPZ_IMAGE_DEPTH));
      publish(f);
    } catch (const depz::DepzError & e) {
      if (e.code() != depz::ErrorCode::TIMEOUT) {throw;}
      if (replay_ && paused(now.source)) {
        last_frame_ns_ = steady_ns();  // held by recording/pause: not silent
        continue;
      }
      const double silent = silence();
      const double stall = replay_ ? std::max(kRecordingSilenceS, reliability_.stall_timeout_s) :
        reliability_.stall_timeout_s;
      if (silent <= stall) {continue;}
      const std::string why = std::string(from_ros_ ? "no pair" : "no frame") + " for " + number(
        "%.1f", silent) + " s";
      if (!from_ros_) {
        // the SDK knows more where the USB bus is the reason: it names who shares it
        const auto known = now.pipeline.last_error();
        if (known && known->code() == depz::ErrorCode::USB_BANDWIDTH) {throw *known;}
        throw depz::DepzError(depz::ErrorCode::NO_FRAMES, why);
      }
      lost(why);  // a topic that is quiet: nothing to rebuild, the pipeline waits for it
    }
  }
}

// A frame out. What goes wrong with one frame (a message that cannot be built or sent) loses that
// frame: it is counted, said in /diagnostics and in the log (the first time, then every hundredth),
// and the stream goes on. StreamError ends it.
void Supervisor::publish(const depz::Frame & frame)
{
  try {
    hooks_.publish(frame);
  } catch (const StreamError &) {
    throw;
  } catch (const std::exception & e) {
    const int64_t n = ++publish_errors_;
    {
      std::lock_guard<std::mutex> lock(m_);
      last_publish_error_ = e.what();
    }
    if (n == 1 || n % 100 == 0) {
      RCLCPP_WARN(
        log_, "a frame was not published (%s so far): %s", std::to_string(n).c_str(), e.what());
    }
  }
}

// The first frame of a connection ends the loss; every frame is counted for /diagnostics.
void Supervisor::frame_in(bool depth)
{
  frames_++;
  if (depth) {depths_++;}
  last_frame_ns_ = steady_ns();
  if (state_ == State::STREAMING) {return;}
  std::unique_lock<std::mutex> lock(m_);
  const bool was_lost = state_ == State::LOST;
  const double away = std::chrono::duration<double>(Clock::now() - lost_at_).count();
  const int attempts = attempts_;
  state_ = State::STREAMING;
  lock.unlock();
  wait_ = reliability_.reconnect_period_s;
  attempts_ = 0;
  if (was_lost) {
    if (!from_ros_ && streamed_) {
      reconnects_++;                              // a camera found after the start is no reconnect
    }
    RCLCPP_INFO(
      log_, "%s %s after %.1f s%s", from_ros_ ? "input" : "camera", streamed_ ? "back" : "found",
      away,
      from_ros_ ? "" : (" (attempt " + std::to_string(attempts) + ")").c_str());
  }
  streamed_ = true;
}

// An episode of loss begins here, once: the state, the time and a line in words. Later calls only
// keep the reason.
void Supervisor::lost(const std::string & why)
{
  std::unique_lock<std::mutex> lock(m_);
  last_error_ = why;
  if (state_ == State::LOST) {return;}
  state_ = State::LOST;
  // the outage began with the last frame, not with the stall's end
  lost_at_ = Clock::time_point(Clock::duration(last_frame_ns_.load()));
  lock.unlock();
  if (from_ros_) {
    RCLCPP_WARN(log_, "input: %s; waiting for it", why.c_str());
  } else {
    RCLCPP_WARN(
      log_, "%s: %s; looking for the camera every %.1f s%s",
      streamed_ ? "camera lost" : "no camera yet", why.c_str(),
      reliability_.reconnect_period_s,
      reliability_.reconnect_timeout_s >
      0 ? (", for " + number("%.0f", reliability_.reconnect_timeout_s) + " s").c_str() : "");
  }
}

// The camera is gone or silent: the pipeline goes (the camera is closed), the node waits and the
// next connect looks for the camera again. False: it will not look any more (it has been too long).
bool Supervisor::retry(const depz::DepzError & why)
{
  drop();
  lost(why.what());
  const double timeout = reliability_.reconnect_timeout_s;
  const double left = timeout >
    0 ? timeout - std::chrono::duration<double>(Clock::now() - lost_at_).count() : 1e9;
  if (left <= 0) {
    fail("the camera did not come back in " + number("%.0f", timeout) + " s: " + why.what());
    return false;
  }
  pause(std::min(wait_, left));
  // A camera that is not there is looked for at the same pace; one that is there but does not open
  // or stream (this is not the first failure of the episode) is tried at twice the interval, up to
  // ten seconds.
  const double period = reliability_.reconnect_period_s;
  wait_ = why.code() == depz::ErrorCode::CAMERA_NOT_FOUND || attempts_ == 0 ? period : std::min(
    2 * wait_, std::max(10.0, period));
  return true;
}

// The connection ends: its counters join the totals, the pipeline stops (when the last reference
// goes).
void Supervisor::drop()
{
  // outlives the lock: the pipeline stops here, when the last reference goes
  std::shared_ptr<Connection> gone;
  std::lock_guard<std::mutex> lock(m_);
  gone = std::move(conn_);
  if (!gone) {return;}
  try {
    const depz::PipelineMetrics m = gone->pipeline.metrics();
    retired_.camera_drops += m.camera_drops;
    retired_.output_drops += m.output_drops;
    retired_.usb_frames_lost += gone->source.stats().frames_lost;
  } catch (const depz::DepzError &) {  // a pipeline that ended badly may not say
  }
}

void Supervisor::fail(const std::string & why)
{
  RCLCPP_FATAL(log_, "%s", why.c_str());
  drop();
  {
    std::lock_guard<std::mutex> lock(m_);
    last_error_ = why;
    state_ = State::FAILED;
  }
  if (reliability_.exit_on_failure && hooks_.on_exit) {hooks_.on_exit(1);}
}

void Supervisor::end()
{
  RCLCPP_INFO(log_, "the recording has ended");
  drop();
  state_ = State::ENDED;
  if (hooks_.on_exit) {hooks_.on_exit(0);}
}

void Supervisor::pause(double seconds)
{
  std::unique_lock<std::mutex> lock(wake_m_);
  wake_.wait_for(lock, std::chrono::duration<double>(seconds), [this] {return !running_;});
}

double Supervisor::silence() const {return static_cast<double>(steady_ns() - last_frame_ns_) / 1e9;}

}  // namespace depz_ros2
