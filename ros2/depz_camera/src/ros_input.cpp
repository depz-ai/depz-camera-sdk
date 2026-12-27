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

#include "ros_input.hpp"

#include <algorithm>
#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <stdexcept>
#include <utility>

namespace depz_ros2
{
namespace
{

using CameraInfo = sensor_msgs::msg::CameraInfo;
using Image = sensor_msgs::msg::Image;
using Vec3 = std::array<double, 3>;
using Mat3 = std::array<double, 9>;
// k1 k2 p1 p2 k3 k4 k5 k6: ROS's rational_polynomial, OpenCV's order
using Distortion = std::array<double, 8>;
using Pinhole = std::array<double, 4>;     // fx fy cx cy

constexpr size_t kQueue = 2;   // pairs waiting for the pipeline (the newest stay)
constexpr size_t kMarks = 64;  // pairs whose stamps are kept until the pipeline's frame comes out
// image pairs that wait for their camera_info (the queue of image_transport::CameraSubscriber), and
// the camera_info kept per eye for them: more than the images the synchronizer holds
constexpr size_t kWaiting = 10;
constexpr size_t kInfos = 32;

// eye 0 is the left one, as in the SDK's calibration
const char * side_name(int eye) {return eye == 0 ? "left" : "right";}

std::string num(double v)
{
  char text[40];
  std::snprintf(text, sizeof text, "%.17g", v);
  return text;
}

template<class T>
bool all_finite(const T & values)
{
  return std::all_of(values.begin(), values.end(), [](double v) {return std::isfinite(v);});
}

// What a camera_info must carry for a pinhole to be made of it.
void check(const CameraInfo & info, int eye, const std::string & topic)
{
  const std::string what = std::string("the ") + side_name(eye) + " camera_info on " + topic + " ";
  if (info.width == 0 || info.height == 0) {throw std::runtime_error(what + "has no image size");}
  if (!(info.k[0] > 0.0 && info.k[4] > 0.0)) {
    throw std::runtime_error(what + "is not calibrated (K has no focal length)");
  }
  if (!all_finite(info.k) || !all_finite(info.d) || !all_finite(info.r) || !all_finite(info.p)) {
    throw std::runtime_error(what + "has numbers that are not finite");
  }
}

Distortion distortion_of(const CameraInfo & info, int eye)
{
  const std::string & model = info.distortion_model;
  Distortion d{};
  if (info.d.empty()) {return d;}
  if ((!model.empty() && model != "plumb_bob" && model != "rational_polynomial") ||
    info.d.size() > d.size())
  {
    throw std::runtime_error(
            std::string("the ") + side_name(
              eye) + " camera_info has the distortion model '" + model + "' with " +
            std::to_string(info.d.size()) +
            " coefficients: only plumb_bob and rational_polynomial (up to 8) are supported");
  }
  std::copy(info.d.begin(), info.d.end(), d.begin());
  return d;
}

Mat3 rotation_of(const CameraInfo & info)    // R, or the identity where the driver left it zero
{
  const bool zero = std::all_of(info.r.begin(), info.r.end(), [](double v) {return v == 0.0;});
  return zero ? Mat3{1, 0, 0, 0, 1, 0, 0, 0, 1} : info.r;
}

// The Rodrigues vector of a rotation matrix (the SDK's form); the eyes of a stereo pair are nearly
// parallel.
Vec3 rodrigues(const Mat3 & r)
{
  const Vec3 axis = {r[7] - r[5], r[2] - r[6], r[3] - r[1]};  // 2 sin(angle) * the unit axis
  const double s = 0.5 * std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
  const double c = 0.5 * (r[0] + r[4] + r[8] - 1.0);
  if (c < -0.5) {
    throw std::runtime_error("the rotation between the two eyes is more than 120 degrees");
  }
  const double angle = std::atan2(s, c);
  const double k = s < 1e-12 ? 0.5 : angle / (2.0 * s);
  return {k * axis[0], k * axis[1], k * axis[2]};
}

std::string camera_json(
  int eye, const Pinhole & pinhole, const Distortion & d, const CameraInfo & size,
  const Vec3 & rotation,
  const Vec3 & translation)
{
  static const char * const names[] = {"k1", "k2", "p1", "p2", "k3", "k4", "k5", "k6"};
  std::string parameters;
  const auto add = [&](const std::string & name, double v) {
      parameters += (parameters.empty() ? "\"" : ",\"") + name + "\":{\"val\":" + num(v) +
        ",\"state\":0}";
    };
  add("f", pinhole[0]), add("ar", pinhole[1] / pinhole[0]), add("cx", pinhole[2]), add(
    "cy",
    pinhole[3]);
  for (size_t i = 0; i < d.size(); i++) {
    add(names[i], d[i]);
  }
  return std::string("{\"role\":\"") + side_name(eye) + "\",\"camera_index\":" +
         std::to_string(eye) +
         ",\"model\":{\"polymorphic_name\":\"LENSMODEL_OPENCV8\","
         "\"ptr_wrapper\":{\"data\":{\"parameters\":{"
         +
         parameters +
         "},\"CameraModelCRT\":{\"CameraModelBase\":{\"imageSize\":{\"width\":" + std::to_string(
    size.width) +
         ",\"height\":" + std::to_string(size.height) +
         "}}}}}},\"transform\":{\"rotation\":{\"rx\":" + num(rotation[0]) +
         ",\"ry\":" + num(rotation[1]) + ",\"rz\":" + num(rotation[2]) +
         "},\"translation\":{\"x\":" + num(translation[0]) +
         ",\"y\":" + num(translation[1]) + ",\"z\":" + num(translation[2]) + "}}}";
}

bool same(const CameraInfo & a, const CameraInfo & b)
{
  return a.width == b.width && a.height == b.height && a.distortion_model == b.distortion_model &&
         a.d == b.d &&
         a.k == b.k && a.r == b.r && a.p == b.p;
}

size_t channels_of(const std::string & encoding)
{
  return encoding == "bgr8" || encoding == "rgb8" ? 3 : encoding == "mono8" ? 1 : 0;
}

// One eye into its half of a BGR8 side-by-side picture.
void to_bgr(const Image & m, uint8_t * dst, size_t stride)
{
  const size_t width = m.width;
  for (size_t y = 0; y < m.height; y++) {
    const uint8_t * in = m.data.data() + y * m.step;
    uint8_t * out = dst + y * stride;
    if (m.encoding == "bgr8") {
      std::memcpy(out, in, 3 * width);
    } else if (m.encoding == "rgb8") {
      for (size_t x = 0; x < width; x++) {
        out[3 * x] = in[3 * x + 2], out[3 * x + 1] = in[3 * x + 1], out[3 * x + 2] = in[3 * x];
      }
    } else {
      for (size_t x = 0; x < width; x++) {
        out[3 * x] = out[3 * x + 1] = out[3 * x + 2] = in[x];
      }
    }
  }
}

int64_t nanoseconds(const builtin_interfaces::msg::Time & t)
{
  return int64_t(t.sec) * 1000000000 + t.nanosec;
}

std::string seconds_text(const builtin_interfaces::msg::Time & t)
{
  char text[40];
  std::snprintf(text, sizeof text, "%d.%09u", t.sec, t.nanosec);
  return text;
}

}  // namespace

std::string calibration_json(const CameraInfo & left, const CameraInfo & right, bool rectified)
{
  const double tx = right.p[0] > 0.0 ? right.p[3] / right.p[0] : 0.0;
  if (!(tx < 0.0)) {
    throw std::runtime_error(
            "the right camera_info has no baseline: Tx = P[0,3] / P[0,0] (= -baseline) must be "
            "negative, it is " + num(tx));
  }
  const CameraInfo * eye[2] = {&left, &right};
  Vec3 rotation{}, translation{tx, 0, 0};
  Pinhole pinhole[2];
  Distortion d[2] = {};
  if (rectified) {
    for (int e = 0; e < 2; e++) {
      pinhole[e] = {eye[e]->p[0], eye[e]->p[5], eye[e]->p[2], eye[e]->p[6]};
    }
  } else {
    for (int e = 0; e < 2; e++) {
      pinhole[e] = {eye[e]->k[0], eye[e]->k[4], eye[e]->k[2], eye[e]->k[5]};
      d[e] = distortion_of(*eye[e], e);
    }
    const Mat3 r1 = rotation_of(left), r2 = rotation_of(right);
    Mat3 relative;  // R2^T R1
    for (int i = 0; i < 3; i++) {
      for (int j = 0; j < 3; j++) {
        relative[3 * i + j] = r2[i] * r1[j] + r2[3 + i] * r1[3 + j] + r2[6 + i] * r1[6 + j];
      }
    }
    rotation = rodrigues(relative);
    translation = {tx * r2[0], tx * r2[1], tx * r2[2]};  // R2^T (Tx, 0, 0)
  }
  const auto camera = [&](int e, const Vec3 & r, const Vec3 & t) {
      return camera_json(e, pinhole[e], d[e], *eye[e], r, t);
    };
  return "{\"cameras\":[" +
         camera(0, Vec3{}, Vec3{}) + "," + camera(1, rotation, translation) + "]}";
}

RosInput::RosInput(rclcpp::Node & node, const RosInputOptions & options)
: node_(node), rectified_(options.rectified)
{
  const rclcpp::QoS qos = options.reliable ? rclcpp::QoS(10).reliable() : rclcpp::SensorDataQoS();
  for (int e = 0; e < 2; e++) {
    const std::string base = std::string("in/") + side_name(e);
    images_[e].subscribe(&node, base + "/image_raw", qos.get_rmw_qos_profile());
    info_subs_[e] = node.create_subscription<CameraInfo>(
      base + "/camera_info", qos,
      [this, e](CameraInfo::ConstSharedPtr m) {
        std::lock_guard<std::mutex> lock(m_);
        on_info(e, *m);
      });
  }
  if (options.approx_sync) {
    Approximate policy(10);
    policy.setMaxIntervalDuration(rclcpp::Duration::from_seconds(options.sync_slop_s));
    approximate_ = std::make_unique<message_filters::Synchronizer<Approximate>>(
      std::as_const(
        policy), images_[0], images_[1]);
    approximate_->registerCallback(
      std::bind(
        &RosInput::on_pair, this, std::placeholders::_1,
        std::placeholders::_2));
  } else {
    exact_ = std::make_unique<message_filters::Synchronizer<Exact>>(
      Exact(
        10), images_[0], images_[1]);
    exact_->registerCallback(
      std::bind(
        &RosInput::on_pair, this, std::placeholders::_1,
        std::placeholders::_2));
  }
}

void RosInput::on_pair(const Image::ConstSharedPtr & left, const Image::ConstSharedPtr & right)
{
  std::lock_guard<std::mutex> lock(m_);
  matched_++;
  try {
    check_images(*left, *right);
    waiting_.push_back(Pair{{left, right}, nullptr});
    for (; waiting_.size() > kWaiting; waiting_.pop_front()) {
      drop_unpaired(waiting_.front());
    }
  } catch (const std::exception & e) {
    RCLCPP_ERROR_THROTTLE(
      node_.get_logger(),
      *node_.get_clock(), 5000, "input: %s; the pair is dropped", e.what());
  }
  pair_with_infos();
  cv_.notify_all();
}

void RosInput::on_info(int eye, const CameraInfo & info)
{
  infos_[eye].push_back(info);
  seen_info_[eye]++;
  for (; infos_[eye].size() > kInfos; infos_[eye].pop_front()) {
  }
  pair_with_infos();
  cv_.notify_all();
}

// The camera_info an image goes with: the one of its stamp (the newest, if a stamp came twice).
const CameraInfo * RosInput::info_of(int eye, const Image & image) const
{
  const auto & infos = infos_[eye];
  const auto found = std::find_if(
    infos.rbegin(), infos.rend(), [&image](const CameraInfo & info) {
      return info.header.stamp == image.header.stamp;
    });
  return found == infos.rend() ? nullptr : &*found;
}

// The camera_info of this eye may still come for an image: it has seen none yet, or none past the
// image's stamp (a topic keeps its order, so a later stamp means this one was lost).
bool RosInput::info_may_come(int eye, const Image & image) const
{
  return infos_[eye].empty() ||
         nanoseconds(infos_[eye].back().header.stamp) < nanoseconds(image.header.stamp);
}

// The waiting pairs, oldest first, each as soon as the camera_info of both its images are here: a
// pair is calibrated with those and no others, whichever came first. One whose camera_info cannot
// come any more is dropped; the pairs behind it wait for it, so that the queue stays in time.
void RosInput::pair_with_infos()
{
  while (!waiting_.empty()) {
    const Pair & head = waiting_.front();
    const CameraInfo * info[2] = {info_of(0, *head.eye[0]), info_of(1, *head.eye[1])};
    const auto missing = [&](int e) {return !info[e];};
    const auto lost = [&](int e) {return missing(e) && !info_may_come(e, *head.eye[e]);};
    if (lost(0) || lost(1)) {
      drop_unpaired(head);
    } else if (missing(0) || missing(1)) {
      return;
    } else {
      try {
        accept(head, info);
      } catch (const std::exception & e) {
        RCLCPP_ERROR_THROTTLE(
          node_.get_logger(),
          *node_.get_clock(), 5000, "input: %s; the pair is dropped", e.what());
      }
    }
    waiting_.pop_front();
  }
}

// A pair that has no camera_info of its stamp (a sender that does not stamp it as its image, or a
// message that was lost): counted and said, once in five seconds. Before the first camera_info of
// an eye comes, waiting_for says what is missing.
void RosInput::drop_unpaired(const Pair & pair)
{
  for (int e = 0; e < 2; e++) {
    if (infos_[e].empty() || info_of(e, *pair.eye[e])) {continue;}
    unpaired_++;
    RCLCPP_WARN_THROTTLE(
      node_.get_logger(),
      *node_.get_clock(), 5000,
      "input: no camera_info on %s has the stamp %s of its image (the latest has %s): "
      "the pair is dropped (%" PRId64 " so far)",
      info_subs_[e]->get_topic_name(), seconds_text(pair.eye[e]->header.stamp).c_str(),
      seconds_text(infos_[e].back().header.stamp).c_str(), unpaired_);
    return;
  }
}

// What the two images of a pair must be, whatever the camera_info say.
void RosInput::check_images(const Image & left, const Image & right) const
{
  const Image * eye[2] = {&left, &right};
  for (int e = 0; e < 2; e++) {
    const Image & m = *eye[e];
    const std::string topic = std::string(images_[e].getSubscriber()->get_topic_name());
    if (!channels_of(m.encoding)) {
      throw std::runtime_error(
              "the image on " + topic + " is " + m.encoding +
              " (bgr8, rgb8 and mono8 are supported)");
    }
    if (m.step < m.width * channels_of(m.encoding) || m.data.size() < size_t(m.step) * m.height) {
      throw std::runtime_error("the image on " + topic + " has less data than its size says");
    }
    if (m.width != left.width || m.height != left.height) {
      throw std::runtime_error(
              "the two images have different sizes (" + std::to_string(left.width) + "x" +
              std::to_string(left.height) + " and " + std::to_string(m.width) + "x" +
              std::to_string(m.height) + ")");
    }
  }
}

// The checks of one pair against its camera_info, and its calibration when they changed; the pair
// joins the queue only if all hold.
void RosInput::accept(Pair pair, const CameraInfo * const info[2])
{
  const Image & left = *pair.eye[0];
  for (int e = 0; e < 2; e++) {
    check(*info[e], e, info_subs_[e]->get_topic_name());
    if (info[e]->width != left.width || info[e]->height != left.height) {
      throw std::runtime_error(
              std::string("the ") + side_name(e) + " camera_info says " +
              std::to_string(info[e]->width) + "x" + std::to_string(info[e]->height) +
              ", the images are " + std::to_string(left.width) + "x" + std::to_string(left.height));
    }
  }
  if (size_[0] != 0 && (size_[0] != int32_t(left.width) || size_[1] != int32_t(left.height))) {
    throw std::runtime_error(
            "the image size changed from " + std::to_string(size_[0]) + "x" +
            std::to_string(size_[1]) +
            " to " + std::to_string(left.width) + "x" + std::to_string(left.height) +
            ": a node keeps the size it started with");
  }
  if (!json_ || !same(*info[0], used_[0]) || !same(*info[1], used_[1])) {
    std::string text = calibration_json(*info[0], *info[1], rectified_);
    used_[0] = *info[0], used_[1] = *info[1];
    if (!json_ || *json_ != text) {json_ = std::make_shared<const std::string>(std::move(text));}
  }
  size_ = {int32_t(left.width), int32_t(left.height)};
  pair.json = json_;
  queue_.push_back(std::move(pair));
  for (; queue_.size() > kQueue; queue_.pop_front()) {
    dropped_++;
    RCLCPP_WARN_THROTTLE(
      node_.get_logger(),
      *node_.get_clock(), 5000,
      "input: the pipeline is slower than the input: a waiting pair is dropped (%" PRId64
      " so far)",
      dropped_);
  }
}

bool RosInput::wait_ready(std::chrono::milliseconds timeout)
{
  std::unique_lock<std::mutex> lock(m_);
  return cv_.wait_for(
    lock, timeout,
    [this] {return !queue_.empty() || stopped_;}) && !queue_.empty();
}

std::string RosInput::waiting_for() const
{
  std::lock_guard<std::mutex> lock(m_);
  std::string out;
  const auto add = [&](const std::string & text) {out += (out.empty() ? "" : "; ") + text;};
  for (int e = 0; e < 2; e++) {
    if (images_[e].getSubscriber()->get_publisher_count() == 0) {
      add("no publisher on " + std::string(images_[e].getSubscriber()->get_topic_name()));
    }
    if (!seen_info_[e]) {
      add("no camera_info yet on " + std::string(info_subs_[e]->get_topic_name()));
    }
  }
  if (out.empty()) {
    add(
      unpaired_ ? "no camera_info has the stamp of its image (REP 104: a camera_info is stamped as "
      "the image it describes)" :
      matched_ ? "the pairs that match are refused (the errors above)" :
      "no two images have the same stamp (approx_sync:=true takes a slop)");
  }
  return out;
}

void RosInput::shutdown()
{
  std::lock_guard<std::mutex> lock(m_);
  if (!stopped_) {
    RCLCPP_INFO(
      node_.get_logger(),
      "input: %" PRId64 " pairs matched, %" PRId64 " dropped for a pipeline that was slower, "
      "%" PRId64 " for want of a camera_info with their stamp",
      matched_, dropped_, unpaired_);
  }
  stopped_ = true;
  cv_.notify_all();
}

Stamped RosInput::stamped(int64_t pts_us) const
{
  {
    std::lock_guard<std::mutex> lock(m_);
    for (auto it = marks_.rbegin(); it != marks_.rend(); ++it) {
      if (it->pts_us == pts_us) {return it->when;}}
  }
  RCLCPP_WARN_THROTTLE(
    node_.get_logger(),
    *node_.get_clock(), 5000,
    "input: no stamp kept for a frame (pts %" PRId64 " us); now stands in", pts_us);
  return {node_.now(), "", ""};
}

void RosInput::open(depz_source_info_t & info)
{
  std::lock_guard<std::mutex> lock(m_);
  if (size_[0] == 0) {
    throw std::runtime_error("no pair has arrived: the size of the eyes is not known");
  }
  std::snprintf(
    info.name, sizeof info.name, "ROS stereo pair on %s",
    images_[0].getSubscriber()->get_topic_name());
  std::snprintf(info.clock_domain, sizeof info.clock_domain, "ros");
  info.width = 2 * size_[0];
  info.height = size_[1];
  info.is_live = 1;
  info.is_stereo = 1;
}

bool RosInput::grab(int32_t timeout_ms, depz_image_t & image, int64_t & pts_us)
{
  Pair pair;
  {
    std::unique_lock<std::mutex> lock(m_);
    const auto ready = [this] {return !queue_.empty() || stopped_;};
    if (timeout_ms < 0) {
      cv_.wait(lock, ready);
    } else {
      cv_.wait_for(lock, std::chrono::milliseconds(timeout_ms), ready);
    }
    if (queue_.empty()) {return false;}
    pair = std::move(queue_.front());
    queue_.pop_front();
    const int64_t t = nanoseconds(pair.eye[0]->header.stamp);
    if (t0_ns_ < 0) {t0_ns_ = t;}
    // strictly increasing: a key
    last_pts_us_ = pts_us = std::max(last_pts_us_ + 1, (t - t0_ns_) / 1000);
    marks_.push_back(
      {pts_us, {pair.eye[0]->header.stamp, pair.eye[0]->header.frame_id,
          pair.eye[1]->header.frame_id}});
    while (marks_.size() > kMarks) {marks_.pop_front();}
    current_ = pair.json;
  }
  const size_t w = pair.eye[0]->width, h = pair.eye[0]->height, stride = 6 * w;
  sbs_.resize(stride * h);
  for (int e = 0; e < 2; e++) {
    to_bgr(*pair.eye[e], sbs_.data() + 3 * w * e, stride);
  }
  image.data = sbs_.data();
  image.width = int32_t(2 * w);
  image.height = int32_t(h);
  image.stride_bytes = int32_t(stride);
  image.format = DEPZ_PIX_BGR8;
  return true;
}

// The calibration of the pair the last grab gave (before any grab: of the first waiting), when it
// is not the one the SDK has: the SDK asks after every grab.
depz::Calibration RosInput::calibration(std::shared_ptr<const std::string> & given)
{
  std::lock_guard<std::mutex> lock(m_);
  const std::shared_ptr<const std::string> & json =
    current_ ? current_ : queue_.empty() ? current_ : queue_.front().json;
  if (!json || json == given) {return depz::Calibration();}
  depz::Calibration c = depz::Calibration::from_json(*json);
  given = json;
  return c;
}

namespace
{

class RosSource : public depz::FrameSource
{
public:
  explicit RosSource(std::shared_ptr<RosInput> input)
  : input_(std::move(input)) {}
  void open(depz_source_info_t & info) override {input_->open(info);}
  bool grab(int32_t timeout_ms, depz_image_t & image, int64_t & pts_us) override
  {
    return input_->grab(timeout_ms, image, pts_us);
  }
  depz::Calibration calibration() override {return input_->calibration(given_);}

private:
  std::shared_ptr<RosInput> input_;
  std::shared_ptr<const std::string> given_;
};

}  // namespace

std::unique_ptr<depz::FrameSource> ros_source(std::shared_ptr<RosInput> input)
{
  return std::make_unique<RosSource>(std::move(input));
}

}  // namespace depz_ros2
