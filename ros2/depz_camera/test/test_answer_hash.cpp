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

// The gate of "the same answer": a tidy-up, a split of a file, a faster loop must not change one
// byte the node says. The node runs on the SDK's tiny stereo recording (classical matcher, no
// camera); for each topic the first 30 messages (five turns of the 6-frame recording) are each
// hashed over what they say, the stamp left out (it is the time of the run), and the distinct
// hashes, sorted, are folded into one. A set, not a sequence: a frame the pipeline drops on a busy
// computer, or the turn the recording happens to start the topic in, must not change the answer;
// what the node says of each frame must. answer_hash.txt holds the table of the commit that
// recorded it; this test asserts it.
//
// Two things hold it: a change in the plugin shows as "answer changed: <topic>" and the table of
// what the node says now, to paste into answer_hash.txt when the change is meant; and the control
// test (answer_hash_control in CMakeLists.txt) runs the node with one parameter changed
// (cloud_decimation:=2) and passes only when this gate fails on the cloud. The hashes hold for the
// SDK archive and the CPU they were recorded on (the SDK's image maths is not promised to be the
// same across CPUs): after a new SDK, record again from a commit that was checked against the old
// one.
//
//   DEPZ_ANSWER_ARGS="-p name:=value ..."    more ROS arguments for the node (the control's change)
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/camera_info.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <sensor_msgs/msg/point_cloud2.hpp>
#include <tf2_msgs/msg/tf_message.hpp>

#include "camera_node.hpp"
#include "probe.hpp"

