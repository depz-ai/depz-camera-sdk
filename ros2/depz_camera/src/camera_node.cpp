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

// One DEPZ camera -> ROS 2, on the SDK's public API (depz/depz.hpp) alone.
//
//   ros2 run depz_camera camera_node --ros-args -r __ns:=/minima -p serial:=SERIAL
//
// The node is the camera: its namespace names it, its serial (or a recording) picks it, nothing is
// shared with another node but /tf_static (every frame name starts with the camera's own prefix).
// The topics are frame_publisher.hpp's; what nobody listens to is not built (the raw eyes and the
// cloud are not even asked of the pipeline).
//
// input:=ros takes the pair from ROS instead (in/left/image_raw, in/left/camera_info, in/right/...:
// ros_input.hpp) and publishes the same rectified pair and depth, with the stamps and frame names
// of the input and no raw eyes and no TF.
//
// The node is the glue of its parts: the parameters (node_config.hpp), the depth stage
// (depth_model.hpp), the frames out (frame_publisher.hpp) and the capture thread that keeps the
// camera connected (supervisor.hpp: a camera that goes does not end the node, a new pipeline is
// built on the same depth stage). /diagnostics says where it is (diagnose).
#include "camera_node.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iterator>
#include <optional>
#include <string>
#include <stdexcept>
#include <utility>
#include <vector>

#include <diagnostic_msgs/msg/diagnostic_status.hpp>
#include <rclcpp_components/register_node_macro.hpp>

#include "capture_mode.hpp"
#include "frame_publisher.hpp"
#include "node_config.hpp"
#include "ros_input.hpp"
#include "slam.hpp"
#include "stream_report.hpp"

