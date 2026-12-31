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

#include "exposure_parameters.hpp"

#include <algorithm>
#include <chrono>
#include <iterator>
#include <stdexcept>

namespace depz_ros2
{
namespace
{

// The SDK's camera controls and their values (depz/base/controls.h, contracts/auto-exposure).
constexpr double kManual = 1.0, kAutomatic = 3.0;
const char * const kPriorities[] = {"low_noise", "low_blur"};

struct Row
{
  const char * parameter;
  const char * control;
  bool of_sdk;  // the SDK lists it only where it runs the automatic exposure itself
};

// In the order they are written: the mains frequency first, the exposures' steps follow it; the
// switch before the exposure and gain it gates; the lock when all the rest is in force.
constexpr Row kRows[] = {
  {"power_line_frequency", "power_line_frequency", false},
  {"white_balance_lock", "white_balance_auto", false},
  {"exposure_min_ms", "exposure_min_ms", true},
  {"exposure_max_ms", "exposure_max_ms", true},
  {"gain_min", "gain_min", true},
  {"gain_max", "gain_max", true},
  {"exposure_priority", "exposure_priority", true},
  {"auto_exposure", "auto_exposure", false},
  {"exposure_ms", "exposure_ms", true},
  {"gain", "gain", false},
  {"exposure_lock", "exposure_lock", true},
};

const Row * row_of(const std::string & parameter)
{
  const auto at = std::find_if(
    std::begin(kRows), std::end(kRows), [&](const Row & r) {return parameter == r.parameter;});
  return at == std::end(kRows) ? nullptr : &*at;
}

std::optional<double> read(const depz::Source & camera, const char * control)
{
  const depz::Control c = camera.camera_control(control);
  return c.has_value ? std::optional<double>(c.value) : std::nullopt;
}

// The rows of these settings in the order to write them: that of kRows, but the gain's upper limit
// before a lower one above it. The SDK refuses gain_min above gain_max at every single write.
std::vector<const Row *> in_order(
  const depz::Source & camera, const std::map<std::string, double> & settings)
{
  std::vector<const Row *> rows;
  for (const Row & row : kRows) {
    if (settings.count(row.parameter)) {rows.push_back(&row);}
  }
  const auto least = std::find(rows.begin(), rows.end(), row_of("gain_min"));
  if (least != rows.end() && settings.count("gain_max") &&
    settings.at("gain_min") > read(camera, "gain_max").value_or(settings.at("gain_min")))
  {
    std::iter_swap(least, least + 1);
  }
  return rows;
}

void check_gains(const std::map<std::string, double> & settings)
{
  const auto least = settings.find("gain_min"), most = settings.find("gain_max");
  if (least != settings.end() && most != settings.end() && least->second > most->second) {
    throw std::runtime_error("gain_min is above gain_max");
  }
}

// exposure_ms and gain, which only a manual exposure has.
bool is_manual(const std::string & parameter)
{
  return parameter == "exposure_ms" || parameter == "gain";
}

// A parameter's value for the camera; none for exposure_ms 0 and gain -1, "as the camera has it".
// Throws std::runtime_error, in words, for a value it cannot be.
std::optional<double> to_control(const rclcpp::Parameter & p)
{
  const std::string & name = p.get_name();
  if (name == "exposure_priority") {
    const auto at = std::find(std::begin(kPriorities), std::end(kPriorities), p.as_string());
    if (at == std::end(kPriorities)) {
      throw std::runtime_error("exposure_priority is low_noise or low_blur");
    }
    return static_cast<double>(at - std::begin(kPriorities));
  }
  if (name == "auto_exposure") {return p.as_bool() ? kAutomatic : kManual;}
  if (name == "white_balance_lock") {return p.as_bool() ? 0.0 : 1.0;}
  if (name == "exposure_lock") {return p.as_bool() ? 1.0 : 0.0;}
  if (name == "power_line_frequency") {
    const int64_t hz = p.as_int();
    if (hz != 0 && hz != 50 && hz != 60) {
      throw std::runtime_error("power_line_frequency is 50 or 60 (Hz), or 0 (off)");
    }
    return hz == 0 ? 0.0 : hz == 50 ? 1.0 : 2.0;
  }
  if (name == "gain" || name == "gain_min" || name == "gain_max") {
    const double value = static_cast<double>(p.as_int());
    return value < 0 ? std::nullopt : std::optional<double>(value);
  }
  // the times: 10 as well as 10.0
  const bool whole = p.get_type() == rclcpp::ParameterType::PARAMETER_INTEGER;
  if (!whole && p.get_type() != rclcpp::ParameterType::PARAMETER_DOUBLE) {
    throw std::runtime_error(name + " is a number of milliseconds");
  }
  const double ms = whole ? static_cast<double>(p.as_int()) : p.as_double();
  if (!(ms >= 0.0 && ms <= 80.0)) {throw std::runtime_error(name + " is 0 to 80 ms");}
  return name == "exposure_ms" && ms == 0.0 ? std::nullopt : std::optional<double>(ms);
}

// What a parameter reads for a control's value; none: its default.
rclcpp::ParameterValue from_control(const std::string & name, const std::optional<double> & value)
{
  using rclcpp::ParameterValue;
  if (name == "auto_exposure") {return ParameterValue(value.value_or(kAutomatic) != kManual);}
  if (name == "white_balance_lock") {return ParameterValue(value.value_or(1.0) == 0.0);}
  if (name == "exposure_lock") {return ParameterValue(value.value_or(0.0) != 0.0);}
  if (name == "exposure_priority") {
    return ParameterValue(std::string(kPriorities[value.value_or(0.0) == 1.0 ? 1 : 0]));
  }
  if (name == "power_line_frequency") {
    const double v = value.value_or(1.0);
    return ParameterValue(static_cast<int64_t>(v == 0.0 ? 0 : v == 1.0 ? 50 : 60));
  }
  if (name == "gain" || name == "gain_min" || name == "gain_max") {
    const double none = name == "gain" ? -1.0 : name == "gain_min" ? 0.0 : 95.0;
    return ParameterValue(static_cast<int64_t>(value.value_or(none)));
  }
  return ParameterValue(value.value_or(0.0));  // a time, ms
}

bool runs_automatic(const depz::Source & camera)
{
  return read(camera, "exposure_max_ms").has_value();
}

// Declares the parameters, each with its description and range: they change while the node runs.
struct Parameters
{
  rclcpp::Node & node;