namespace
{

using depz_test::kNamespace;
using depz_test::Probe;
using sensor_msgs::msg::CameraInfo;
using sensor_msgs::msg::Image;
using sensor_msgs::msg::PointCloud2;
using tf2_msgs::msg::TFMessage;

constexpr size_t kMessages = 30;
constexpr const char * kStaticTf = "/tf_static";

// FNV-1a, 64 bits, over every byte a message says: a detector of change, not a signature. The
// fields are named one by one, not taken from the serialized message: its padding bytes are
// whatever the memory held.
class Hash
{
public:
  void bytes(const void * data, size_t count)
  {
    for (size_t i = 0; i < count; i++) {
      value_ = (value_ ^ static_cast<const uint8_t *>(data)[i]) * 1099511628211ull;
    }
  }
  template<class T, class = std::enable_if_t<std::is_arithmetic_v<T>>>
  void add(T number) {bytes(&number, sizeof number);}
  void add(const std::string & text) {add(text.size()), bytes(text.data(), text.size());}
  template<class T, class = std::enable_if_t<std::is_arithmetic_v<T>>>
  void add(const std::vector<T> & numbers)
  {
    add(numbers.size()), bytes(numbers.data(), numbers.size() * sizeof(T));
  }
  template<class T, size_t N>
  void add(const std::array<T, N> & numbers) {bytes(numbers.data(), N * sizeof(T));}
  uint64_t value() const {return value_;}

private:
  uint64_t value_ = 14695981039346656037ull;
};

// the stamp is left out
void add(Hash & hash, const std_msgs::msg::Header & header) {hash.add(header.frame_id);}

void add(Hash & hash, const Image & m)
{
  add(hash, m.header);
  hash.add(m.height), hash.add(m.width), hash.add(m.encoding), hash.add(m.is_bigendian), hash.add(
    m.step), hash.add(m.data);
}

void add(Hash & hash, const CameraInfo & m)
{
  add(hash, m.header);
  hash.add(m.height), hash.add(m.width), hash.add(m.distortion_model), hash.add(m.d), hash.add(m.k),
  hash.add(m.r), hash.add(m.p);
  hash.add(m.binning_x), hash.add(m.binning_y);
  hash.add(m.roi.x_offset), hash.add(m.roi.y_offset), hash.add(m.roi.height), hash.add(m.roi.width),
  hash.add(m.roi.do_rectify);
}

void add(Hash & hash, const PointCloud2 & m)
{
  add(hash, m.header);
  hash.add(m.height), hash.add(m.width), hash.add(m.is_bigendian), hash.add(m.point_step), hash.add(
    m.row_step), hash.add(m.is_dense);
  for (const auto & field : m.fields) {
    hash.add(field.name), hash.add(field.offset), hash.add(field.datatype), hash.add(field.count);
  }
  hash.add(m.data);
}

void add(Hash & hash, const TFMessage & m)
{
  for (const auto & t : m.transforms) {
    add(hash, t.header);
    hash.add(t.child_frame_id);
    hash.add(t.transform.translation.x), hash.add(t.transform.translation.y), hash.add(
      t.transform.translation.z);
    hash.add(t.transform.rotation.x), hash.add(t.transform.rotation.y), hash.add(
      t.transform.rotation.z), hash.add(t.transform.rotation.w);
  }
}

// The first kMessages messages of one topic: the distinct things they said.
struct Answer
{
  std::set<uint64_t> distinct;
  size_t messages = 0;
  template<class M>
  void take(const M & message)
  {
    if (messages++ >= kMessages) {return;}
    Hash hash;
    add(hash, message);
    distinct.insert(hash.value());
  }
  size_t wanted(const std::string & topic) const {return topic == kStaticTf ? 1 : kMessages;}
  std::string line(const std::string & topic) const
  {
    Hash all;
    for (uint64_t one : distinct) {all.add(one);}
    char text[64];
    std::snprintf(
      text, sizeof text, "%zu %016" PRIx64,
      distinct.size(), static_cast<uint64_t>(all.value()));
    return topic + " " + text;
  }
};

template<class M>
void watch(
  Probe & probe, std::map<std::string, Answer> & answers, const std::string & topic,
  const rclcpp::QoS & qos = rclcpp::QoS(10))
{
  probe.listen<M>(topic, qos, [&answers, topic](const M & message) {answers[topic].take(message);});
}

std::vector<std::string> words(const char * text)
{
  std::istringstream in(text ? text : "");
  return {std::istream_iterator<std::string>(in), std::istream_iterator<std::string>()};
}

// What the node says on the recording now, one line per topic: "<topic> <distinct messages>
// <hash>".
std::vector<std::string> answers_now()
{
  depz_test::init_ros(std::getenv("DEPZ_ANSWER_ARGS") ? "72" : "71");  // the control its own
  // before the node: the node builds the raw eyes and the cloud for those who listen
  auto probe = std::make_shared<Probe>();
  std::map<std::string, Answer> answers;
  for (const char * topic : depz_test::kImageTopics) {
    watch<Image>(*probe, answers, kNamespace + "/" + topic);
  }
  for (const char * topic : depz_test::kInfoTopics) {
    watch<CameraInfo>(*probe, answers, kNamespace + "/" + topic);
  }
  watch<PointCloud2>(*probe, answers, kNamespace + "/points");
  watch<TFMessage>(*probe, answers, kStaticTf, rclcpp::QoS(100).transient_local());
  auto node =
    std::make_shared<depz_ros2::CameraNode>(
    depz_test::recording_node_options(
      words(
        std::getenv(
          "DEPZ_ANSWER_ARGS"))));
  rclcpp::executors::SingleThreadedExecutor executor;
  executor.add_node(node);
  executor.add_node(probe);
  const auto all_in = [&] {
      for (const auto &[topic, answer] : answers) {
        if (answer.messages < answer.wanted(topic)) {return false;}}
      return answers.size() == probe->types().size();
    };
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
  while (std::chrono::steady_clock::now() < deadline && !all_in()) {
    executor.spin_some();
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  std::vector<std::string> lines;
  for (const auto &[topic, answer] : answers) {
    lines.push_back(answer.line(topic));
  }
  executor.remove_node(node);
  node.reset();
  rclcpp::shutdown();
  return lines;
}

std::vector<std::string> recorded()
{
  std::vector<std::string> lines;
  std::ifstream file(std::filesystem::path(__FILE__).parent_path() / "answer_hash.txt");
  for (std::string line; std::getline(file, line); ) {
    if (!line.empty() && line[0] != '#') {lines.push_back(line);}}
  return lines;
}

// A busy computer makes the pipeline drop a frame, and the depth of the next one is then made from
// another history: one run in three may differ for that. A change in the plugin differs in every
// run, so the gate passes when any of three runs is the recorded answer.
TEST(AnswerHash, every_topic_says_what_it_said_when_it_was_recorded) {
  if (!std::filesystem::is_regular_file(depz_test::recording())) {
    GTEST_SKIP() << "no stereo recording: set DEPZ_TEST_RECORDING";
  }
  const std::vector<std::string> before = recorded();
  std::vector<std::string> now;
  for (int run = 0; run < 3 && now != before; run++) {
    now = answers_now();
  }
  if (now == before) {return;}
  std::map<std::string, std::string> then;  // topic -> its line
  for (const std::string & line : before) {
    then[line.substr(0, line.find(' '))] = line;
  }
  std::string table;
  for (const std::string & line : now) {
    const std::string topic = line.substr(0, line.find(' '));
    table += line + "\n";
    if (then[topic] != line) {
      ADD_FAILURE() << "answer changed: " << topic << "\n  was " << then[topic] << "\n  now " <<
        line;
    }
  }
  EXPECT_EQ(now.size(), before.size()) << "the topics differ from answer_hash.txt";
  std::printf(
    "What the node says now (answer_hash.txt, if the change is meant):\n%s",
    table.c_str());
}

}  // namespace
