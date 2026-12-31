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

#include "frame_publisher.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <geometry_msgs/msg/transform_stamped.hpp>

#include "supervisor.hpp"

namespace depz_ros2
{
namespace
{

// any of its topics
bool wanted(const image_transport::Publisher & pub) {return pub.getNumSubscribers() > 0;}

template<class Publisher>
bool wanted(const Publisher & pub)
{
  return pub && pub->get_subscription_count() > 0;
}

// When the pixels of a picture were exposed; none: a frame without row times, a picture it has not.
std::optional<TimeOffsets> time_offsets(
  const depz::Frame & frame, depz_picture picture, depz_eye eye)
{
  try {
    const depz::FrameTiming t = frame.timing();
    if (t.row_time_ns <= 0) {return std::nullopt;}  // the SDK has no model of this camera's readout
    return TimeOffsets{
      frame.point_time_offsets_ns(picture, eye),
      static_cast<double>(t.exposure_start_ns + t.exposure_ns / 2 - t.mid_exposure_ns)};
  } catch (const depz::DepzError & e) {
    if (e.code() != depz::ErrorCode::UNAVAILABLE) {throw;}
    return std::nullopt;
  }
}

}  // namespace

FramePublisher::FramePublisher(
  rclcpp::Node & node, const NodeConfig & config, bool depth,
  const RosInput * input)
: node_(node),
  config_(config),
  input_(input),
  cloud_period_(config.cloud_max_rate_hz > 0.0 ? 1.0 / config.cloud_max_rate_hz : 0.0)
{
  const rclcpp::QoS qos = rclcpp::QoS(5).reliable();
  // A parameters file may change the QoS of the plain publishers:
  // qos_overrides./<topic>.publisher.reliability (also depth, durability, history). The
  // image_transport ones (left|right/image_rect_color, depth/image_rect) cannot: Humble's
  // image_transport::create_publisher takes no options, so they stay reliable with a depth of 5.
  rclcpp::PublisherOptions overridable;
  overridable.qos_overriding_options = rclcpp::QosOverridingOptions::with_default_policies();
  for (Eye & eye : eyes_) {
    const std::string folder = eye.folder;
    eye.rect_color = image_transport::create_publisher(
      &node, folder + "/image_rect_color",
      qos.get_rmw_qos_profile());
    eye.rect = node.create_publisher<Image>(folder + "/image_rect", qos, overridable);
    eye.info = node.create_publisher<CameraInfo>(folder + "/camera_info", qos, overridable);
    if (input_) {
      continue;             // the raw eyes are the input's own
    }
    eye.raw_image = node.create_publisher<Image>(folder + "_raw/image_raw", qos, overridable);
    eye.raw_info = node.create_publisher<CameraInfo>(folder + "_raw/camera_info", qos, overridable);
    // latched, which no intra-process connection can be (Humble refuses it)
    rclcpp::PublisherOptions between_processes;
    between_processes.use_intra_process_comm = rclcpp::IntraProcessSetting::Disable;
    const rclcpp::QoS latched = rclcpp::QoS(1).reliable().transient_local();
    eye.time = node.create_publisher<Image>(folder + "/time_offset", latched, between_processes);
    eye.raw_time =
      node.create_publisher<Image>(folder + "_raw/time_offset", latched, between_processes);
  }
  if (depth) {
    // The compressedDepth plugin takes these three, by these bare names, from the node when the
    // publisher is made. Its own depth_max is 10 m and drops every depth beyond it (the README,
    // Point cloud); the quantisation step is z / 10100 whatever depth_max is, so a far limit costs
    // nothing.
    rcl_interfaces::msg::ParameterDescriptor read_only;
    read_only.read_only = true;
    node.declare_parameter<double>("depth_max", 100.0, read_only);
    node.declare_parameter<double>("depth_quantization", 100.0, read_only);
    node.declare_parameter<int64_t>("png_level", 3, read_only);
    depth_ = image_transport::create_publisher(
      &node, "depth/image_rect", qos.get_rmw_qos_profile());
    depth_info_ = node.create_publisher<CameraInfo>("depth/camera_info", qos, overridable);
    points_ = node.create_publisher<sensor_msgs::msg::PointCloud2>("points", qos, overridable);
  }
  if (!input_) {
    metadata_ = node.create_publisher<diagnostic_msgs::msg::DiagnosticArray>(
      "metadata", qos, overridable);
  }
  if (!input_ && config.publish_tf) {
    tf_ = std::make_unique<tf2_ros::StaticTransformBroadcaster>(node);
  }
  if (config.blind_range_m > 0.0) {
    blind_points_ = node.create_publisher<sensor_msgs::msg::PointCloud2>(
      "blind/points", rclcpp::QoS(10).reliable(), overridable);
  }
}

bool FramePublisher::raw_wanted() const
{
  return wanted(eyes_[0].raw_image) || wanted(eyes_[1].raw_image);
}

bool FramePublisher::cloud_wanted() const {return wanted(points_);}

// The time of a frame: the middle of its exposure in UTC for a camera; now for a recording, whose
// own times lie in the past (and go back at its loop), and under simulated time.
rclcpp::Time FramePublisher::stamp(const depz::Frame & frame) const
{
  if (!config_.replay() && !node_.get_clock()->ros_time_is_active()) {
    try {
      const depz::FrameTiming t = frame.timing();
      if (t.has_utc_offset) {
        return rclcpp::Time(t.mid_exposure_ns + t.utc_offset_ns, RCL_ROS_TIME);
      }
    } catch (const depz::DepzError &) {  // a frame without timing
    }
  }
  return node_.now();
}

// /tf_static: [parent_frame -> <prefix>_link, the mount,] <prefix>_link -> the left eye's optical
// frame (x right, y down, z forward; REP 103) -> the right eye's, one baseline along x (the images
// are rectified: no rotation between the eyes).
void FramePublisher::send_frames(const depz::Calibration & calibration)
{
  const Frames & frames = config_.frames;
  geometry_msgs::msg::TransformStamped link, eye;
  link.header.stamp = eye.header.stamp = node_.now();
  link.header.frame_id = frames.link;
  link.child_frame_id = frames.left;
  link.transform.rotation.x = -0.5;
  link.transform.rotation.y = 0.5;
  link.transform.rotation.z = -0.5;
  link.transform.rotation.w = 0.5;
  eye.header.frame_id = frames.left;
  eye.child_frame_id = frames.right;
  eye.transform.translation.x = calibration.baseline_m();
  eye.transform.rotation.w = 1.0;
  std::vector<geometry_msgs::msg::TransformStamped> transforms{link, eye};
  if (!config_.mount.parent.empty()) {
    transforms.push_back(mount_transform(config_.mount, frames.link, link.header.stamp));
  }
  tf_->sendTransform(transforms);
}

void FramePublisher::publish(const depz::Frame & frame)
{
  const std::optional<depz::Calibration> calibration = frame.calibration();
  const depz_frame_info_t info = frame.info();
  if (!calibration || !info.has_intrinsics) {
    throw StreamError("the source has no calibration: nothing to rectify with");
  }
  // the frames again when a correction (recalibration) changed the baseline by more than 10 um
  constexpr double kBaselineStepM = 1e-5;
  if (tf_) {
    const double baseline = calibration->baseline_m();
    if (!sent_frames_ || std::abs(baseline - sent_baseline_m_) > kBaselineStepM) {
      send_frames(*calibration);
      sent_frames_ = true;
      sent_baseline_m_ = baseline;
    }
  }
  // The time and frames: the middle of the exposure and this node's own, or those of the pair that
  // came in.
  const Stamped when =
    input_ ? input_->stamped(info.pts_us) : Stamped{stamp(frame), config_.frames.left,
    config_.frames.right};
  Header header;
  header.stamp = when.stamp;
  header.frame_id = when.left_frame;
  last_stamp_ = when.stamp;
  if (wanted(metadata_)) {publish_metadata(frame, header);}
  if (!input_) {publish_time_offsets(frame, when);}
  if (blind_points_) {see(frame, info, when);}
  const double baseline = calibration->baseline_m();
  // A wide-angle lens's canvas (a view window) has no pinhole of its pixels: the SDK's intrinsics
  // are NaN there, and a camera_info of NaN would break whoever reads it. Its rectified camera_info
  // is not published (README, Limitations).
  const bool pinhole = std::isfinite(info.intrinsics_fx) && std::isfinite(info.intrinsics_fy) &&
    std::isfinite(info.intrinsics_cx) && std::isfinite(info.intrinsics_cy);
  if (!pinhole && !said_no_pinhole_) {
    said_no_pinhole_ = true;
    RCLCPP_WARN(
      node_.get_logger(),
      "a wide-angle lens: its rectified images have no pinhole model, left/camera_info, "
      "right/camera_info and depth/camera_info are not published "
      "(the images, depth and points are)");
  }

  for (Eye & eye : eyes_) {
    Header h = header;
    h.frame_id = eye.id == DEPZ_EYE_LEFT ? when.left_frame : when.right_frame;
    // REP 104: the right eye's P[0,3]
    const double tx = eye.id == DEPZ_EYE_LEFT ? 0.0 : -info.intrinsics_fx * baseline;
    if (frame.has_image(eye.rectified)) {
      const depz_image_t image = frame.image(eye.rectified);
      if (wanted(eye.rect_color)) {eye.rect_color.publish(bgr8(image, h));}
      if (wanted(eye.rect)) {eye.rect->publish(std::make_unique<Image>(mono8(image, h)));}
      if (pinhole && wanted(eye.info)) {
        eye.info->publish(
          std::make_unique<CameraInfo>(
            rectified_info(
              info, image.width,
              image.height, tx, h)));
      }
    }
    if (wanted(eye.raw_image) && frame.has_image(eye.raw)) {
      eye.raw_image->publish(std::make_unique<Image>(bgr8(frame.image(eye.raw), h)));
    }
    if (wanted(eye.raw_info)) {
      publish_raw_info(eye, *calibration, h);
    }
  }
  if (depth_ && frame.has_image(DEPZ_IMAGE_DEPTH)) {
    const depz_image_t depth = frame.image(DEPZ_IMAGE_DEPTH);
    if (wanted(depth_)) {depth_.publish(depth32(depth, header));}
    if (pinhole && wanted(depth_info_)) {
      depth_info_->publish(
        std::make_unique<CameraInfo>(
          rectified_info(
            info, depth.width,
            depth.height, 0.0, header)));
    }
    if (wanted(points_)) {publish_cloud(frame, info, header, when);}
  }
  // No cloud is made (nobody listens, no depth stage, or the stream is on a second late): the frame
  // is the newest there is. Else publish_cloud says it.
  if (!wanted(points_) ||
    (frame.has_image(DEPZ_IMAGE_DEPTH) && !frame.has_image(DEPZ_IMAGE_POINT_CLOUD)))
  {
    newest_ns_ = rclcpp::Time(when.stamp).nanoseconds();
  }
}

double FramePublisher::age_s(const rclcpp::Time & now) const
{
  const int64_t newest = newest_ns_;
  return newest == 0 ? std::numeric_limits<double>::infinity() :
         static_cast<double>(now.nanoseconds() - newest) / 1e9;
}

// The frame's exposure, gain and row times, as the camera took it: a DiagnosticArray is the
// standard message that holds named values under a header, so neither side needs a message package
// of ours. No gain while it is not known for certain (the camera's own automatic does not tell it).
void FramePublisher::publish_metadata(const depz::Frame & frame, const Header & header)
{
  depz::FrameTiming timing;
  try {
    timing = frame.timing();
  } catch (const depz::DepzError &) {  // a frame without timing (an old recording)
    return;
  }
  const auto value = [](const char * key, const std::string & text) {
      diagnostic_msgs::msg::KeyValue v;
      v.key = key;
      v.value = text;
      return v;
    };
  const auto ms = [](int64_t ns) {return number("%.3f", static_cast<double>(ns) / 1e6);};
  auto message = std::make_unique<diagnostic_msgs::msg::DiagnosticArray>();
  message->header = header;
  message->status.resize(1);
  message->status[0].name = "exposure";
  std::vector<diagnostic_msgs::msg::KeyValue> & values = message->status[0].values;
  values.push_back(value("exposure_ms", ms(timing.exposure_ns)));
  values.push_back(value("exposure_uncertainty_ms", ms(timing.exposure_uncertainty_ns)));
  if (timing.has_gain) {values.push_back(value("gain", number("%.0f", timing.gain)));}
  // when each captured row was exposed (README, The time of a pixel)
  values.push_back(value("timestamp_uncertainty_ms", ms(timing.timestamp_uncertainty_ns)));
  if (timing.time_source == DEPZ_TIME_DEVICE_CLOCK || timing.time_source == DEPZ_TIME_ARRIVAL) {
    values.push_back(
      value(
        "time_source",
        timing.time_source == DEPZ_TIME_DEVICE_CLOCK ? "device_clock" : "arrival"));
  }
  if (timing.rows > 0) {values.push_back(value("rows", std::to_string(timing.rows)));}
  if (timing.row_time_ns > 0) {  // 0: the SDK has no model of this camera's readout
    values.push_back(
      value("row_time_us", number("%.3f", static_cast<double>(timing.row_time_ns) / 1e3)));
    values.push_back(
      value(
        "first_row_offset_ms",
        ms(timing.exposure_start_ns + timing.exposure_ns / 2 - timing.mid_exposure_ns)));
  }
  if (eye_rotations_deg_) {
    const auto & [left, right] = *eye_rotations_deg_;  // both turned or none (the SDK's rule)
    values.push_back(value("rows_are", left == 0 ? "rows" : "columns"));
    values.push_back(value("left_first_row_at", first_row_at(left)));
    values.push_back(value("right_first_row_at", first_row_at(right)));
  }
  metadata_->publish(std::move(message));
}

// left|right[_raw]/time_offset, each when it changes: with the rectification (a correction, another
// canvas) or the camera's mode, never with the exposure.
void FramePublisher::publish_time_offsets(const depz::Frame & frame, const Stamped & when)
{
  bool changed = false;
  const auto send = [&](const auto & publisher, auto picture, const Eye & eye, auto & sent) {
      const std::optional<TimeOffsets> offsets = time_offsets(frame, picture, eye.id);
      if (!offsets || offsets->image.data == sent) {return;}
      Header h;
      h.stamp = when.stamp;
      h.frame_id = eye.id == DEPZ_EYE_LEFT ? when.left_frame : when.right_frame;
      publisher->publish(std::make_unique<Image>(time_offset(*offsets, h)));
      sent = offsets->image.data;
      changed = true;
    };
  for (Eye & eye : eyes_) {
    if (!frame.has_image(eye.rectified)) {continue;}  // a camera of one eye
    send(eye.time, DEPZ_PICTURE_RECTIFIED, eye, eye.sent_time);
    send(eye.raw_time, DEPZ_PICTURE_RAW, eye, eye.sent_raw_time);
  }
  if (changed) {timed_frame_ = frame;}
}

// K, D, R, P of the raw eye. A wide-angle lens (kb4, eucm, splined) has none in OpenCV's pinhole
// terms: its raw camera_info is not published (README, Limitations).
void FramePublisher::publish_raw_info(
  Eye & eye, const depz::Calibration & calibration,
  const Header & header)
{
  depz_eye_rectification_t model;
  try {
    model = calibration.eye_rectification(eye.id);
  } catch (const depz::DepzError & e) {
    if (e.code() != depz::ErrorCode::UNAVAILABLE) {throw;}
    if (!said_no_raw_model_) {
      said_no_raw_model_ = true;
      RCLCPP_WARN(
        node_.get_logger(), "left_raw/camera_info and right_raw/camera_info are not published: %s",
        e.what());
    }
    return;
  }
  eye.raw_info->publish(std::make_unique<CameraInfo>(raw_info(model, header)));
}

// The rate limit keeps the cadence: a frame within a tenth of a period early still goes
// (30 -> 10 Hz is every third frame, not every fourth when one comes a millisecond short), and the
// next cloud is due a period after this one was. After a pause (the first cloud is one) the next is
// due 0.9 of a period after this cloud, so two clouds are never closer than 0.8 of a period.
bool FramePublisher::cloud_due()
{
  const Clock::time_point at = Clock::now();
  if (at + cloud_period_ / 10 < cloud_due_) {return false;}
  const auto period = std::chrono::duration_cast<Clock::duration>(cloud_period_);
  cloud_due_ = std::max(cloud_due_ + period, at + period - period / 10);
  return true;
}

// The cloud is in the frame of the eye the depth is of (the left, for a camera); the colour is that
// eye's rectified image.
void FramePublisher::publish_cloud(
  const depz::Frame & frame, const depz_frame_info_t & info,
  const Header & header, const Stamped & when)
{
  if (!frame.has_image(DEPZ_IMAGE_POINT_CLOUD) || !cloud_due()) {
    // the stream is on a second late, or the limit says not yet
    return;
  }
  const bool right_eye = info.eye == DEPZ_EYE_RIGHT;
  const depz_image_kind eye = right_eye ? DEPZ_IMAGE_RECTIFIED_RIGHT : DEPZ_IMAGE_RECTIFIED_LEFT;
  Header h = header;
  h.frame_id = right_eye ? when.right_frame : when.left_frame;
  const depz_image_t xyz = frame.image(DEPZ_IMAGE_POINT_CLOUD);
  std::optional<depz_image_t> color;
  if (config_.cloud.color && frame.has_image(eye)) {color = frame.image(eye);}
  std::optional<TimeOffsets> offsets;
  if (config_.cloud.time) {
    offsets = time_offsets(
      frame, DEPZ_PICTURE_DEPTH, right_eye ? DEPZ_EYE_RIGHT : DEPZ_EYE_LEFT);
  }
  points_->publish(
    std::make_unique<sensor_msgs::msg::PointCloud2>(
      point_cloud(xyz, color ? &*color : nullptr, offsets, config_.cloud, h)));
  newest_ns_ = rclcpp::Time(when.stamp).nanoseconds();
}

// Every frame: how much the picture shows (a covered lens shows nothing: the depth stage has
// nothing to measure, and a depth network may make depth up), and the pinhole a wall is made of.
void FramePublisher::see(
  const depz::Frame & frame, const depz_frame_info_t & info,
  const Stamped & when)
{
  const bool right_eye = info.eye == DEPZ_EYE_RIGHT;
  const depz_image_kind eye = right_eye ? DEPZ_IMAGE_RECTIFIED_RIGHT : DEPZ_IMAGE_RECTIFIED_LEFT;
  if (!frame.has_image(eye)) {return;}
  const depz_image_t picture = frame.image(eye);
  texture_ = picture_texture(picture);
  blind_ = texture_ < config_.blind_texture;
  std::lock_guard<std::mutex> lock(seen_mutex_);
  seen_ = Seen{info, picture.width, picture.height, right_eye ? when.right_frame : when.left_frame};
}

// blind/points, ten times a second: an empty cloud while the camera sees, a wall of a few hundred
// points blind_range_m ahead of the lens while it is blind, late, lost, or not streaming yet. Its
// pinhole: the last picture's; a nominal one (90 degrees across, 640 x 360) before the first and
// for a lens with no pinhole (a wide-angle one).
void FramePublisher::publish_blind(const rclcpp::Time & stamp, bool wall)
{
  if (!blind_points_) {return;}
  Header header;
  header.stamp = stamp;
  depz_frame_info_t pinhole{};
  int32_t width = 640, height = 360;
  pinhole.intrinsics_fx = pinhole.intrinsics_fy = 320.0;
  pinhole.intrinsics_cx = 319.5, pinhole.intrinsics_cy = 179.5;
  header.frame_id = config_.frames.left;
  {
    std::lock_guard<std::mutex> lock(seen_mutex_);
    if (seen_) {
      header.frame_id = seen_->frame;
      const depz_frame_info_t & p = seen_->pinhole;
      if (std::isfinite(p.intrinsics_fx) && std::isfinite(p.intrinsics_fy) &&
        std::isfinite(p.intrinsics_cx) && std::isfinite(p.intrinsics_cy))
      {
        pinhole = p, width = seen_->width, height = seen_->height;
      }
    }
  }
  // about 24 points across: a few hundred in all
  const int decimation = std::max(1, width / 24);
  auto cloud = std::make_unique<sensor_msgs::msg::PointCloud2>(
    blind_cloud(pinhole, width, height, decimation, config_.blind_range_m, header));
  if (!wall) {  // the same fields, no point
    cloud->width = 0, cloud->height = 1, cloud->row_step = 0;
    cloud->data.clear();
  }
  blind_points_->publish(std::move(cloud));
}

}  // namespace depz_ros2