  void settable(
    const std::string & name, const std::string & description, double from = 0.0,
    double to = 0.0) const
  {
    rcl_interfaces::msg::ParameterDescriptor d;
    d.description = description;
    const rclcpp::ParameterValue value = from_control(name, std::nullopt);
    if (value.get_type() == rclcpp::ParameterType::PARAMETER_DOUBLE) {
      d.dynamic_typing = true;  // -p exposure_max_ms:=10 as well as 10.0
      d.floating_point_range.resize(1);
      d.floating_point_range[0].from_value = from;
      d.floating_point_range[0].to_value = to;
    } else if (value.get_type() == rclcpp::ParameterType::PARAMETER_INTEGER) {
      d.integer_range.resize(1);
      d.integer_range[0].from_value = static_cast<int64_t>(from);
      d.integer_range[0].to_value = static_cast<int64_t>(to);
      d.integer_range[0].step = 1;
    }
    node.declare_parameter(name, value, d);
  }
};

}  // namespace

ExposureParameters::ExposureParameters(rclcpp::Node & node, bool camera, bool moves)
: node_(node), camera_(camera)
{
  const Parameters p{node};
  p.settable("auto_exposure", "exposure and gain follow the light; false: exposure_ms, gain");
  p.settable(
    "exposure_priority",
    "the automatic takes low_noise (a longer exposure first) or low_blur (more gain first)");
  p.settable(
    "exposure_min_ms", "the automatic's shortest exposure, ms; 0: the camera's shortest", 0, 80);
  p.settable(
    "exposure_max_ms", "the automatic's longest exposure, ms; 0: as long as the frame allows; "
    "above the frame time the stream slows down", 0, 80);
  p.settable(
    "gain_min", "the automatic's smallest gain; 0: none; the same as gain_max: the gain is locked",
    0, 95);
  p.settable("gain_max", "the automatic's largest gain", 0, 95);
  p.settable("exposure_lock", "the automatic holds the exposure and gain it has now");
  p.settable(
    "exposure_ms", "with auto_exposure false: the exposure, ms; 0: as it is", 0, 80);
  p.settable("gain", "with auto_exposure false: the gain; -1: as it is", -1, 255);
  p.settable("white_balance_lock", "the colours stay as they are now");
  p.settable(
    "power_line_frequency", "the lamps' mains, 50 or 60 Hz: exposures without bands; 0: off",
    0, 60);

  const auto & given = node.get_node_parameters_interface()->get_parameter_overrides();
  bool manual_given = false;
  for (const Row & row : kRows) {
    if (!given.count(row.parameter)) {continue;}
    if (const std::optional<double> v = to_control(node.get_parameter(row.parameter))) {
      asked_[row.parameter] = *v;
      manual_given = manual_given || is_manual(row.parameter);
    }
  }
  check_gains(asked_);
  const auto automatic = asked_.find("auto_exposure");
  automatic_ = automatic == asked_.end() || automatic->second != kManual;
  if (manual_given && automatic_) {
    throw std::runtime_error("exposure_ms and gain go with auto_exposure:=false");
  }
  if (camera_ && moves && automatic_) {
    for (const auto & [control, value] : depz::EXPOSURE_LOW_BLUR) {
      for (const Row & row : kRows) {
        // (emplace: a value that was given stays)
        if (control == row.control) {asked_.emplace(row.parameter, std::stod(value.json()));}
      }
    }
  }
  if (!camera_) {
    if (!asked_.empty()) {
      RCLCPP_WARN(
        node_.get_logger(), "exposure: the settings are a camera's, this input has none to set");
      asked_.clear();
      automatic_ = true;
      read_back();
    }
  }
  read_soon_ = node.create_wall_timer(
    std::chrono::milliseconds(1), [this] {
      read_soon_->cancel();
      read_back();
    });
  read_soon_->cancel();
  on_set_ = node.add_on_set_parameters_callback(
    [this](const std::vector<rclcpp::Parameter> & parameters) {return set(parameters);});
}

// A parameter call. All of it is in force, or none and the reason: a value the camera refuses puts
// back what this call has written.
ExposureParameters::Result ExposureParameters::set(
  const std::vector<rclcpp::Parameter> & parameters)
{
  Result result;
  result.successful = true;
  if (reader_ == std::this_thread::get_id()) {return result;}
  try {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::shared_ptr<depz::Source> camera = source_.lock();
    const bool limits = !camera || runs_automatic(*camera);
    Settings asked = asked_, changes;
    bool any = false, automatic = automatic_;
    for (const rclcpp::Parameter & p : parameters) {
      const Row * row = row_of(p.get_name());
      if (!row) {continue;}
      const std::optional<double> value = to_control(p);
      // the default is no setting: a file of all parameters loads on any camera
      const bool is_default =
        value == to_control(
        rclcpp::Parameter(row->parameter, from_control(row->parameter, std::nullopt)));
      any = true;
      if (!camera_ && !is_default) {
        throw std::runtime_error(p.get_name() + " is a camera's, this input has none to set");
      }
      if (row->of_sdk && !limits) {
        if (!is_default) {
          throw std::runtime_error(
                  p.get_name() + " needs the SDK's automatic exposure, which this camera is not "
                  "run with");
        }
        asked.erase(row->parameter);
        continue;
      }
      if (value) {
        asked[row->parameter] = changes[row->parameter] = *value;
      } else {
        asked.erase(row->parameter);
      }
      if (p.get_name() == "auto_exposure") {automatic = p.as_bool();}
    }
    if (!any || !camera_) {return result;}
    if (automatic) {
      if (changes.count("exposure_ms") || changes.count("gain")) {
        throw std::runtime_error(
                "exposure_ms and gain are the automatic's: set auto_exposure to false first");
      }
      asked.erase("exposure_ms");
      asked.erase("gain");
    } else if (changes.count("power_line_frequency") && asked.count("exposure_ms")) {
      changes["exposure_ms"] = asked["exposure_ms"];  // the camera's steps are others now
    }
    if (!camera) {check_gains(asked);}  // (else the camera's own limits count)
    if (camera) {
      Written before;
      try {
        write(*camera, changes, before);
      } catch (const depz::DepzError &) {
        try {  // backwards: what was written last goes back first
          for (auto was = before.rbegin(); was != before.rend(); ++was) {
            camera->set_camera_control(was->first.c_str(), was->second);
          }
        } catch (const depz::DepzError & e) {
          RCLCPP_WARN(node_.get_logger(), "exposure: not put back: %s", e.what());
        }
        throw;
      }
    }
    asked_ = std::move(asked);
    automatic_ = automatic;
    if (changes.count("exposure_lock")) {
      held_.reset();
      if (camera && changes["exposure_lock"] != 0.0) {hold(*camera);}
    }
  } catch (const std::exception & e) {
    result.successful = false;
    result.reason = e.what();
  }
  read_soon_->reset();
  return result;
}

// Writes settings, each in its turn; before: what was there, for those written.
void ExposureParameters::write(
  depz::Source & camera, const Settings & settings, Written & before) const
{
  for (const Row * row : in_order(camera, settings)) {
    const std::optional<double> was = read(camera, row->control);
    // The automatic overwrites the exposure and gain set by hand: they go back after the switch.
    if (row->control == std::string("auto_exposure") && was == kManual &&
      settings.at(row->parameter) != kManual)
    {
      for (const char * held : {"gain", "exposure"}) {
        if (const auto v = read(camera, held)) {before.emplace_back(held, *v);}
      }
    }
    camera.set_camera_control(row->control, settings.at(row->parameter));
    if (was) {before.emplace_back(row->control, *was);}
  }
}

void ExposureParameters::hold(depz::Source & camera)
{
  const std::optional<double> exposure = read(camera, "exposure"), gain = read(camera, "gain");
  if (exposure && gain) {held_ = {*exposure, *gain};}
}

void ExposureParameters::attach(const std::shared_ptr<depz::Source> & source)
{
  if (!camera_) {return;}
  {
    std::lock_guard<std::mutex> lock(mutex_);
    source_ = source;
    try {
      const bool limits = runs_automatic(*source);
      Settings settings = asked_;
      if (!limits) {
        std::string skipped;
        for (const Row & row : kRows) {
          if (row.of_sdk && settings.erase(row.parameter)) {
            skipped += (skipped.empty() ? "" : ", ") + std::string(row.parameter);
          }
        }
        if (!skipped.empty() && !said_no_limits_) {
          said_no_limits_ = true;
          RCLCPP_WARN(
            node_.get_logger(), "exposure: %s not used: the SDK does not run the automatic "
            "exposure of this camera, the camera's own runs", skipped.c_str());
        }
      }
      // The automatic starts from the exposure and gain it finds: those the lock held, not those a
      // camera that was unplugged wakes up with.
      if (limits && held_ && automatic_ && settings.count("exposure_lock")) {
        source->set_camera_control("exposure_lock", 0.0);
        source->set_camera_control("auto_exposure", kManual);
        source->set_camera_control("exposure", held_->first);
        source->set_camera_control("gain", held_->second);
        settings["auto_exposure"] = kAutomatic;
      }
      for (const Row * row : in_order(*source, settings)) {
        try {
          source->set_camera_control(row->control, settings.at(row->parameter));
        } catch (const depz::DepzError & e) {
          RCLCPP_WARN(node_.get_logger(), "exposure: %s not set: %s", row->parameter, e.what());
        }
      }
      const bool for_automatic = std::any_of(
        std::begin(kRows), std::end(kRows), [&](const Row & row) {
          return row.of_sdk && !is_manual(row.parameter) && settings.count(row.parameter);
        });
      if (for_automatic && read(*source, "auto_exposure") == kManual) {
        RCLCPP_WARN(
          node_.get_logger(), "exposure: the limits do nothing: the camera is in manual exposure, "
          "auto_exposure:=true switches the automatic on");
      }
    } catch (const depz::DepzError & e) {
      RCLCPP_WARN(node_.get_logger(), "exposure: the settings were not written: %s", e.what());
    }
  }
  read_back();
}

// The parameters read what is in force. Never under mutex_: a parameter call holds the node's
// parameters and then takes mutex_. One that comes between the read and the write asks for another
// read_back, which is right again.
void ExposureParameters::read_back()
{
  std::lock_guard<std::mutex> one(read_mutex_);
  std::vector<rclcpp::Parameter> now;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::shared_ptr<depz::Source> camera = source_.lock();
    if (camera_ && !camera) {return;}  // away: the parameters read what it will get
    try {
      if (camera) {
        const std::optional<double> v = read(*camera, "auto_exposure");
        automatic_ = v.value_or(kAutomatic) != kManual;
      }
      for (const Row & row : kRows) {
        std::optional<double> value;
        if (camera && !(automatic_ && is_manual(row.parameter))) {
          value = read(*camera, row.control);
        }
        now.emplace_back(row.parameter, from_control(row.parameter, value));
      }
    } catch (const depz::DepzError &) {  // the camera has just gone
      return;
    }
  }
  reader_ = std::this_thread::get_id();
  for (const rclcpp::Parameter & p : now) {
    if (node_.get_parameter(p.get_name()) == p) {continue;}
    const Result set = node_.set_parameter(p);
    if (!set.successful) {
      RCLCPP_WARN(
        node_.get_logger(), "exposure: %s reads another value than the camera has: %s",
        p.get_name().c_str(), set.reason.c_str());
    }
  }
  reader_ = std::thread::id();
}

}  // namespace depz_ros2
