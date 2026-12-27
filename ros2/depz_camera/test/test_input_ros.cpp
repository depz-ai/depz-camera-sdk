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

// input:=ros: a node that takes the pair of another DEPZ node answers with the other's own bytes,
// frame by frame, also where the calibration changes between frames (the tiny recording's does).
// The reference is a node on the recording (/a): its raw eyes with their camera_info, and what it
// made of each pair. The node under test (/b, input:=ros) is given those raw eyes and camera_info:
//   - by a sender of the test, one frame at a time, the camera_info before the images or after them
//     (what a network does not promise); the calibration of a frame is then known to be its own;
//   - straight from /a, as a real loop runs, whatever frames /b keeps up with.
// Whichever frame /b answers, the rectified eyes, the depth and the three camera_info must equal
// /a's of the same stamp, byte for byte. Left out: the recording's last frame, where its user
// turned rectify_alpha to 0.5 - a choice of /a's, which no camera_info says. A camera_info that is
// the latest, not the image's own, fails the "after" case at the first change of the calibration.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/camera_info.hpp>
#include <sensor_msgs/msg/image.hpp>

#include "camera_node.hpp"
#include "probe.hpp"
#include "ros_input.hpp"

namespace
{

using sensor_msgs::msg::CameraInfo;
using sensor_msgs::msg::Image;
using Clock = std::chrono::steady_clock;
using depz_test::Probe;

const char kReference[] = "/a";  // the node on the recording
const char kUnderTest[] = "/b";  // the node on input:=ros
const char kFeed[] = "/feed";    // where the test's sender publishes
constexpr size_t kFrames = 12;   // two turns of the 6-frame recording

// What a node says of one pair: the message of each topic, by the topic's name under the node.
using Frame = std::map<std::string, std::shared_ptr<const void>>;

const std::vector<std::string> kEyes = {"left_raw/image_raw", "right_raw/image_raw"};
const std::vector<std::string> kEyeInfos = {"left_raw/camera_info", "right_raw/camera_info"};
const std::vector<std::string> kAnswerImages =
{"left/image_rect", "right/image_rect", "depth/image_rect"};
const std::vector<std::string> kAnswerInfos =
{"left/camera_info", "right/camera_info", "depth/camera_info"};

int64_t nanoseconds(const std_msgs::msg::Header & header)
{
  return int64_t(header.stamp.sec) * 1000000000 + header.stamp.nanosec;
}

// Every message of the node in namespace ns, kept by stamp (the node stamps one pair's messages
// alike): its raw eyes too if raw.
class Collector
{
public:
  Collector(Probe & probe, const std::string & ns, bool raw)
  {
    for (const auto & topic : kAnswerImages) {listen<Image>(probe, ns, topic);}
    for (const auto & topic : kAnswerInfos) {listen<CameraInfo>(probe, ns, topic);}
    for (const auto & topic : raw ? kEyes : std::vector<std::string>{}) {
      listen<Image>(probe, ns, topic);
    }
    for (const auto & topic : raw ? kEyeInfos : std::vector<std::string>{}) {
      listen<CameraInfo>(probe, ns, topic);
    }
  }

  // The frame of this stamp if it has all these topics.
  const Frame * complete(int64_t stamp, const std::vector<const std::vector<std::string> *> & want)
  const
  {
    const auto found = frames_.find(stamp);
    if (found == frames_.end()) {return nullptr;}
    for (const auto * topics : want) {
      for (const auto & topic : *topics) {
        if (!found->second.count(topic)) {return nullptr;}
      }
    }
    return &found->second;
  }

