// SPDX-License-Identifier: Apache-2.0
//
// TESTS ONLY: the stand-in camera of DEPZ_TEST_STAND_IN_CAMERA (stand_in_camera.hpp).
#include "platform/stand_in_camera.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "cameras/camera_models.hpp"
#include "cameras/camera_specs.hpp"
#include "common/abi.hpp"
#include "common/u8path.hpp"
#include "recording/mkv.hpp"

namespace depz::platform {

namespace {

using json = nlohmann::json;
using depz::detail::DepzError;

// A DEPZ Minima of the catalog (serial prefix AN, USB product id e00b): the stand-in's serial
// when neither the file nor its recording names one.
constexpr const char *kDefaultSerial = "AN8OTLFRM4";
// The rest of the USB serial of a camera of the scheme (the first firmware the serial's model is
// run with, else 1; calibration 2 of scheme 81, a crc): the name rule takes it; the stand-in's
// calibration is its file's, so the crc is checked by nothing.
std::string usb_serial_tail(const std::string &serial) {
  const int firmware = cameras::min_firmware(cameras::camera_model_of_serial(serial)).value_or(1);
  return "-" + std::to_string(firmware) + "-2-81-fef2";
}

[[noreturn]] void refuse(const std::string &file, const std::string &why) {
  throw DepzError(DEPZ_E_INVALID_ARGUMENT, "DEPZ_TEST_STAND_IN_CAMERA: " + file + ": " + why,
                  json{{"file", file}}.dump());
}

int64_t count_of(const json &doc, const char *key, const std::string &file) {
  const json &v = doc.at(key);
  if (!v.is_number_integer() || v.get<int64_t>() < 0) refuse(file, std::string("\"") + key + "\" is not a count");
  return v.get<int64_t>();
}

// The recording's facts the stand-in takes: its camera record (camera.json) and its video.
struct RecordingFacts {
  std::string serial;
  std::optional<json> base_calibration;
};

RecordingFacts read_recording(const std::string &path, const std::string &file) {
  try {
    const recording::MkvReader r(path);
    if (!r.video_track()) refuse(file, path + " has no video");
    RecordingFacts out;
    for (const recording::MkvAttachment &a : r.attachments()) {
      if (a.name != "camera.json") continue;
      const json cam = json::parse(a.data, nullptr, false);
      if (!cam.is_object()) refuse(file, path + ": its camera.json is not a JSON object");
      if (cam.contains("serial") && cam["serial"].is_string()) out.serial = cam["serial"].get<std::string>();
      if (cam.contains("base_calibration") && cam["base_calibration"].is_object())
        out.base_calibration = cam["base_calibration"];
    }
    return out;
  } catch (const DepzError &e) {
    if (e.code() == DEPZ_E_INVALID_ARGUMENT) throw;
    refuse(file, std::string("cannot read the recording (") + e.what() + ")");
  }
}

// A camera profile of tools/virtual_camera (schema 2): its controls and its measured rates.
void read_profile(const std::string &path, const std::string &file, StandInCamera &s) {
  std::ifstream in(depz::u8::path(path), std::ios::binary);
  if (!in) refuse(file, "cannot read the profile " + path);
  const json doc = json::parse(std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()),
                               nullptr, false);
  if (!doc.is_object() || !doc.contains("v4l2_controls") || !doc["v4l2_controls"].is_array())
    refuse(file, "the profile " + path + " has no \"v4l2_controls\" list");
  auto number = [&](const json &c, const char *key) -> double {
    if (!c.contains(key) || !c[key].is_number()) refuse(file, "the profile " + path + ": a control without " + key);
    return c[key].get<double>();
  };
  std::vector<ProfileControl> controls;
  for (const json &c : doc["v4l2_controls"]) {
    if (!c.is_object() || !c.contains("id") || !c["id"].is_number_unsigned())
      refuse(file, "the profile " + path + ": a control without an id");
    ProfileControl pc;
    pc.v4l2_id = c["id"].get<uint32_t>();
    pc.min = number(c, "min");
    pc.max = number(c, "max");
    pc.default_value = number(c, "default");
    if (c.contains("value") && c["value"].is_number()) pc.value = c["value"].get<int64_t>();
    if (c.value("type", std::string()) == "menu" && c.contains("menu") && c["menu"].is_object())
      for (const auto &[index, label] : c["menu"].items()) {
        (void)label;
        char *end = nullptr;
        const double v = std::strtod(index.c_str(), &end);
        if (index.empty() || end == nullptr || *end != '\0') refuse(file, "the profile " + path + ": a menu index " + index);
        pc.members.push_back(v);
      }
    controls.push_back(std::move(pc));
  }
  s.profile_controls = std::move(controls);
  if (doc.contains("timing") && doc["timing"].is_array())
    for (const json &t : doc["timing"]) {
      if (!t.is_object() || !t.contains("fps") || !t["fps"].is_number() || !t.contains("nominal_fps") ||
          !t["nominal_fps"].is_number())
        continue;  // a mode it could not measure
      ProfileTiming pt;
      pt.fourcc = t.value("fourcc", std::string());
      pt.width = t.value("width", 0);
      pt.height = t.value("height", 0);
      pt.nominal_fps = t["nominal_fps"].get<double>();
      pt.fps = t["fps"].get<double>();
      s.profile_timing.push_back(std::move(pt));
    }
}

// ---- the capture stream ---------------------------------------------------------------------

// The mode's rate: as the unit's profile measured it, else the nominal one.
double measured_fps(const StreamRequest &r, const StandInCamera &cam) {
  for (const ProfileTiming &t : cam.profile_timing)
    if (t.fps > 0 && t.fourcc == r.fourcc && t.width == r.width && t.height == r.height &&
        std::fabs(t.nominal_fps - r.fps) < 0.01)
      return t.fps;
  return r.fps > 0 ? r.fps : 30;
}

// How many times each configuration's stream was opened (the busy refusals count them).
std::mutex g_mu;
std::map<std::string, int64_t> g_opens;

class StandInStream final : public CaptureStream {
 public:
  StandInStream(const StreamRequest &r, const StandInCamera &cam, bool headerless)
      : os_id_(r.os_id), clock_domain_(cam.clock_domain), failures_(cam.failures), headerless_(headerless),
        start_strips_(cam.start_strips), period_(std::chrono::nanoseconds(static_cast<int64_t>(1e9 / measured_fps(r, cam)))),
        next_(std::chrono::steady_clock::now()) {
    if (!cam.recording.empty()) {
      reader_ = std::make_unique<recording::MkvReader>(cam.recording);
      const size_t video = *reader_->video_track();
      const recording::MkvTrack &t = reader_->tracks().at(video);
      blocks_ = reader_->blocks(video);
      if (blocks_.empty())
        throw DepzError(DEPZ_E_INVALID_ARGUMENT, "DEPZ_TEST_STAND_IN_CAMERA: " + cam.recording + " has no frames",
                        json{{"file", cam.recording}}.dump());
      width_ = t.width;
      height_ = t.height;
      // the replay's rule (recording/replay.cpp): raw YUY2 is YUYV, anything else MJPG
      fourcc_ = (t.codec == "rawvideo" && (t.fourcc == "YUY2" || t.fourcc == "yuy2")) ? "YUYV" : "MJPG";
    } else {
      width_ = r.width > 0 ? r.width : 1280;
      height_ = r.height > 0 ? r.height : 720;
      fourcc_ = "YUYV";
      grey_.assign(static_cast<size_t>(width_) * static_cast<size_t>(height_) * 2, '\x80');
    }
  }

