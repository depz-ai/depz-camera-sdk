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

// The exposure parameters (exposure_parameters.hpp, README, Exposure).
//   on a camera of the test's own, with the limits of the SDK's automatic or without them: what
//   reaches it and what does not, what the parameters read afterwards, a refusal, a camera that
//   comes back with other settings, two cameras in one process
//   on the SDK's stand-in camera and the tiny recording: the node itself, through an unplug, and
//   the exposure and gain of each frame beside its images
#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <depz/depz.hpp>
#include <diagnostic_msgs/msg/diagnostic_array.hpp>
#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/image.hpp>

#include "camera_node.hpp"
#include "exposure_parameters.hpp"
#include "messages.hpp"
#include "probe.hpp"

namespace
{

using depz_ros2::ExposureParameters;
using diagnostic_msgs::msg::DiagnosticArray;
using sensor_msgs::msg::Image;
using Clock = std::chrono::steady_clock;
using Values = std::map<std::string, double>;

// What the test's camera holds and has been told.
struct Memory
{
  std::mutex mutex;
  Values values;
  std::vector<std::string> written;  // the names, in order
  std::set<std::string> refuses;
  bool steps = false;  // its automatic overwrites the exposure and gain set by hand

  double at(const std::string & name)
  {
    std::lock_guard<std::mutex> lock(mutex);
    return values.at(name);
  }
};

// A camera as the SDK shows one: with limits, its automatic exposure is the SDK's, the exposure
// limits read back as the camera's steps, and the exposure and gain are refused while it is on.
class TestCamera : public depz::FrameSource
{
public:
  explicit TestCamera(std::shared_ptr<Memory> memory)
  : memory_(std::move(memory)) {}
  void open(depz_source_info_t &) override {}
  bool grab(int32_t, depz_image_t &, int64_t &) override {return false;}
  bool lists_camera_controls() const override {return true;}
  std::vector<depz::Control> camera_controls() override
  {
    std::lock_guard<std::mutex> lock(memory_->mutex);
    std::vector<depz::Control> all;
    for (const auto & [name, value] : memory_->values) {
      auto c = depz::Control{};
      c.struct_size = sizeof c;
      std::snprintf(c.name, sizeof c.name, "%s", name.c_str());
      c.type = DEPZ_CONTROL_FLOAT;
      c.min = c.max = c.step = NAN;
      c.value = value;
      c.has_value = c.writable = 1;
      all.push_back(c);
    }
    return all;
  }
  bool has_camera_control_handle() const override {return true;}
  std::optional<double> camera_control_get(const std::string & name) override
  {
    std::lock_guard<std::mutex> lock(memory_->mutex);
    const auto at = memory_->values.find(name);
    return at == memory_->values.end() ? std::nullopt : std::optional<double>(at->second);
  }
  bool camera_control_set(const std::string & name, double value) override
  {
    std::lock_guard<std::mutex> lock(memory_->mutex);
    Values & v = memory_->values;
    const bool manual = v.at("auto_exposure") == 1.0;
    if (!v.count(name) || memory_->refuses.count(name)) {return false;}
    if ((name == "exposure" || name == "exposure_ms" || name == "gain") && !manual) {return false;}
    if (name == "gain_min" && value > v.at("gain_max")) {return false;}
    if (name == "gain_max" && value < v.at("gain_min")) {return false;}
    const bool limit = name == "exposure_max_ms" || name == "exposure_min_ms";
    v[name] = limit && value == 10.0 ? 9.97 : name == "exposure_max_ms" && value == 80.0 ? 59.84 :
      name == "exposure_ms" && value == 5.0 ? 4.99 : value;
    if (name == "auto_exposure" && value != 1.0 && memory_->steps) {
      v["exposure"] = 9984;
      v["gain"] = 7;
    }
    memory_->written.push_back(name);
    return true;
  }

private:
  std::shared_ptr<Memory> memory_;
};

std::shared_ptr<Memory> new_memory(bool limits)
{
  auto m = std::make_shared<Memory>();
  m->values = {{"auto_exposure", 3}, {"exposure", 312}, {"gain", 32}, {"white_balance_auto", 1},
    {"power_line_frequency", 2}};
  if (limits) {
    m->values.insert(
      {{"exposure_ms", 9.97}, {"exposure_min_ms", 0.04}, {"exposure_max_ms", 29.92},
        {"gain_min", 0}, {"gain_max", 62}, {"exposure_priority", 0}, {"exposure_lock", 0}});
  }
  return m;
}

class Exposure : public testing::Test
{
protected:
  // A node with the exposure parameters alone, and the cameras it is given.
  struct Rig
  {
    Rig(
      const std::string & name, const std::vector<rclcpp::Parameter> & given, bool camera = true,
      bool moves = false)
    : node(std::make_shared<rclcpp::Node>(
          name, rclcpp::NodeOptions().parameter_overrides(given))),
      parameters(std::make_unique<ExposureParameters>(*node, camera, moves)) {}
    std::shared_ptr<Memory> plug(std::shared_ptr<Memory> memory)
    {
      source = std::make_shared<depz::Source>(
        depz::make_source(context, std::make_unique<TestCamera>(memory)));
      source->open();
      parameters->attach(source);
      return memory;
    }
    // A parameter call, and what the node does once it is over.
    rcl_interfaces::msg::SetParametersResult set(const std::vector<rclcpp::Parameter> & p)
    {
      const auto result = node->set_parameters_atomically(p);
      for (int i = 0; i < 20; i++) {
        rclcpp::spin_some(node);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
      }
      return result;
    }
    double number(const std::string & name) const
    {
      const rclcpp::Parameter p = node->get_parameter(name);
      return p.get_type() == rclcpp::ParameterType::PARAMETER_INTEGER ?
             static_cast<double>(p.as_int()) : p.as_double();
    }
    bool flag(const std::string & name) const {return node->get_parameter(name).as_bool();}