namespace depz_ros2
{
namespace
{

// How often blind/points is sent: a robot's monitor takes a cloud as live for a
// fraction of a second (README, With Nav2 Collision Monitor).
constexpr std::chrono::milliseconds kBlindPeriod(100);

// The SDK's log lines, in the node's logger at the level the SDK gave them.
void forward_log(void * user, depz_log_level level, const char * logger, const char * msg)
{
  const rclcpp::Logger & log = *static_cast<const rclcpp::Logger *>(user);
  if (level >= DEPZ_LOG_ERROR) {
    RCLCPP_ERROR(log, "%s: %s", logger, msg);
  } else if (level >= DEPZ_LOG_WARNING) {
    RCLCPP_WARN(log, "%s: %s", logger, msg);
  } else {
    RCLCPP_INFO(log, "%s: %s", logger, msg);
  }
}

depz::Context make_context(const rclcpp::Logger & log, bool camera_clock)
{
  // The DEPZ_* variables (DEPZ_RECALIBRATION, DEPZ_CORRECTION_STORE, DEPZ_CALIBRATION_WEB, ...) as
  // every SDK program takes them: a NULL config would ignore the environment.
  depz::Settings settings = depz::config_from_env();
  if (!camera_clock) {settings.camera_clock = DEPZ_SWITCH_OFF;}
  settings.log = forward_log;
  settings.log_user = const_cast<rclcpp::Logger *>(&log);
  settings.log_level = std::min<depz_log_level>(settings.log_level, DEPZ_LOG_INFO);
  depz::Context ctx = depz::Context::create(&settings);
  depz_inference_config_t inference;  // DEPZ_MODEL_INDEX, DEPZ_TENSORRT_OPT_LEVEL, ...
  depz_inference_config_init(&inference);
  if (const depz_status s = depz_inference_config_from_env(&inference)) {
    throw depz::DepzError::last(s);
  }
  depz::configure_inference(ctx, &inference);
  return ctx;
}

// The names of the SDK's recalibration states and modes, as /diagnostics gives them.
const char * recal_state_name(depz_recal_state s)
{
  const char * const names[] = {"unavailable", "off", "starting", "no_texture", "aligned",
    "adjusting", "drift", "misaligned", "not_enough_data"};
  return s >= 0 && s < static_cast<int>(std::size(names)) ? names[s] : "unknown";
}

const char * recal_mode_name(depz_recal_mode m)
{
  const char * const names[] = {"auto", "off", "manual", "continuous"};
  return m >= 0 && m < static_cast<int>(std::size(names)) ? names[m] : "unknown";
}

std::string describe(const std::vector<depz::AttachedCamera> & cameras)
{
  std::string text;
  for (const depz::AttachedCamera & c : cameras) {
    text += (text.empty() ? "" : "; ") + std::string(c.name) +
      (c.serial[0] ? std::string(" [") + c.serial + "]" : "");
  }
  return text.empty() ? "none" : text;
}

}  // namespace

CameraNode::CameraNode(const rclcpp::NodeOptions & options)
: CameraNode(options, nullptr) {}

CameraNode::CameraNode(const rclcpp::NodeOptions & options, std::function<void(int)> on_exit)
: Node("camera", options),
  sdk_log_(get_logger()),
  config_(read_config(*this)),
  ctx_(make_context(sdk_log_, config_.camera_clock)),
  exposure_(*this, !config_.from_ros && !config_.replay(), config_.slam.on),
  supervisor_(get_logger(), config_,
    {[this](const std::string & serial) {return connect(serial);},
      [this](const depz::Frame & frame) {
        publisher_->publish(frame);
        if (slam_) {slam_->frame_out(frame, publisher_->last_stamp());}
      }, std::move(on_exit)}) {
  diag_ = create_publisher<diagnostic_msgs::msg::DiagnosticArray>("/diagnostics", 10);
  Preparing preparing(
    *get_node_base_interface()->get_context(), get_logger(),
    [this](const std::string & text, const auto & values) {
      StreamReport report;
      report.from_ros = config_.from_ros;
      report.hardware_id = config_.serial.empty() ? config_.frames.left : config_.serial;
      report.waiting_for = text;
      report.preparing = values;
      publish_status(report);
    });
  stages_ = depth_model_.start(ctx_, get_logger(), config_.depth, preparing);
  // the pipeline starts when the first pair is there: it gives the size of the eyes
  if (config_.from_ros) {
    input_ = std::make_shared<RosInput>(*this, config_.ros);
    RCLCPP_INFO(
      get_logger(),
      "input: ros, %s pair on in/left/image_raw and in/right/image_raw with their camera_info%s",
      config_.ros.rectified ? "a rectified" : "a raw", stages_.empty() ? ", no depth" : "");
  }
  publisher_ = std::make_unique<FramePublisher>(*this, config_, !stages_.empty(), input_.get());
  if (!config_.calibration_file.empty()) {
    calibration_file_ = read_calibration_file(config_.calibration_file);
    if (!config_.serial.empty() && !calibration_file_->serial.empty() &&
      !same_serial(config_.serial, calibration_file_->serial))
    {
      throw std::runtime_error(
              "calibration: " + config_.calibration_file + " is the calibration of the camera " +
              calibration_file_->serial + ", not of " + config_.serial);
    }
    RCLCPP_INFO(
      get_logger(), "calibration: %s (%s%s%s); recalibration %s", config_.calibration_file.c_str(),
      calibration_file_->lens_model.c_str(), calibration_file_->serial.empty() ? "" : ", camera ",
      calibration_file_->serial.c_str(),
      config_.recalibration == "off" ? "off" : "starts from zero each run, on the file's");
  }
  timer_ = create_wall_timer(std::chrono::seconds(1), [this] {follow_streams();});
  diag_timer_ = create_wall_timer(std::chrono::seconds(1), [this] {diagnose();});
  if (config_.blind_range_m > 0.0) {
    blind_timer_ = create_wall_timer(kBlindPeriod, [this] {say_blind();});
  }
  if (config_.slam.on) {
    slam_ = start_slam(*this, config_, [this] {return supervisor_.connection();});
  }
  if (config_.replay()) {
    recording_services_ = std::make_unique<RecordingServices>(
      *this, [this] {return supervisor_.connection();},
      [this](const std::shared_ptr<Connection> & now, int64_t to_us) {
        if (slam_) {
          slam_->jump(now, to_us);
        } else {
          now->pipeline.replay_seek_us(to_us);
        }
      });
  }
  supervisor_.start();
}

CameraNode::~CameraNode()
{
  supervisor_.stop();
  if (input_) {
    input_->shutdown();             // a grab that waits ends
  }
  supervisor_.join();
}

// The camera by its serial, the only one attached when none is named, or a recording. A camera that
// is not there is CAMERA_NOT_FOUND (it may come); a choice the person has to make (several cameras,
// no serial named) is not.
depz::Source CameraNode::choose_source(const std::string & serial)
{
  if (config_.replay()) {
    depz::ReplayOptions replay = depz::replay_options();
    replay.loop = config_.loop ? DEPZ_SWITCH_ON : DEPZ_SWITCH_OFF;
    return depz::mkv_source(ctx_, config_.recording, &replay);
  }
  std::vector<depz::AttachedCamera> attached;  // nothing opened, nothing read
  try {
    attached = depz::list_cameras(ctx_);
  } catch (const depz::DepzError & e) {  // the system's list is not there to read: no camera yet
    throw depz::DepzError(
            depz::ErrorCode::CAMERA_NOT_FOUND,
            std::string("the cameras cannot be listed (") + e.what() + ")");
  }
  if (serial.empty() && attached.size() > 1) {
    throw std::runtime_error(
            std::to_string(attached.size()) + " DEPZ cameras are attached (" + describe(attached) +
            "): name one with the serial parameter");
  }
  try {
    const depz::CameraInfo camera = depz::find_camera(ctx_, serial);
    publisher_->set_eye_rotations(camera.eye_rotations_deg());
    if (config_.frame_rate == 0.0) {return camera.source();}
    const std::string mode = mode_at_rate(camera.modes(), config_.frame_rate).slug;
    RCLCPP_INFO(get_logger(), "frame_rate: the camera's mode %s", mode.c_str());
    return camera.source(mode.c_str());
  } catch (const depz::DepzError & e) {
    if (e.code() != depz::ErrorCode::CAMERA_NOT_FOUND) {throw;}
    throw depz::DepzError(
            depz::ErrorCode::CAMERA_NOT_FOUND,
            (serial.empty() ? std::string("no usable camera") : "no camera with serial " + serial) +
            "; attached: " + describe(attached));
  }
}

// A source and its pipeline, started: the next connection.
std::shared_ptr<Connection> CameraNode::start_connection(depz::Source source)
{
  depz::PipelineConfig config = depz::pipeline_config();
  config.streams = DEPZ_STREAM_RECTIFIED |
    (stages_.empty() ? 0u : static_cast<uint32_t>(DEPZ_STREAM_DEPTH));
  const bool raw = publisher_->raw_wanted();
  const bool cloud = publisher_->cloud_wanted();
  if (raw) {
    // somebody listens already (follow_streams says it again every second)
    config.streams |= DEPZ_STREAM_RAW;
  }
  if (cloud) {config.streams |= DEPZ_STREAM_CLOUD;}
  const depz::RecalibrationConfig recalibration = recalibration_of(config_);
  // a paused simulator is not a failed camera
  if (input_) {config.no_frames_after_s = -1.0;}
  config.recalibration = &recalibration;
  depz::Pipeline pipeline = depz::Pipeline::create(source, stages_, &config);
  // before start: the first frame is rectified with it
  if (calibration_file_) {use_calibration_file(pipeline);}
  pipeline.start();
  const depz::SourceInfo info = pipeline.source_info();
  if (config_.replay()) {  // known once open
    const depz_replay_info_t file = source.replay_info();
    publisher_->set_eye_rotations(
      info.serial[0] ? std::optional<std::array<int32_t, 2>>(
        {file.eye_rotations_deg[0], file.eye_rotations_deg[1]}) : std::nullopt);
  }
  // before the first frame is published: never another camera's file
  if (calibration_file_) {check_calibration_serial(info.serial);}
  RCLCPP_INFO(
    get_logger(), "%s: %s, frames %s%s",
    info.serial[0] ? info.serial : input_ ? "ros" : "recording", info.name,
    input_ ? "as the input's" : config_.frames.left.c_str(), stages_.empty() ? ", no depth" : "");
  auto connection = std::make_shared<Connection>(
    Connection{std::move(source), std::move(
        pipeline), info.serial, raw, cloud});
  exposure_.attach({connection, &connection->source});
  return connection;
}

// The connection to make: the camera by its serial again (the device node may have changed), or the
// first pair from ROS.
std::shared_ptr<Connection> CameraNode::connect(const std::string & serial)
{
  if (!input_) {return start_connection(choose_source(serial));}
  // the first pair, with its calibration, makes the source
  while (!input_->wait_ready(std::chrono::seconds(1))) {
    if (!supervisor_.running() || !rclcpp::ok()) {return nullptr;}
    RCLCPP_WARN_THROTTLE(
      get_logger(), *get_clock(), 5000, "input: waiting, %s",
      input_->waiting_for().c_str());
  }
  return start_connection(depz::make_source(ctx_, ros_source(input_)));
}

// The raw eyes cost a copy each and the cloud a pass over the depth: the pipeline makes them only
// while someone listens.
void CameraNode::follow_streams()
{
  // a copy: the capture thread may drop the connection meanwhile
  const std::shared_ptr<Connection> now = supervisor_.connection();
  if (!now) {return;}
  const bool raw = publisher_->raw_wanted();
  const bool cloud = publisher_->cloud_wanted();
  try {
    if (raw != now->raw_on) {
      now->pipeline.set_stream_enabled(DEPZ_STREAM_RAW, raw), now->raw_on = raw;
    }
    if (cloud != now->cloud_on) {
      now->pipeline.set_stream_enabled(DEPZ_STREAM_CLOUD, cloud);
      now->cloud_on = cloud;
      RCLCPP_INFO(
        get_logger(), "points: %s",
        cloud ? "somebody listens, the cloud is built" : "nobody listens, the cloud is not built");
    }
  } catch (const depz::DepzError & e) {  // the pipeline has just ended: the capture thread says why
    RCLCPP_WARN_THROTTLE(get_logger(), *get_clock(), 5000, "streams: %s", e.what());
  }
}

// /diagnostics, once a second: one status for this node (stream_report.hpp), from the supervisor's
// report.
void CameraNode::diagnose()
{
  StreamReport report = supervisor_.report();
  if (report.hardware_id.empty()) {report.hardware_id = config_.frames.left;}
  if (input_ && report.state == State::STARTING) {report.waiting_for = input_->waiting_for();}
  report.texture = publisher_->texture();
  report.blind = publisher_->blind();
  if (config_.blind_range_m > 0.0) {
    report.cloud_age_s = publisher_->age_s(now());
    report.late = report.cloud_age_s > config_.reliability.stall_timeout_s;
  }
  if (calibration_file_) {
    report.calibration = "file " + calibration_file_->path;
    report.calibration_note = config_.recalibration == "off" ?
      "calibration from file" :
      "calibration from file; auto-recalibration starts from zero each run";
  } else if (!input_) {
    report.calibration = "camera";
  }
  if (const std::shared_ptr<Connection> now = supervisor_.connection(); now && !input_) {
    try {
      const depz::RecalibrationStatus s = now->pipeline.recalibration().status();
      auto & v = report.recalibration;
      v.emplace_back("recalibration", s.available ? recal_mode_name(s.mode) : "unavailable");
      const bool stored = config_.recalibration == "store" && !config_.replay();
      v.emplace_back(
        "recalibration_stored",
        !stored ? "no" : config_.recalibration_web_copy ? "camera and website" : "camera");
      v.emplace_back("recalibration_state", recal_state_name(s.state));
      if (std::isfinite(s.row_misalignment_px)) {
        v.emplace_back("recalibration_row_misalignment_px", number("%.3f", s.row_misalignment_px));
      }
      v.emplace_back("recalibration_corrections", std::to_string(s.corrections_applied));
      if (s.reason[0]) {v.emplace_back("recalibration_reason", s.reason);}
      if (s.error[0]) {v.emplace_back("recalibration_error", s.error);}
    } catch (const depz::DepzError &) {  // the pipeline has just ended: no status this second
    }
  }
  if (slam_) {slam_->report(report);}
  if (recording_services_) {recording_services_->report(report);}
  publish_status(report);
}

void CameraNode::publish_status(const StreamReport & report)
{
  diagnostic_msgs::msg::DiagnosticArray array;
  array.header.stamp = now();
  array.status.push_back(
    diagnostic_status(
      std::string(get_fully_qualified_name()) + ": stream",
      report));
  diag_->publish(array);
}

// The file's calibration in place of the camera's; its lens model must be the camera's.
void CameraNode::use_calibration_file(depz::Pipeline & pipeline)
{
  try {
    const std::string camera = pipeline.active_calibration().info().lens_model;
    if (camera != calibration_file_->lens_model) {
      throw std::runtime_error(
              "calibration: " + calibration_file_->path + " is of the lens model " +
              calibration_file_->lens_model + ", the camera's is " + camera);
    }
  } catch (const depz::DepzError & e) {  // the source tells it when it opens: not checked here
    if (e.code() != depz::ErrorCode::UNAVAILABLE) {throw;}
  }
  // a recording would put its own calibration back with its first frame
  pipeline.controls(DEPZ_SCOPE_PIPELINE).set("replay_calibration_mode", "none");
  pipeline.set_calibration(calibration_file_->calibration);
}

// Another camera's file is a failure (never a silent fall back to the camera's own calibration);
// a file or a source that names no camera is said once.
void CameraNode::check_calibration_serial(const std::string & serial)
{
  const std::string & file = calibration_file_->serial;
  if (!file.empty() && !serial.empty() && !same_serial(file, serial)) {
    throw std::runtime_error(
            "calibration: " + calibration_file_->path + " is the calibration of the camera " +
            file + ", this camera is " + serial);
  }
  if ((file.empty() || serial.empty()) && !said_unchecked_.exchange(true)) {
    RCLCPP_WARN(
      get_logger(), "calibration: %s is not checked against the camera: %s names no camera",
      calibration_file_->path.c_str(), file.empty() ? "the file" : "the source");
  }
}

// blind/points, ten times a second, always: a camera that is lost sends no frames, so no cloud, and
// a monitor that ignores what is old would let the robot drive blind. The node, which is there,
// says it with a wall, as for a covered lens, and before the first frame; empty while it sees.
//
// A monitor drops a cloud by the age of its stamp, so the wall goes by the same age: the depth's
// own time counts, which the supervisor's silence (since the last frame came out) does not. The
// wall is there stall_timeout_s and one kBlindPeriod after the last cloud's stamp at the latest,
// and the monitor's source_timeout has to be longer than that (config/collision_monitor.yaml).
void CameraNode::say_blind()
{
  const rclcpp::Time at = now();
  publisher_->publish_blind(
    at, supervisor_.state() != State::STREAMING || publisher_->blind() ||
    publisher_->age_s(at) > config_.reliability.stall_timeout_s);
}

}  // namespace depz_ros2

RCLCPP_COMPONENTS_REGISTER_NODE(depz_ros2::CameraNode)