  std::optional<StreamFrame> next(int32_t timeout_ms) override {
    if (closed_) return std::nullopt;
    const auto now = std::chrono::steady_clock::now();
    if (next_ > now) {
      if (timeout_ms >= 0 && next_ - now > std::chrono::milliseconds(timeout_ms)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(timeout_ms));
        return std::nullopt;
      }
      std::this_thread::sleep_until(next_);
    }
    next_ = std::max(next_ + period_, std::chrono::steady_clock::now());
    // unplugged: as V4L2's dequeue of a camera that went away (linux_v4l2.cpp, ENODEV)
    if (failures_.unplug_after_frames && sequence_ >= *failures_.unplug_after_frames)
      throw DepzError(DEPZ_E_CAPTURE_STOPPED, "the camera's stream stopped (" + os_id_ + ")",
                      json{{"os_id", os_id_}, {"errno", ENODEV}}.dump());
    StreamFrame f;
    f.payload = reader_ ? reader_->read(blocks_[static_cast<size_t>(sequence_) % blocks_.size()]) : grey_;
    f.ts_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                  std::chrono::steady_clock::now().time_since_epoch())
                  .count();
    if (!reader_ && sequence_ % 2 == 0 && sequence_ / 2 < start_strips_) f.payload = with_strip();
    f.sequence = ++sequence_;
    if (failures_.corrupt_every > 0 && sequence_ % failures_.corrupt_every == 0) f.payload = damaged(f.payload);
    // (the second half's first bytes in the header's place: length and end mark as always)
    if (headerless_ && fourcc_ == "MJPG")
      f.payload.replace(0, std::min<size_t>(656, f.payload.size() / 4), f.payload, f.payload.size() / 2,
                        std::min<size_t>(656, f.payload.size() / 4));
    return f;
  }
  void close() override { closed_ = true; }
  int32_t width() const noexcept override { return width_; }
  int32_t height() const noexcept override { return height_; }
  std::string fourcc() const override { return fourcc_; }
  const char *clock_domain() const noexcept override { return clock_domain_.c_str(); }

 private:
  // The grey picture with the calibration strip's marker (contracts/first-frames): 16 cells of the first row.
  std::string with_strip() const {
    std::string p = grey_;
    const size_t cell = width_ >= 3840 ? 8 : 4, high = 4, stride = static_cast<size_t>(width_) * 2;
    for (size_t y = 0; y < high && (y + 1) * stride <= p.size(); y++)
      for (size_t x = 0; x < 16 * cell && x < static_cast<size_t>(width_); x++)
        p[y * stride + 2 * x] = (0xD52C >> (15 - x / cell) & 1) != 0 ? '\xeb' : '\x10';
    return p;
  }

  // A frame that came damaged: a JPEG's start of image and then nothing of one (no frame
  // header: no decoder makes a picture of it), a raw frame cut short (decoding skips it).
  std::string damaged(const std::string &payload) const {
    if (fourcc_ == "MJPG") {
      std::string bad(std::max<size_t>(payload.size() / 2, 4), '\0');
      bad[0] = '\xff';
      bad[1] = '\xd8';
      return bad;
    }
    return payload.substr(0, payload.size() / 2);
  }

  std::string os_id_;
  std::string clock_domain_;
  StandInFailures failures_;
  bool headerless_;
  int64_t start_strips_;
  std::chrono::nanoseconds period_;
  std::chrono::steady_clock::time_point next_;
  std::unique_ptr<recording::MkvReader> reader_;  // read by next() alone (the pump's thread)
  std::vector<recording::MkvBlock> blocks_;
  std::string grey_;
  int32_t width_ = 0, height_ = 0;
  std::string fourcc_;
  int64_t sequence_ = 0;
  std::atomic<bool> closed_{false};  // close() comes from the source's stop, another thread than next()
};