    depz::Context context = depz::Context::create();
    std::shared_ptr<rclcpp::Node> node;
    std::unique_ptr<ExposureParameters> parameters;
    std::shared_ptr<depz::Source> source;
  };

  static void SetUpTestSuite()
  {
    setenv("DEPZ_TEST_NO_DEVICES", "1", 1);  // a plugged-in camera changes nothing
    depz_test::init_ros("83");
  }
  static void TearDownTestSuite() {rclcpp::shutdown();}
};

TEST_F(Exposure, what_was_set_is_written_and_the_rest_is_read) {
  Rig rig("written", {{"exposure_max_ms", 10}, {"exposure_priority", "low_blur"}});
  const auto camera = rig.plug(new_memory(true));
  EXPECT_EQ(camera->written, (std::vector<std::string>{"exposure_max_ms", "exposure_priority"}));
  EXPECT_EQ(camera->at("exposure_priority"), 1);
  EXPECT_DOUBLE_EQ(rig.number("exposure_max_ms"), 9.97) << "not the camera's step";
  EXPECT_EQ(rig.number("power_line_frequency"), 60) << "not what the camera has";
  EXPECT_EQ(rig.number("gain_max"), 62);
  EXPECT_EQ(rig.number("exposure_ms"), 0) << "the automatic's while it is on";
  EXPECT_EQ(rig.number("gain"), -1);
}

TEST_F(Exposure, a_running_node_takes_a_change) {
  Rig rig("running", {});
  const auto camera = rig.plug(new_memory(true));
  EXPECT_TRUE(camera->written.empty()) << "nobody set anything";
  EXPECT_TRUE(rig.set({{"exposure_max_ms", 10.0}}).successful);
  EXPECT_DOUBLE_EQ(rig.number("exposure_max_ms"), 9.97);
  EXPECT_TRUE(rig.set({{"white_balance_lock", true}, {"power_line_frequency", 50}}).successful);
  EXPECT_EQ(camera->at("white_balance_auto"), 0);
  EXPECT_EQ(camera->at("power_line_frequency"), 1);
  EXPECT_TRUE(
    rig.set({{"gain", 20}, {"exposure_ms", 5.0}, {"auto_exposure", false}}).successful);
  EXPECT_EQ(camera->at("auto_exposure"), 1);
  EXPECT_DOUBLE_EQ(camera->at("exposure_ms"), 4.99);
  EXPECT_EQ(camera->at("gain"), 20);
  EXPECT_DOUBLE_EQ(rig.number("exposure_ms"), 4.99);
  // another mains has other steps: the exposure is written again
  camera->written.clear();
  EXPECT_TRUE(rig.set({{"power_line_frequency", 60}}).successful);
  EXPECT_EQ(
    camera->written, (std::vector<std::string>{"power_line_frequency", "exposure_ms"}));
  EXPECT_TRUE(rig.set({{"auto_exposure", true}}).successful);
  EXPECT_EQ(rig.number("exposure_ms"), 0);
}

// The README's table of modes (Exposure): each as it is written there, one after the other on a
// running node.
TEST_F(Exposure, the_modes_of_the_viewer) {
  Rig rig("modes", {});
  const auto camera = rig.plug(new_memory(true));
  const auto limits = [&] {
      return std::vector<double>{camera->at("auto_exposure"), camera->at("exposure_priority"),
      camera->at("exposure_min_ms"), camera->at("exposure_max_ms")};
    };
  const rclcpp::Parameter automatic("auto_exposure", true), quiet("exposure_priority", "low_noise"),
  sharp("exposure_priority", "low_blur"), no_min("exposure_min_ms", 0.0);
  ASSERT_TRUE(rig.set({automatic, sharp, no_min, {"exposure_max_ms", 10.0}}).successful);
  EXPECT_EQ(limits(), (std::vector<double>{3, 1, 0, 9.97}));
  ASSERT_TRUE(rig.set({automatic, quiet, no_min, {"exposure_max_ms", 80.0}}).successful);
  EXPECT_EQ(limits(), (std::vector<double>{3, 0, 0, 59.84})) << "low light";
  // locked exposure, from manual: the limits are there before the automatic goes on
  ASSERT_TRUE(rig.set({{"auto_exposure", false}, {"exposure_ms", 5.0}}).successful);
  camera->written.clear();
  ASSERT_TRUE(
    rig.set({automatic, {"exposure_min_ms", 10.0}, {"exposure_max_ms", 10.0}}).successful);
  EXPECT_EQ(limits(), (std::vector<double>{3, 0, 9.97, 9.97}));
  EXPECT_EQ(camera->written.back(), "auto_exposure");
  EXPECT_DOUBLE_EQ(rig.number("exposure_min_ms"), rig.number("exposure_max_ms"));
  ASSERT_TRUE(rig.set({automatic, quiet, no_min, {"exposure_max_ms", 0.0}}).successful);
  EXPECT_EQ(limits(), (std::vector<double>{3, 0, 0, 0})) << "less noise: no limit";
}

// gain_min = gain_max. The SDK looks at every single write, so the order matters.
TEST_F(Exposure, a_locked_gain_moves_in_one_call) {
  Rig rig("gain", {{"gain_min", 30}, {"gain_max", 30}});
  const auto camera = rig.plug(new_memory(true));
  const auto gains = [&] {
      return std::vector<double>{camera->at("gain_min"), camera->at("gain_max")};
    };
  EXPECT_EQ(gains(), (std::vector<double>{30, 30}));
  for (const int gain : {50, 10, 62, 0}) {
    const auto moved = rig.set({{"gain_max", gain}, {"gain_min", gain}});
    ASSERT_TRUE(moved.successful) << gain << ": " << moved.reason;
    EXPECT_EQ(gains(), (std::vector<double>(2, gain)));
    EXPECT_EQ(rig.number("gain_min"), gain);
  }
  ASSERT_TRUE(rig.set({{"gain_max", 20}, {"gain_min", 20}}).successful);
  EXPECT_FALSE(rig.set({{"gain_min", 21}}).successful) << "above gain_max";
  EXPECT_FALSE(rig.set({{"gain_max", 19}}).successful) << "below gain_min";
  // refused after the gain was written: the lock is put back, up and down
  camera->refuses = {"exposure_priority"};
  for (const int gain : {50, 10}) {
    EXPECT_FALSE(
      rig.set({{"gain_min", gain}, {"gain_max", gain}, {"exposure_priority", "low_blur"}})
      .successful);
    EXPECT_EQ(gains(), (std::vector<double>{20, 20})) << gain;
  }
  // away: what contradicts itself is refused here, no camera does
  rig.source.reset();
  EXPECT_FALSE(rig.set({{"gain_min", 40}, {"gain_max", 30}}).successful);
  EXPECT_TRUE(rig.set({{"gain_min", 40}, {"gain_max", 40}}).successful);
  const auto back = rig.plug(new_memory(true));
  EXPECT_EQ(back->at("gain_min"), 40);
  EXPECT_EQ(back->at("gain_max"), 40);
  EXPECT_THROW(Rig("gains_crossed", {{"gain_min", 40}, {"gain_max", 30}}), std::runtime_error);
}

// slam:=true: the SDK's set for motion, but for what was given; nothing beside a manual exposure
TEST_F(Exposure, a_camera_that_moves_gets_short_exposures) {
  const auto set = [](const char * name) {
      for (const auto & [control, value] : depz::EXPOSURE_LOW_BLUR) {
        if (control == name) {return std::stod(value.json());}
      }
      throw std::runtime_error(name);
    };
  Rig all("moves", {}, true, true);
  auto camera = new_memory(true);
  camera->values["auto_exposure"] = 1;  // as another program left it
  all.plug(camera);
  for (const char * name :
    {"auto_exposure", "exposure_min_ms", "gain_min", "gain_max", "exposure_priority"})
  {
    EXPECT_EQ(camera->at(name), set(name)) << name;
  }
  EXPECT_EQ(set("exposure_max_ms"), 10);
  EXPECT_DOUBLE_EQ(camera->at("exposure_max_ms"), 9.97);
  ASSERT_TRUE(all.set({{"exposure_priority", "low_noise"}}).successful) << "still the user's";

  Rig shorter("moves_5", {{"exposure_max_ms", 5.0}}, true, true);
  camera = shorter.plug(new_memory(true));
  EXPECT_EQ(camera->at("exposure_max_ms"), 5);
  EXPECT_EQ(camera->at("exposure_priority"), 1);

  Rig manual("moves_manual", {{"auto_exposure", false}, {"gain", 20}}, true, true);
  camera = manual.plug(new_memory(true));
  EXPECT_EQ(camera->written, (std::vector<std::string>{"auto_exposure", "gain"}));

  Rig recording("moves_recording", {}, false, true);
  EXPECT_EQ(recording.number("exposure_max_ms"), 0);
}

TEST_F(Exposure, a_refused_value_changes_nothing_and_says_why) {
  Rig rig("refused", {});
  const auto camera = rig.plug(new_memory(true));
  auto result = rig.set({{"exposure_ms", 5.0}});
  EXPECT_FALSE(result.successful);
  EXPECT_NE(result.reason.find("auto_exposure"), std::string::npos) << result.reason;
  EXPECT_FALSE(rig.set({{"power_line_frequency", 40}}).successful);
  EXPECT_FALSE(rig.set({{"exposure_priority", "best"}}).successful);
  EXPECT_FALSE(rig.set({{"exposure_max_ms", 81}}).successful);
  EXPECT_FALSE(rig.set({{"exposure_max_ms", "10"}}).successful);
  EXPECT_TRUE(camera->written.empty());
  // the camera refuses the last of three: the two before it go back
  camera->refuses = {"gain"};
  result = rig.set({{"auto_exposure", false}, {"exposure_ms", 5.0}, {"gain", 20}});
  EXPECT_FALSE(result.successful);
  EXPECT_NE(result.reason.find("gain"), std::string::npos) << result.reason;
  EXPECT_EQ(camera->at("auto_exposure"), 3);
  EXPECT_EQ(camera->at("exposure_ms"), 9.97);
  EXPECT_TRUE(rig.flag("auto_exposure"));
  EXPECT_EQ(rig.number("exposure_ms"), 0);
}

// The camera's automatic overwrites the exposure and gain set by hand: the switch back alone would
// leave its last ones.
TEST_F(Exposure, a_refused_switch_to_automatic_gives_the_manual_exposure_back) {
  Rig rig("refused_auto", {{"auto_exposure", false}, {"exposure_ms", 5.0}, {"gain", 20}});
  const auto camera = rig.plug(new_memory(true));
  camera->values["exposure"] = 150;
  camera->steps = true;
  camera->refuses = {"exposure_lock"};
  EXPECT_FALSE(rig.set({{"auto_exposure", true}, {"exposure_lock", true}}).successful);
  EXPECT_EQ(camera->at("auto_exposure"), 1);
  EXPECT_EQ(camera->at("exposure"), 150);
  EXPECT_EQ(camera->at("gain"), 20);
}

TEST_F(Exposure, a_camera_that_comes_back_gets_the_settings_again) {
  Rig rig("back", {{"exposure_max_ms", 10}});
  rig.plug(new_memory(true));
  ASSERT_TRUE(rig.set({{"exposure_priority", "low_blur"}}).successful);
  rig.source.reset();
  // while it is away a setting is kept for it, and a wrong one refused
  EXPECT_TRUE(rig.set({{"gain_max", 40}}).successful);
  EXPECT_FALSE(rig.set({{"gain", 20}}).successful);
  const auto camera = rig.plug(new_memory(true));
  EXPECT_DOUBLE_EQ(camera->at("exposure_max_ms"), 9.97);
  EXPECT_EQ(camera->at("exposure_priority"), 1);
  EXPECT_EQ(camera->at("gain_max"), 40);
  EXPECT_EQ(camera->written.size(), 3u) << "more was written than was set";
}

// Written also where the camera reads it already, left by the session before: the SDK then lets the
// automatic find the present colours first.
TEST_F(Exposure, a_colour_lock_is_written_at_every_connect) {
  Rig rig("colours", {{"white_balance_lock", true}});
  for (int life = 0; life < 2; life++) {
    auto camera = new_memory(true);
    camera->values["white_balance_auto"] = 0;
    rig.plug(camera);
    EXPECT_EQ(camera->written, (std::vector<std::string>{"white_balance_auto"}));
    EXPECT_EQ(camera->at("white_balance_auto"), 0);
    EXPECT_TRUE(rig.flag("white_balance_lock"));
    rig.source.reset();
  }
}

TEST_F(Exposure, a_lock_holds_the_same_exposure_after_an_unplug) {
  Rig rig("lock", {});
  auto camera = new_memory(true);
  camera->values["exposure"] = 48, camera->values["gain"] = 17;
  rig.plug(camera);
  ASSERT_TRUE(rig.set({{"exposure_lock", true}}).successful);
  rig.source.reset();
  camera = rig.plug(new_memory(true));  // it wakes up with 312 and 32
  EXPECT_EQ(camera->at("exposure"), 48);
  EXPECT_EQ(camera->at("gain"), 17);
  EXPECT_EQ(camera->at("auto_exposure"), 3);
  EXPECT_EQ(camera->at("exposure_lock"), 1);
  EXPECT_EQ(camera->written.back(), "exposure_lock");
}

TEST_F(Exposure, without_the_sdks_automatic_the_limits_are_skipped) {
  Rig rig("no_limits", {{"exposure_max_ms", 10}, {"power_line_frequency", 50}});
  const auto camera = rig.plug(new_memory(false));
  EXPECT_EQ(camera->written, (std::vector<std::string>{"power_line_frequency"}));
  EXPECT_EQ(rig.number("exposure_max_ms"), 0) << "a limit that is not in force";
  const auto result = rig.set({{"exposure_priority", "low_blur"}});
  EXPECT_FALSE(result.successful);
  EXPECT_NE(result.reason.find("automatic"), std::string::npos) << result.reason;
  EXPECT_TRUE(rig.set({{"exposure_priority", "low_noise"}}).successful) << "the default";
  EXPECT_FALSE(rig.set({{"auto_exposure", false}, {"exposure_ms", 5.0}}).successful);
  EXPECT_EQ(camera->at("auto_exposure"), 3);
  EXPECT_TRUE(rig.set({{"auto_exposure", false}, {"gain", 20}}).successful);
  EXPECT_EQ(camera->at("gain"), 20);
}

TEST_F(Exposure, limits_do_not_switch_a_manual_camera_to_automatic) {
  Rig rig("manual", {{"exposure_max_ms", 10}});
  auto camera = new_memory(true);
  camera->values["auto_exposure"] = 1;
  rig.plug(camera);
  EXPECT_EQ(camera->at("auto_exposure"), 1);
  EXPECT_FALSE(rig.flag("auto_exposure")) << "the parameter hides that the camera is in manual";
  EXPECT_DOUBLE_EQ(rig.number("exposure_ms"), 9.97);
  EXPECT_EQ(rig.number("gain"), 32);
}

TEST_F(Exposure, two_cameras_have_settings_of_their_own) {
  Rig first("first", {}), second("second", {});
  const auto a = first.plug(new_memory(true)), b = second.plug(new_memory(true));
  ASSERT_TRUE(first.set({{"exposure_max_ms", 10.0}}).successful);
  EXPECT_DOUBLE_EQ(a->at("exposure_max_ms"), 9.97);
  EXPECT_TRUE(b->written.empty());
  EXPECT_DOUBLE_EQ(second.number("exposure_max_ms"), 29.92);
}

TEST_F(Exposure, contradicting_settings_stop_the_node_and_a_recording_has_none) {
  EXPECT_THROW(Rig("both", {{"exposure_ms", 5.0}}), std::runtime_error);
  Rig rig("recording", {{"exposure_max_ms", 10.0}}, false);
  EXPECT_EQ(rig.number("exposure_max_ms"), 0);
  EXPECT_FALSE(rig.set({{"exposure_max_ms", 10.0}}).successful);
}

// The node itself.
class ExposureNode : public Exposure
{
protected:
  void SetUp() override
  {
    if (!std::filesystem::is_regular_file(depz_test::recording())) {
      GTEST_SKIP() << "no stereo recording: set DEPZ_TEST_RECORDING";
    }
    folder_ = std::filesystem::temp_directory_path() /
      ("depz_exposure_" + std::to_string(getpid()));
    std::filesystem::create_directories(folder_);
    // the SDK keeps a note there while its automatic runs
    setenv("XDG_CACHE_HOME", folder_.c_str(), 1);
  }
  void TearDown() override
  {
    unsetenv("DEPZ_TEST_STAND_IN_CAMERA");
    std::error_code ignored;
    if (!folder_.empty()) {std::filesystem::remove_all(folder_, ignored);}
  }

