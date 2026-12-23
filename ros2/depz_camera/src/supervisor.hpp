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

// The capture thread and the states of the stream: connect, stream, and when the camera goes drop
// the pipeline, look for the camera again and build a new pipeline (the README's Reliability
// section has the parameters and the states). It knows nothing of topics: how a connection is made
// and what a frame becomes are the node's, given as functions.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>

#include <depz/depz.hpp>
#include <rclcpp/logger.hpp>

#include "node_config.hpp"
#include "stream_report.hpp"

namespace depz_ros2
{

// What publish throws when the stream cannot go on (a source with no calibration): the node fails.
// Any other exception of publish loses that frame only: it is counted and said in /diagnostics, and
// the next frame goes.
struct StreamError : std::runtime_error
{
  using std::runtime_error::runtime_error;
};

// One connection to the camera: the source and the pipeline on it. A lost camera drops it; a new
// one is built.
struct Connection
{
  depz::Source source;  // before the pipeline: the pipeline goes first
  depz::Pipeline pipeline;
  std::string serial;                     // of the source's camera, if it has one
  // only follow_streams changes them, once the connection is shared
  bool raw_on = false, cloud_on = false;
};

class Supervisor
{
public:
  struct Hooks
  {
    // The next connection, to the camera `serial` ("": the only one attached). Throws what ends the
    // try (a DepzError), or gives none when the node is going away.
    std::function<std::shared_ptr<Connection>(const std::string & serial)> connect;
    // a frame is in; throws StreamError for what the node cannot go on with, anything else for this
    // frame alone
    std::function<void(const depz::Frame &)> publish;
    // What a program that runs the node alone does when the node is done: 1 for a failure no camera
    // coming back mends (with exit_on_failure), 0 for the end of a recording. Empty in a container:
    // its other nodes go on.
    std::function<void(int)> on_exit;
  };

  Supervisor(const rclcpp::Logger & log, const NodeConfig & config, Hooks hooks);
  ~Supervisor();

  void start();  // the capture thread
  void stop();   // tells it to leave; join() waits for it
  void join();
  bool running() const {return running_;}
  State state() const {return state_;}

  // the current one, shared with the timers; none while the camera is away
  std::shared_ptr<Connection> connection() const;
  // the numbers of /diagnostics; the rates are since the last report
  StreamReport report();

private:
  using Clock = std::chrono::steady_clock;

  void run();
  void stream(Connection & connection);
  std::shared_ptr<Connection> connect();
  bool retry(const depz::DepzError & why);
  void drop();
  void lost(const std::string & why);
  void frame_in(bool depth);
  void publish(const depz::Frame & frame);
  void fail(const std::string & why);
  void end();
  void pause(double seconds);
  double silence() const;

  rclcpp::Logger log_;
  const bool from_ros_, replay_;
  const Reliability reliability_;
  const Hooks hooks_;

  // Shared by the capture thread, the timers and the executor's threads.
  // serial_, conn_, retired_, lost_at_, last_error_ and the writes of state_
  mutable std::mutex m_;
  std::string serial_;    // the camera sought: the one attached, when none was named
  std::shared_ptr<Connection> conn_;
  Totals retired_;
  Clock::time_point lost_at_;
  std::string last_error_;
  std::atomic<State> state_{State::STARTING};
  std::atomic<int64_t> frames_{0}, depths_{0}, reconnects_{0}, last_frame_ns_{0};
  std::atomic<int64_t> publish_errors_{0};
  std::string last_publish_error_;  // under m_
  // The capture thread's alone.
  int attempts_ = 0;
  double wait_ = 1.0;
  bool streamed_ = false;
  // The report's alone: the counters at the last report.
  int64_t seen_frames_ = 0, seen_depths_ = 0;
  Clock::time_point seen_at_;

  std::mutex wake_m_;
  std::condition_variable wake_;
  std::atomic<bool> running_{true};
  std::thread thread_;  // last: stopped before the parts it uses
};

}  // namespace depz_ros2