// ---- the controls -----------------------------------------------------------------------------

// One control the stand-in holds: its range or members, its value.
struct Held {
  double min = 0, max = 0;
  std::vector<double> members;  // an enum's values (empty: a range)
  int64_t value = 0;
  bool readable = true;  // false: the unit could not read it (its profile's value null)
};

// A configuration's controls, kept for the process's life (the camera's memory).
struct ControlMemory {
  std::mutex mu;
  std::map<std::string, Held> held;
};

std::map<std::string, std::shared_ptr<ControlMemory>> g_memories;  // under g_mu

// The profile's control of an SDK control name (by its V4L2 id), or nullptr.
const ProfileControl *profile_control(const std::vector<ProfileControl> &controls, const char *name) {
  const ControlRow *row = control_row(name);
  if (row == nullptr) return nullptr;
  for (const ProfileControl &pc : controls)
    if (pc.v4l2_id == row->v4l2_id) return &pc;
  return nullptr;
}

void take_profile(Held &h, const ProfileControl &pc) {
  h.min = pc.min;
  h.max = pc.max;
  h.members = pc.members;
  h.value = pc.value.value_or(static_cast<int64_t>(std::llround(pc.default_value)));
  h.readable = pc.value.has_value();
}

std::shared_ptr<ControlMemory> memory_of(const StandInCamera &cam, const std::string &family) {
  std::lock_guard<std::mutex> lock(g_mu);
  std::shared_ptr<ControlMemory> &m = g_memories[cam.key + "\n" + family];
  if (m) return m;
  m = std::make_shared<ControlMemory>();
  if (const cameras::FamilyData *f = cameras::spec_by_camera_family(family)) {
    size_t n = 0;
    const cameras::ControlData *rows = cameras::platform_controls(*f, &n);
    for (size_t i = 0; i < n; i++) {
      const cameras::ControlData &c = rows[i];
      Held h;
      const std::string type = c.type;
      if (type == "bool") {
        h.min = 0;
        h.max = 1;
      } else {
        h.min = std::isnan(c.min) ? -std::numeric_limits<double>::infinity() : c.min;
        h.max = std::isnan(c.max) ? std::numeric_limits<double>::infinity() : c.max;
      }
      if (type == "enum")
        for (size_t j = 0; j < c.n_members; j++) h.members.push_back(c.members[j].value);
      h.value = std::isnan(c.default_value) ? 0 : static_cast<int64_t>(std::llround(c.default_value));
      if (cam.profile_controls) {  // the unit's own: what it lists, as it described it
        const ProfileControl *pc = profile_control(*cam.profile_controls, c.name);
        if (pc == nullptr) continue;  // the unit has no such control (its quirk)
#if !defined(_WIN32)  // Windows' table has its own units: the profile only says which are there
        take_profile(h, *pc);
#else
        h.readable = pc->value.has_value();
#endif
      }
      m->held[c.name] = std::move(h);
    }
  }
  if (cam.profile_controls)  // the storage controls the unit lists
    for (const char *n : {"pan_absolute", "tilt_absolute", "focus_absolute", "zoom_absolute", "focus_auto"})
      if (const ProfileControl *pc = profile_control(*cam.profile_controls, n)) {
        Held h;
        take_profile(h, *pc);
        m->held[n] = std::move(h);
      }
  if (cam.ptz) {  // the storage controls as the virtual camera holds them: their whole registers
    const double i32 = 2147483647.0;
    m->held["pan_absolute"] = Held{-i32 - 1, i32, {}, 0};
    m->held["tilt_absolute"] = Held{-i32 - 1, i32, {}, 0};
    m->held["focus_absolute"] = Held{0, 65535, {}, 0};
    m->held["zoom_absolute"] = Held{0, 65535, {}, 0};
    m->held["focus_auto"] = Held{0, 1, {}, 1};  // on, as after power-up, until a writer turns it off
    for (const auto &[name, value] : cam.storage) m->held[name].value = value;  // what its flash holds
  }
  return m;
}