  // The stand-in camera, which stops after a second. Each `life` is a camera with its factory
  // settings: its memory goes with the text of its file.
  // sdk_exposure: the SDK runs its automatic exposure.
  void plug_stand_in(int life, bool sdk_exposure = false)
  {
    const std::filesystem::path file = folder_ / "stand_in.json", next = folder_ / "next.json";
    std::ofstream(next) << "{\"recording\": \"" << depz_test::recording().string() <<
      "\", \"life\": " << life << ", \"sdk_exposure\": " << (sdk_exposure ? "true" : "false") <<
      ", \"failures\": {\"unplug_after_frames\": 30}}\n";
    std::filesystem::rename(next, file);
    setenv("DEPZ_TEST_STAND_IN_CAMERA", file.c_str(), 1);
  }

  template<class Done>
  static bool spin_until(rclcpp::Executor & executor, double seconds, Done done)
  {
    const Clock::time_point until = Clock::now() +
      std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(seconds));
    while (!done()) {
      if (Clock::now() > until) {return false;}
      executor.spin_some();
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return true;
  }

  static std::map<std::string, std::string> values(const DiagnosticArray & message)
  {
    std::map<std::string, std::string> v;
    for (const auto & pair : message.status.at(0).values) {v[pair.key] = pair.value;}
    return v;
  }

