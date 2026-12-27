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

// A stereo pair and its camera_info that come from ROS, as an SDK source (input:=ros).
#pragma once

#include <message_filters/subscriber.h>
#include <message_filters/sync_policies/approximate_time.h>
#include <message_filters/sync_policies/exact_time.h>
#include <message_filters/synchronizer.h>

#include <array>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <builtin_interfaces/msg/time.hpp>
#include <depz/depz.hpp>
#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/camera_info.hpp>
#include <sensor_msgs/msg/image.hpp>

namespace depz_ros2
{

// The SDK's calibration JSON (contracts/calibration/sdk_json.md) of a stereo pair's two
// camera_info. raw: K and D of each eye, and the eyes' pose from R and P as stereo calibration
// writes them
//   (R_rel = R2^T R1, T = R2^T (P2[0,3] / P2[0,0], 0, 0)): the SDK rectifies the pair itself.
// rectified: the images are already rectified: K = P[:3,:3], D = 0, R = I, T = (P2[0,3] / P2[0,0],
// 0, 0). Throws std::runtime_error, in words, for what the SDK cannot be given (an uncalibrated
// camera_info, a distortion model it has no lens for, a right eye on the wrong side).
std::string calibration_json(
  const sensor_msgs::msg::CameraInfo & left, const sensor_msgs::msg::CameraInfo & right,
  bool rectified);

// The time and frames of a pair as the sender gave them: what the node's outputs carry.
struct Stamped
{
  builtin_interfaces::msg::Time stamp;
  std::string left_frame, right_frame;
};

struct RosInputOptions
{
  bool rectified = false;     // the images are rectified already (K = P, D = 0, R = I)
  bool approx_sync = false;   // stamps within sync_slop_s, not equal
  double sync_slop_s = 0.01;
  // reliable subscriptions (only to reliable publishers) instead of sensor data's best effort
  bool reliable = false;
};

// Subscribes to in/left/image_raw, in/left/camera_info, in/right/image_raw and in/right/camera_info
// (relative to the node's namespace, remappable): the images by one stamp (exact, or approximate
// within sync_slop); each image with the camera_info that has its own stamp, as REP 104 says and
// image_transport::CameraSubscriber pairs them, so that a calibration that changes is the
// calibration of the image it came with. A pair is kept only if it can be used, and an error in
// words says otherwise (once in five seconds).
class RosInput
{
public:
  RosInput(rclcpp::Node & node, const RosInputOptions & options);

  // A pair is waiting and its calibration is complete: the source can be made. False after the
  // time.
  bool wait_ready(std::chrono::milliseconds timeout);
  // What has not arrived yet, for a log line.
  std::string waiting_for() const;
  // Ends a grab that waits (the node is going away).
  void shutdown();
  // The stamp and frames of the pair the pipeline's frame came from (its pts_us); now() if it is
  // not known.
  Stamped stamped(int64_t pts_us) const;

  // What the SDK's source asks (ros_source below).
  void open(depz_source_info_t & info);
  bool grab(int32_t timeout_ms, depz_image_t & image, int64_t & pts_us);
  // The calibration of the pair last given, or none when it is the one in `given` (what this source
  // gave before: each connection's pipeline has to be told once).
  depz::Calibration calibration(std::shared_ptr<const std::string> & given);

private:
  using Image = sensor_msgs::msg::Image;
  using CameraInfo = sensor_msgs::msg::CameraInfo;
  struct Pair
  {
    Image::ConstSharedPtr eye[2];
    std::shared_ptr<const std::string> json;  // the calibration of this pair
  };

  // Each of these with m_ held:
  void on_pair(const Image::ConstSharedPtr & left, const Image::ConstSharedPtr & right);
  void on_info(int eye, const CameraInfo & info);
  const CameraInfo * info_of(int eye, const Image & image) const;  // of its stamp, or none
  bool info_may_come(int eye, const Image & image) const;
  void pair_with_infos();  // the waiting pairs that have their camera_info go on, or are dropped
  void drop_unpaired(const Pair & pair);
  void check_images(const Image & left, const Image & right) const;
  // the checks against the camera_info, the calibration, the queue
  void accept(Pair pair, const CameraInfo * const info[2]);

  rclcpp::Node & node_;
  const bool rectified_;
  message_filters::Subscriber<Image> images_[2];
  rclcpp::Subscription<CameraInfo>::SharedPtr info_subs_[2];
  using Exact = message_filters::sync_policies::ExactTime<Image, Image>;
  using Approximate = message_filters::sync_policies::ApproximateTime<Image, Image>;
  std::unique_ptr<message_filters::Synchronizer<Exact>> exact_;
  std::unique_ptr<message_filters::Synchronizer<Approximate>> approximate_;

  mutable std::mutex m_;
  std::condition_variable cv_;
  bool stopped_ = false;
  // what arrived, for waiting_for; dropped_: for a pipeline that was slower, unpaired_: for want of
  // a camera_info with the stamp of the image
  int64_t seen_info_[2] = {0, 0}, matched_ = 0, dropped_ = 0, unpaired_ = 0;
  std::deque<CameraInfo> infos_[2];  // the latest of each eye, oldest first
  std::deque<Pair> waiting_;         // pairs whose camera_info are not all here yet, oldest first
  CameraInfo used_[2];  // the camera_info the calibration below was made from
  // the latest, the last grab's
  std::shared_ptr<const std::string> json_, current_;
  std::array<int32_t, 2> size_{0, 0};  // of one eye: the first pair's; the source's size
  std::deque<Pair> queue_;
  struct Mark
  {
    int64_t pts_us;
    Stamped when;
  };
  std::deque<Mark> marks_;  // the last pairs the pipeline took
  int64_t t0_ns_ = -1, last_pts_us_ = -1;
  std::vector<uint8_t> sbs_;
};

// The input as an SDK source: both eyes side by side in BGR8, the calibration when it changes.
std::unique_ptr<depz::FrameSource> ros_source(std::shared_ptr<RosInput> input);

}  // namespace depz_ros2