class StandInControls final : public CameraControls {
 public:
  explicit StandInControls(std::shared_ptr<ControlMemory> m) : m_(std::move(m)) {}

  std::optional<int64_t> get(const std::string &name) override {
    if (closed_) return std::nullopt;
    std::lock_guard<std::mutex> lock(m_->mu);
    const auto it = m_->held.find(name);
    if (it == m_->held.end() || !it->second.readable) return std::nullopt;
    return it->second.value;
  }

  bool set(const std::string &name, int64_t value) override {
    if (closed_) return false;
    std::lock_guard<std::mutex> lock(m_->mu);
    const auto it = m_->held.find(name);
    if (it == m_->held.end()) return false;
    Held &h = it->second;
    const double v = static_cast<double>(value);
    if (!h.members.empty()) {
      if (std::find(h.members.begin(), h.members.end(), v) == h.members.end()) return false;
    } else if (v < h.min || v > h.max) {
      return false;
    }
    // the camera's own gates (tools/virtual_camera uvc.py _auto_disabled): the exposure is
    // locked while auto exposure is not manual, the white balance while its automatic is on
    auto held = [&](const char *n) -> std::optional<int64_t> {
      const auto at = m_->held.find(n);
      return at == m_->held.end() ? std::nullopt : std::optional<int64_t>(at->second.value);
    };
    if (name == "exposure" && held("auto_exposure").value_or(1) != 1) return false;
    if (name == "white_balance" && held("white_balance_auto").value_or(0) != 0) return false;
    h.value = value;
    return true;
  }