  std::map<int64_t, Frame> frames_;

private:
  template<class M>
  void listen(Probe & probe, const std::string & ns, const std::string & topic)
  {
    probe.listen<M>(
      ns + "/" + topic, rclcpp::QoS(100), [this, topic](const M & message) {
        frames_[nanoseconds(message.header)][topic] = std::make_shared<M>(message);
      });
  }
};

template<class M>
const M & message(const Frame & frame, const std::string & topic)
{
  return *std::static_pointer_cast<const M>(frame.at(topic));
}

// The sender of the test: the raw eyes and the camera_info of a frame, as a camera driver
// publishes them, the images and the camera_info separately.
class Sender : public rclcpp::Node
{
public:
  Sender()
  : Node("sender")
  {
    const rclcpp::QoS qos = rclcpp::QoS(10).reliable();
    for (int e = 0; e < 2; e++) {
      const std::string side = e == 0 ? "left" : "right";
      images_[e] = create_publisher<Image>(std::string(kFeed) + "/" + side + "/image_raw", qos);
      infos_[e] = create_publisher<CameraInfo>(
        std::string(kFeed) + "/" + side + "/camera_info", qos);
    }
  }
  bool heard() const
  {
    return images_[0]->get_subscription_count() && images_[1]->get_subscription_count() &&
           infos_[0]->get_subscription_count() && infos_[1]->get_subscription_count();
  }
  void send_images(const Frame & frame)
  {
    for (int e = 0; e < 2; e++) {images_[e]->publish(message<Image>(frame, kEyes[e]));}
  }
  void send_infos(const Frame & frame)
  {
    for (int e = 0; e < 2; e++) {infos_[e]->publish(message<CameraInfo>(frame, kEyeInfos[e]));}
  }

private:
  rclcpp::Publisher<Image>::SharedPtr images_[2];
  rclcpp::Publisher<CameraInfo>::SharedPtr infos_[2];
};

// The four topics a sender under ns publishes the pair on: left and right image_raw, left and
// right camera_info, in the folders <side><folder_suffix> ("left", or "left_raw" of a DEPZ node).
std::array<std::string, 4> topics_of(const std::string & ns, const std::string & folder_suffix)
{
  const auto in = [&](const char * side, const char * name) {
      return ns + "/" + side + folder_suffix + "/" + name;
    };
  return {in("left", "image_raw"), in("right", "image_raw"), in("left", "camera_info"),
    in("right", "camera_info")};
}

// The node under test: input:=ros on these four topics.
rclcpp::NodeOptions input_options(const std::array<std::string, 4> & topics)
{
  return depz_test::node_options(
    kUnderTest, {rclcpp::Parameter("input", "ros")},
    {"-r", "in/left/image_raw:=" + topics[0], "-r", "in/right/image_raw:=" + topics[1],
      "-r", "in/left/camera_info:=" + topics[2], "-r", "in/right/camera_info:=" + topics[3]});
}

class InputRos : public testing::Test
{
protected:
  static void SetUpTestSuite()
  {
    if (std::filesystem::is_regular_file(depz_test::recording())) {depz_test::init_ros("74");}
  }
  static void TearDownTestSuite()
  {
    if (rclcpp::ok()) {rclcpp::shutdown();}
  }
  void SetUp() override
  {
    if (!rclcpp::ok()) {GTEST_SKIP() << "no stereo recording: set DEPZ_TEST_RECORDING";}
    executor_ = std::make_unique<rclcpp::executors::SingleThreadedExecutor>();
  }