  std::filesystem::path folder_;
};

TEST_F(ExposureNode, manual_settings_survive_an_unplug_and_are_beside_the_images) {
  plug_stand_in(1, true);
  const auto node = std::make_shared<depz_ros2::CameraNode>(
    depz_test::node_options(
      depz_test::kNamespace, {{"reconnect_period_s", 0.3}, {"auto_exposure", false},
        {"exposure_ms", 5.0}, {"gain", 20}}));
  const auto probe = std::make_shared<depz_test::Probe>();
  std::set<int64_t> images;
  int64_t stamp = 0;       // of the last metadata
  double exposure_ms = 0;  // the exposure in it: the camera's own, not the parameter
  probe->listen<Image>(
    depz_test::kNamespace + "/left/image_rect", rclcpp::QoS(100), [&](const Image & m) {
      images.insert(rclcpp::Time(m.header.stamp).nanoseconds());
    });
  probe->listen<DiagnosticArray>(
    depz_test::kNamespace + "/metadata", rclcpp::QoS(100), [&](const DiagnosticArray & m) {
      stamp = rclcpp::Time(m.header.stamp).nanoseconds();
      exposure_ms = std::stod(values(m).at("exposure_ms"));
    });
  int reconnects = 0;
  probe->listen<DiagnosticArray>(
    "/diagnostics", rclcpp::QoS(100), [&](const DiagnosticArray & m) {
      const auto v = values(m);
      if (v.count("reconnects")) {reconnects = std::stoi(v.at("reconnects"));}
    });
  rclcpp::executors::SingleThreadedExecutor executor;
  executor.add_node(node);
  executor.add_node(probe);
  const auto five_ms = [&] {return std::abs(exposure_ms - 4.99) < 0.02;};
  ASSERT_TRUE(spin_until(executor, 30, five_ms)) << exposure_ms;
  ASSERT_TRUE(node->set_parameter({"gain", 25}).successful);
  plug_stand_in(2, true);  // what comes back after the next unplug is another life of the camera
  ASSERT_TRUE(spin_until(executor, 30, [&] {return reconnects >= 1;})) << "it did not come back";
  exposure_ms = 0;
  EXPECT_TRUE(spin_until(executor, 30, five_ms)) << exposure_ms;
  // read from the camera again when it came back: it woke up in automatic, with gain 32
  EXPECT_FALSE(node->get_parameter("auto_exposure").as_bool());
  EXPECT_DOUBLE_EQ(node->get_parameter("exposure_ms").as_double(), 4.99);
  EXPECT_EQ(node->get_parameter("gain").as_int(), 25);
  // a frame's metadata has the stamp of its image
  const int64_t one = stamp;
  EXPECT_TRUE(spin_until(executor, 5, [&] {return images.count(one) > 0;}));
  executor.remove_node(node);
}

TEST_F(ExposureNode, the_automatics_limits_are_in_force_again_after_an_unplug) {
  plug_stand_in(3, true);
  const auto node = std::make_shared<depz_ros2::CameraNode>(
    depz_test::node_options(
      depz_test::kNamespace, {{"reconnect_period_s", 0.3}, {"exposure_priority", "low_blur"},
        {"exposure_max_ms", 10}}));
  const auto probe = std::make_shared<depz_test::Probe>();
  double exposure_ms = 0;  // of the last frame whose gain is known: the SDK chose both
  probe->listen<DiagnosticArray>(
    depz_test::kNamespace + "/metadata", rclcpp::QoS(100), [&](const DiagnosticArray & m) {
      const auto v = values(m);
      if (v.count("gain")) {exposure_ms = std::stod(v.at("exposure_ms"));}
    });
  int reconnects = 0;
  probe->listen<DiagnosticArray>(
    "/diagnostics", rclcpp::QoS(100), [&](const DiagnosticArray & m) {
      const auto v = values(m);
      if (v.count("reconnects")) {reconnects = std::stoi(v.at("reconnects"));}
    });
  rclcpp::executors::SingleThreadedExecutor executor;
  executor.add_node(node);
  executor.add_node(probe);
  const auto longest = [&] {return node->get_parameter("exposure_max_ms").as_double();};
  // the first frames have the exposure the camera had
  const auto within = [&](double ms) {return exposure_ms > 0 && exposure_ms < ms;};
  ASSERT_TRUE(spin_until(executor, 30, [&] {return within(9.98);})) << exposure_ms;
  EXPECT_DOUBLE_EQ(longest(), 9.97);
  EXPECT_FALSE(node->set_parameter({"gain", 20}).successful) << "the automatic has the gain";
  ASSERT_TRUE(node->set_parameter({"exposure_max_ms", 5.0}).successful);
  EXPECT_TRUE(spin_until(executor, 5, [&] {return longest() == 4.99;})) << longest();
  plug_stand_in(4, true);
  ASSERT_TRUE(spin_until(executor, 30, [&] {return reconnects >= 1;})) << "it did not come back";
  exposure_ms = 0;
  EXPECT_TRUE(spin_until(executor, 30, [&] {return within(5.0);})) << exposure_ms;
  EXPECT_DOUBLE_EQ(longest(), 4.99);
  EXPECT_EQ(node->get_parameter("exposure_priority").as_string(), "low_blur");
  executor.remove_node(node);
}

// The SDK's own turn of a captured pair whose first row is white: the white line is where
// first_row_at says.
TEST(RowOrder, the_first_captured_row_is_where_it_says) {
  constexpr int kEye = 32, kRows = 16;
  std::vector<uint8_t> yuyv(2 * kEye * kRows * 2, 128);
  for (int i = 0; i < 2 * kEye * kRows; i++) {
    yuyv[2 * i] = i < 2 * kEye ? 235 : 16;
  }
  for (const std::array<int32_t, 2> turns : {std::array<int32_t, 2>{0, 0}, {90, -90}, {-90, 90},
      {90, 90}, {-90, -90}})
  {
    const depz::Frame frame = depz::decode_bgr(
      yuyv.data(), yuyv.size(), "YUYV", 2 * kEye, kRows, turns, false, true);
    const depz_image_t image = frame.image(DEPZ_IMAGE_RAW);
    const int width = image.width / 2, height = image.height;
    ASSERT_EQ(width, turns[0] == 0 ? kEye : kRows);
    const auto white = [&](int eye, int u, int v) {
        const auto * row = static_cast<const uint8_t *>(image.data) + v * image.stride_bytes;
        return row[3 * (eye * width + u)] > 128;
      };
    for (int eye = 0; eye < 2; eye++) {
      const std::string at = depz_ros2::first_row_at(turns[eye]);
      EXPECT_EQ(white(eye, width / 2, 0), at == "top") << turns[eye];
      EXPECT_EQ(white(eye, 0, height / 2), at == "left") << turns[eye];
      EXPECT_EQ(white(eye, width - 1, height / 2), at == "right") << turns[eye];
    }
  }
}

// The row times of a frame, by the recording or the stand-in camera `file` gives.
class RowTimes : public ExposureNode
{
protected:
  std::map<std::string, std::string> metadata_of(const rclcpp::NodeOptions & options)
  {
    const auto node = std::make_shared<depz_ros2::CameraNode>(options);
    const auto probe = std::make_shared<depz_test::Probe>();
    const std::string topic = depz_test::kNamespace + "/metadata";
    probe->listen<DiagnosticArray>(topic);
    rclcpp::executors::SingleThreadedExecutor executor;
    executor.add_node(node);
    executor.add_node(probe);
    const bool heard = spin_until(executor, 30, [&] {return probe->heard_all();});
    executor.remove_node(node);
    if (!heard) {return {};}
    return values(*probe->latest<DiagnosticArray>(topic));
  }
  std::map<std::string, std::string> metadata_of_recording(const char * name)
  {
    const auto file = depz_test::recording().parent_path() / name;
    if (!std::filesystem::is_regular_file(file)) {return {};}
    return metadata_of(
      depz_test::node_options(depz_test::kNamespace, {{"recording", file.string()}}));
  }
  // The first and the last captured row lie as far before the stamp as after it (a camera the SDK
  // times; the times of the test recordings are made up).
  static void expect_symmetric(const std::map<std::string, std::string> & v)
  {
    const double half_ms = (std::stod(v.at("rows")) - 1) * std::stod(v.at("row_time_us")) / 2e3;
    EXPECT_GT(half_ms, 0.0);
    EXPECT_NEAR(std::stod(v.at("first_row_offset_ms")), -half_ms, 0.002);
  }
};

TEST_F(RowTimes, an_upright_camera) {
  const auto v = metadata_of(depz_test::recording_node_options());
  ASSERT_TRUE(v.count("rows"));
  EXPECT_EQ(v.at("rows_are"), "rows");
  EXPECT_EQ(v.at("left_first_row_at"), "top");
  EXPECT_EQ(v.at("right_first_row_at"), "top");
  EXPECT_EQ(v.at("time_source"), "device_clock");
  EXPECT_GT(std::stod(v.at("timestamp_uncertainty_ms")), 0.0);
}

TEST_F(RowTimes, a_varius_v_by_its_firmware) {
  const auto two = metadata_of_recording("tiny_varius_v.mkv");
  const auto three = metadata_of_recording("tiny_varius_v_f3.mkv");
  if (two.empty() || three.empty()) {GTEST_SKIP() << "no recordings of a Varius V";}
  for (const auto & v : {two, three}) {
    EXPECT_EQ(v.at("rows_are"), "columns");
  }
  // firmware 3 turns the sensor of the right half: that eye's rows run the other way
  EXPECT_NE(two.at("left_first_row_at"), two.at("right_first_row_at"));
  EXPECT_EQ(three.at("left_first_row_at"), three.at("right_first_row_at"));
}

TEST_F(RowTimes, a_camera_timed_by_arrival_and_no_gain_while_it_is_not_known) {
  plug_stand_in(5);  // the stand-in's frames are timed by their arrival
  const auto v = metadata_of(depz_test::node_options(depz_test::kNamespace, {}));
  ASSERT_TRUE(v.count("exposure_ms"));
  EXPECT_EQ(v.at("time_source"), "arrival");
  EXPECT_EQ(v.at("rows"), "36");
  expect_symmetric(v);
  EXPECT_EQ(v.at("rows_are"), "rows");
  EXPECT_EQ(v.at("left_first_row_at"), "top");
  EXPECT_FALSE(v.count("gain"));
}

TEST_F(RowTimes, the_cameras_clock_is_a_parameter) {
  for (const bool on : {true, false}) {
    rclcpp::NodeOptions options;
    if (!on) {options.parameter_overrides({{"camera_clock", false}});}
    rclcpp::Node node("camera", options);
    EXPECT_EQ(depz_ros2::read_config(node).camera_clock, on);
  }
  plug_stand_in(6);
  const auto v = metadata_of(
    depz_test::node_options(depz_test::kNamespace, {{"camera_clock", false}}));
  ASSERT_TRUE(v.count("time_source"));
  EXPECT_EQ(v.at("time_source"), "arrival");
}

TEST_F(ExposureNode, a_recording_gives_the_exposure_of_its_frames) {
  const auto node = std::make_shared<depz_ros2::CameraNode>(depz_test::recording_node_options());
  const auto probe = std::make_shared<depz_test::Probe>();
  const std::string topic = depz_test::kNamespace + "/metadata";
  probe->listen<DiagnosticArray>(topic);
  rclcpp::executors::SingleThreadedExecutor executor;
  executor.add_node(node);
  executor.add_node(probe);
  ASSERT_TRUE(spin_until(executor, 30, [&] {return probe->heard_all();}));
  const auto message = probe->latest<DiagnosticArray>(topic);
  EXPECT_EQ(message->header.frame_id, "depz_left_optical_frame");
  const auto v = values(*message);
  EXPECT_GT(std::stod(v.at("exposure_ms")), 0.0);
  EXPECT_FALSE(v.count("gain")) << "a gain the recording does not have";
  executor.remove_node(node);
}

}  // namespace