  void close() override { closed_ = true; }

 private:
  std::shared_ptr<ControlMemory> m_;
  std::atomic<bool> closed_{false};
};

}  // namespace

std::optional<StandInCamera> stand_in_camera() {
  const char *env = depz::u8::getenv("DEPZ_TEST_STAND_IN_CAMERA");
  if (env == nullptr || *env == '\0') return std::nullopt;
  const std::string file = env;
  std::ifstream in(depz::u8::path(file), std::ios::binary);
  if (!in)
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "DEPZ_TEST_STAND_IN_CAMERA: cannot read " + file,
                    json{{"file", file}}.dump());
  const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  const json doc = json::parse(text, nullptr, false);
  const bool has_cal = doc.is_object() && doc.contains("calibration");
  const bool has_rec = doc.is_object() && doc.contains("recording");
  if (doc.is_discarded() || !doc.is_object() || (!has_cal && !has_rec) ||
      (has_cal && !doc["calibration"].is_object()) || (has_rec && !doc["recording"].is_string()))
    refuse(file, "is not {\"recording\": \"...\", \"calibration\": {...}, ...} (one of the two at least)");

  StandInCamera s;
  s.key = file + "\n" + text;
  std::string serial;
  if (has_rec) {
    std::filesystem::path rec = depz::u8::path(doc["recording"].get<std::string>());
    if (rec.is_relative()) rec = depz::u8::path(file).parent_path() / rec;
    s.recording = depz::u8::str(rec);
    const RecordingFacts r = read_recording(s.recording, file);
    serial = r.serial;
    if (r.base_calibration) s.calibration_json = r.base_calibration->dump();
  }
  if (has_cal) s.calibration_json = doc["calibration"].dump();
  if (s.calibration_json.empty()) refuse(file, "its recording has no calibration and the file gives none");
  if (doc.contains("serial")) {
    if (!doc["serial"].is_string() || doc["serial"].get<std::string>().empty()) refuse(file, "\"serial\" is no serial");
    serial = doc["serial"].get<std::string>();
  }
  if (serial.empty()) serial = kDefaultSerial;
  s.clock_domain = doc.value("clock_domain", std::string("depz_stand_in"));
  if (doc.contains("controls")) {
    if (!doc["controls"].is_boolean()) refuse(file, "\"controls\" is not true or false");
    s.controls = doc["controls"].get<bool>();
  }
  if (doc.contains("start_strips")) {
    if (has_rec) refuse(file, "\"start_strips\" is for the grey stream, not a recording");
    s.start_strips = count_of(doc, "start_strips", file);
  }
  if (doc.contains("base_record")) {
    if (!doc["base_record"].is_object()) refuse(file, "\"base_record\" is not an object");
    s.base_record_json = doc["base_record"].dump();
  }
  if (doc.contains("ptz")) {
    if (!doc["ptz"].is_boolean()) refuse(file, "\"ptz\" is not true or false");
    s.ptz = doc["ptz"].get<bool>();
  }
  if (doc.contains("sdk_exposure")) {
    if (!doc["sdk_exposure"].is_boolean()) refuse(file, "\"sdk_exposure\" is not true or false");
    s.sdk_exposure = doc["sdk_exposure"].get<bool>();
  }
  if (doc.contains("storage")) {
    const json &st = doc["storage"];
    if (!s.ptz || !st.is_object()) refuse(file, "\"storage\" is not an object of a camera with \"ptz\": true");
    for (const auto &[k, v] : st.items()) {
      if (k != "pan_absolute" && k != "tilt_absolute" && k != "focus_absolute" && k != "zoom_absolute")
        refuse(file, "no storage control \"" + k + "\" (pan_absolute, tilt_absolute, focus_absolute, zoom_absolute)");
      if (!v.is_number_integer()) refuse(file, "\"storage\": \"" + k + "\" is not an integer");
      s.storage[k] = v.get<int64_t>();
    }
  }
  if (doc.contains("profile")) {
    if (!doc["profile"].is_string()) refuse(file, "\"profile\" is not a path");
    std::filesystem::path prof = depz::u8::path(doc["profile"].get<std::string>());
    if (prof.is_relative()) prof = depz::u8::path(file).parent_path() / prof;
    read_profile(depz::u8::str(prof), file, s);
  }
  if (doc.contains("failures")) {
    const json &f = doc["failures"];
    if (!f.is_object()) refuse(file, "\"failures\" is not an object");
    for (const auto &[k, v] : f.items())
      if (k != "busy_opens" && k != "unplug_after_frames" && k != "corrupt_every" && k != "headerless_starts")
        refuse(file, "no failure \"" + k + "\" (busy_opens, unplug_after_frames, corrupt_every, headerless_starts)");
    if (f.contains("busy_opens")) s.failures.busy_opens = count_of(f, "busy_opens", file);
    if (f.contains("unplug_after_frames") && !f["unplug_after_frames"].is_null())
      s.failures.unplug_after_frames = count_of(f, "unplug_after_frames", file);
    if (f.contains("headerless_starts")) s.failures.headerless_starts = count_of(f, "headerless_starts", file);
    if (f.contains("corrupt_every")) s.failures.corrupt_every = count_of(f, "corrupt_every", file);
  }

  // the camera as the listing gives a real one of the scheme: the serial's model, its name word
  const cameras::CameraModel *model = cameras::camera_model_of_serial(serial);
  const cameras::FamilyData *family = model ? cameras::spec_by_camera_family(model->camera_family) : nullptr;
  const std::string word = family != nullptr ? family->family_word : "Minima";
  ListedCamera &c = s.listed;
  c.os_id = kStandInOsId;
  c.device = "DEPZ stand-in camera (DEPZ_TEST_STAND_IN_CAMERA)";
  c.name = "DEPZ " + word;
  c.serial = serial;
  c.usb_serial = serial + usb_serial_tail(serial);
  c.label = c.name + " " + *c.usb_serial;
  c.vid = std::string("1bcf");
  c.pid = model != nullptr ? model->usb_pid : std::string("e00b");
  c.accessible = true;
  return s;
}

bool is_stand_in(const std::string &os_id) { return os_id == kStandInOsId; }

std::unique_ptr<CaptureStream> open_stand_in_stream(const StreamRequest &r, const StandInCamera &camera) {
  int64_t opens = 0;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    opens = ++g_opens[camera.key];
  }
  // busy: as V4L2's open of a camera another program streams (linux_v4l2.cpp, EBUSY: one attempt)
  if (opens <= camera.failures.busy_opens) throw errno_open_refusal(r, EBUSY, 1, errno_text(EBUSY));
  return std::make_unique<StandInStream>(
      r, camera, opens - camera.failures.busy_opens <= camera.failures.headerless_starts);
}

std::shared_ptr<CameraControls> open_stand_in_controls(const StandInCamera &camera, const std::string &camera_family) {
  if (!camera.controls) return nullptr;
  return std::make_shared<StandInControls>(memory_of(camera, camera_family));
}

}  // namespace depz::platform