  // Spins until done() or the seconds pass; whether done() came true.
  template<class Done>
  bool spin_until(double seconds, Done done)
  {
    const Clock::time_point until = Clock::now() + std::chrono::duration_cast<Clock::duration>(
      std::chrono::duration<double>(seconds));
    while (!done()) {
      if (Clock::now() > until) {return false;}
      executor_->spin_some();
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return true;
  }

  // The first n whole frames of a node on the recording, in time order: its raw eyes with their
  // camera_info, and what it made of them. A message a busy computer lost leaves its frame out.
  std::vector<std::pair<int64_t, Frame>> reference(size_t n)
  {
    const auto probe = std::make_shared<Probe>();
    Collector collected(*probe, kReference, true);
    const auto node = std::make_shared<depz_ros2::CameraNode>(
      depz_test::recording_node_options({}, kReference));
    executor_->add_node(node);
    executor_->add_node(probe);
    std::vector<std::pair<int64_t, Frame>> frames;
    const auto enough = [&] {
        frames.clear();
        for (const auto &[stamp, frame] : collected.frames_) {
          if (collected.complete(stamp, {&kEyes, &kEyeInfos, &kAnswerImages, &kAnswerInfos})) {
            frames.emplace_back(stamp, frame);
          }
        }
        return frames.size() >= n;
      };
    EXPECT_TRUE(spin_until(60, enough)) << "the node on the recording gave " << frames.size() <<
      " whole frames of " << n;
    frames.resize(std::min(frames.size(), n));
    executor_->remove_node(probe);
    executor_->remove_node(node);
    return frames;
  }

  // How many different calibrations the camera_info of these frames carry (K, D, R, P, both eyes).
  static size_t calibrations_in(const std::vector<Frame> & frames)
  {
    std::set<std::vector<double>> seen;
    for (const Frame & frame : frames) {
      std::vector<double> numbers;
      for (const auto & topic : kEyeInfos) {
        const CameraInfo & info = message<CameraInfo>(frame, topic);
        numbers.insert(numbers.end(), info.k.begin(), info.k.end());
        numbers.insert(numbers.end(), info.p.begin(), info.p.end());
        numbers.insert(numbers.end(), info.r.begin(), info.r.end());
        numbers.insert(numbers.end(), info.d.begin(), info.d.end());
      }
      seen.insert(numbers);
    }
    return seen.size();
  }

  // Whether two frames have the same K, D and R of both eyes.
  static bool same_cameras(const Frame & a, const Frame & b)
  {
    return std::all_of(
      kEyeInfos.begin(), kEyeInfos.end(), [&](const std::string & topic) {
        const CameraInfo & x = message<CameraInfo>(a, topic), & y = message<CameraInfo>(b, topic);
        return x.k == y.k && x.d == y.d && x.r == y.r;
      });
  }

  // The frames (whole ones) rectified with rectify_alpha 0, the default and /b's: an alpha above 0
  // shows more of the same cameras' view, so its focal length is the smaller one.
  static std::map<int64_t, Frame> with_default_alpha(const std::map<int64_t, Frame> & frames)
  {
    const auto focal = [](const Frame & frame) {
        return message<CameraInfo>(frame, "left/camera_info").p[0];
      };
    std::map<int64_t, Frame> kept;
    for (const auto &[stamp, frame] : frames) {
      const Frame & one = frame;
      const bool wider = std::any_of(
        frames.begin(), frames.end(), [&](const auto & other) {
          return same_cameras(one, other.second) && focal(one) < focal(other.second) * (1 - 1e-9);
        });
      if (!wider) {kept[stamp] = frame;}
    }
    return kept;
  }

  // The pinhole of a camera_info the two nodes make from one calibration: the first from the
  // calibration itself, the second from the K, D, R and P that the first printed, so a last digit
  // of fx may differ (1 in 1e16); a calibration that was another would differ by far more.
  template<class Numbers>
  static bool close(const Numbers & a, const Numbers & b)
  {
    for (size_t i = 0; i < a.size(); i++) {
      if (!(std::abs(a[i] - b[i]) <= 1e-12 * std::max(1.0, std::abs(a[i])))) {return false;}
    }
    return true;
  }

  // What the node under test said of a pair is what the node on the recording said of it: the
  // images and the depth to the byte, the camera_info to the pinhole's last digit.
  static void expect_same_answers(int64_t stamp, const Frame & reference, const Frame & answered)
  {
    for (const auto & topic : kAnswerImages) {
      EXPECT_TRUE(message<Image>(reference, topic) == message<Image>(answered, topic)) <<
        topic << " at " << stamp << " differs from the node on the recording";
    }
    for (const auto & topic : kAnswerInfos) {
      const CameraInfo & was = message<CameraInfo>(reference, topic);
      const CameraInfo & now = message<CameraInfo>(answered, topic);
      EXPECT_TRUE(
        was.header == now.header && was.width == now.width && was.height == now.height &&
        was.distortion_model == now.distortion_model && was.d == now.d && was.r == now.r &&
        close(was.k, now.k) && close(was.p, now.p)) <<
        topic << " at " << stamp << " differs from the node on the recording";
    }
  }

  // The frames sent one at a time to a node on input:=ros, each answered before the next goes (so
  // that nothing is dropped for being slow): the camera_info after the images, or before them.
  void send_and_compare(bool infos_first)
  {
    const auto whole = reference(kFrames);
    ASSERT_EQ(whole.size(), kFrames);
    const auto sent = with_default_alpha({whole.begin(), whole.end()});
    std::vector<Frame> frames;
    for (const auto & pair : sent) {frames.push_back(pair.second);}
    ASSERT_GE(calibrations_in(frames), 2u) << "the recording's calibration does not change here";

    const auto probe = std::make_shared<Probe>();
    Collector answers(*probe, kUnderTest, false);
    const auto sender = std::make_shared<Sender>();
    const auto node = std::make_shared<depz_ros2::CameraNode>(
      input_options(topics_of(kFeed, "")));
    executor_->add_node(node);
    executor_->add_node(probe);
    executor_->add_node(sender);
    ASSERT_TRUE(spin_until(30, [&] {return sender->heard();})) << "the node does not subscribe";
    for (const auto &[stamp, frame] : sent) {
      if (infos_first) {sender->send_infos(frame);}
      sender->send_images(frame);
      if (!infos_first) {
        // the images are in the node, their camera_info are not
        spin_until(0.05, [] {return false;});
        sender->send_infos(frame);
      }
      ASSERT_TRUE(
        spin_until(10, [&] {return answers.complete(stamp, {&kAnswerImages, &kAnswerInfos});})) <<
        "no answer to the frame at " << stamp;
      expect_same_answers(stamp, frame, *answers.complete(stamp, {&kAnswerImages, &kAnswerInfos}));
    }
    executor_->remove_node(sender);
    executor_->remove_node(probe);
    executor_->remove_node(node);
  }

  // made in SetUp: an executor needs ROS initialized, which a run without a recording is not
  std::unique_ptr<rclcpp::executors::SingleThreadedExecutor> executor_;
};


TEST_F(InputRos, a_calibration_that_changes_is_that_of_its_image_when_the_camera_info_follows_it) {
  send_and_compare(false);
}

TEST_F(InputRos, a_calibration_that_changes_is_that_of_its_image_when_the_camera_info_comes_first) {
  send_and_compare(true);
}

// A camera_info that is not the image's own is never used for it: the pair is dropped, and the
// next pair, whose camera_info is its own, is answered.
TEST_F(InputRos, an_image_whose_camera_info_has_another_stamp_is_dropped_not_calibrated_with_it) {
  const auto sent = reference(4);
  ASSERT_EQ(sent.size(), 4u);
  const auto probe = std::make_shared<Probe>();
  Collector answers(*probe, kUnderTest, false);
  const auto sender = std::make_shared<Sender>();
  const auto node = std::make_shared<depz_ros2::CameraNode>(
    input_options(topics_of(kFeed, "")));
  executor_->add_node(node);
  executor_->add_node(probe);
  executor_->add_node(sender);
  ASSERT_TRUE(spin_until(30, [&] {return sender->heard();}));
  const auto answered = [&](int64_t stamp, double seconds) {
      return spin_until(
        seconds, [&] {return answers.complete(stamp, {&kAnswerImages, &kAnswerInfos});});
    };
  sender->send_infos(sent[0].second), sender->send_images(sent[0].second);
  ASSERT_TRUE(answered(sent[0].first, 5));
  // the second frame's camera_info come a nanosecond late: no image has that stamp
  Frame late = sent[1].second;
  for (const auto & topic : kEyeInfos) {
    auto info = std::make_shared<CameraInfo>(message<CameraInfo>(late, topic));
    info->header.stamp.nanosec += 1;
    late[topic] = info;
  }
  sender->send_infos(late), sender->send_images(sent[1].second);
  EXPECT_FALSE(answered(sent[1].first, 0.5)) <<
    "an image was calibrated with a camera_info of another stamp";
  sender->send_infos(sent[2].second), sender->send_images(sent[2].second);
  EXPECT_TRUE(answered(sent[2].first, 5));
  executor_->remove_node(sender);
  executor_->remove_node(probe);
  executor_->remove_node(node);
}

// A pipeline made again on the same topics (after an error) gets the calibration too.
TEST_F(InputRos, each_connection_is_given_the_calibration) {
  const auto frames = reference(1);
  ASSERT_EQ(frames.size(), 1u);
  const auto sender = std::make_shared<Sender>();
  const auto node = std::make_shared<rclcpp::Node>("input", input_options(topics_of(kFeed, "")));
  const auto input = std::make_shared<depz_ros2::RosInput>(*node, depz_ros2::RosInputOptions());
  executor_->add_node(node);
  ASSERT_TRUE(spin_until(20, [&] {return sender->heard();}));
  sender->send_images(frames[0].second);
  sender->send_infos(frames[0].second);
  ASSERT_TRUE(spin_until(20, [&] {return input->wait_ready(std::chrono::milliseconds(0));}));
  for (int connection = 0; connection < 2; connection++) {
    const auto source = depz_ros2::ros_source(input);
    EXPECT_TRUE(source->calibration()) << "connection " << connection;
    EXPECT_FALSE(source->calibration()) << "the same one, told already";
  }
  executor_->remove_node(node);
}

// The loop as a real one runs: the node on the recording publishes, the node on input:=ros takes
// its raw eyes and camera_info as they come, and keeps up with what it can.
TEST_F(InputRos, a_loop_of_two_nodes_answers_each_frame_it_keeps_with_the_bytes_of_the_first) {
  const auto probe = std::make_shared<Probe>();
  Collector first(*probe, kReference, true), second(*probe, kUnderTest, false);
  const auto camera = std::make_shared<depz_ros2::CameraNode>(
    depz_test::recording_node_options({}, kReference));
  const auto input = std::make_shared<depz_ros2::CameraNode>(
    input_options(topics_of(kReference, "_raw")));
  executor_->add_node(camera);
  executor_->add_node(input);
  executor_->add_node(probe);
  std::map<int64_t, Frame> compared;
  const auto enough = [&] {
      compared.clear();
      for (const auto &[stamp, answered] : second.frames_) {
        if (second.complete(stamp, {&kAnswerImages, &kAnswerInfos}) &&
          first.complete(stamp, {&kEyes, &kEyeInfos, &kAnswerImages, &kAnswerInfos}))
        {
          compared[stamp] = first.frames_.at(stamp);
        }
      }
      compared = with_default_alpha(compared);
      return compared.size() >= kFrames;
    };
  ASSERT_TRUE(spin_until(60, enough)) << "the loop answered " << compared.size() << " frames";
  std::vector<Frame> frames;
  for (const auto &[stamp, frame] : compared) {
    frames.push_back(frame);
    expect_same_answers(stamp, frame, second.frames_.at(stamp));
  }
  EXPECT_GE(calibrations_in(frames), 2u) << "the calibration did not change in the loop";
}

}  // namespace
