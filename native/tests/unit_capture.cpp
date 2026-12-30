// SPDX-License-Identifier: Apache-2.0
//
// The Linux capture (src/platform/linux_v4l2, src/sources/camera_capture): the
// parts without a camera always; with one, a short stream when
// DEPZ_TEST_CAMERA names it ("/dev/videoN,family,fourcc,width,height,fps,stereo",
// e.g. "/dev/video0,odin,MJPG,1280,720,30,1"). Reads only: a stream's format is
// set and its frames read; no control, firmware or calibration is written.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <chrono>
#include <cstdlib>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <linux/videodev2.h>
#include <unistd.h>

#include <cerrno>
#include <map>

#include "common/abi.hpp"
#include "live_camera.hpp"
#include "platform/camera_listing.hpp"
#include "platform/camera_controls.hpp"
#include "platform/capture_stream.hpp"
#include "platform/linux_controls.hpp"
#include "platform/linux_enum.hpp"
#include "platform/linux_v4l2.hpp"
#include "sources/camera_capture.hpp"
#include "sources/decode.hpp"

using depz::detail::DepzError;

TEST_CASE("no such device: camera_not_found; no metadata node for it") {
  try {
    depz::platform::V4l2Stream s(depz::platform::StreamRequest{"/dev/video-depz-none", "MJPG", 640, 480, 30, "", ""});
    FAIL("opened");
  } catch (const DepzError &e) {
    CHECK(e.code() == DEPZ_E_CAMERA_NOT_FOUND);
    CHECK(std::string(e.what()) == "the camera '/dev/video-depz-none' is gone ([Errno 2] No such file or directory)");
  }
  CHECK_FALSE(depz::platform::find_meta_node("/dev/video-depz-none").has_value());
  CHECK_THROWS_AS(depz::platform::V4l2Stream(depz::platform::StreamRequest{"/dev/null", "H264", 640, 480, 30, "", ""}),
                  DepzError);
}

namespace {
void put(const std::filesystem::path &p, const std::string &text) {
  std::filesystem::create_directories(p.parent_path());
  std::ofstream(p) << text;
}
}  // namespace

TEST_CASE("the attached devices from sysfs: capture nodes on USB, in videoN order, no node opened") {
  namespace fs = std::filesystem;
  const fs::path root = fs::temp_directory_path() / ("depz-unit-sysfs-" + std::to_string(::getpid()));
  REQUIRE(root.filename().string().rfind("depz-unit-sysfs-", 0) == 0);
  const fs::path usb = root / "devices" / "usb1" / "1-1";
  put(usb / "idVendor", "1bcf\n");
  put(usb / "idProduct", "E004\n");
  put(usb / "product", "DEPZ Varius CFAB12CD34-1-1-81-6b51\n");
  put(usb / "serial", "CFAB12CD34-1-1-81-6b51\n");
  put(usb / "1-1:1.0" / "interface", "DEPZ Varius CFAB12CD34-1-1-81-6b51 \n");
  const fs::path other = root / "devices" / "usb2" / "2-1";
  put(other / "idVendor", "046d\n");
  put(other / "idProduct", "0825\n");
  put(other / "product", "HD Webcam C270\n");
  fs::create_directories(other / "2-1:1.0");
  const fs::path pci = root / "devices" / "pci0" / "card";
  put(pci / "name", "capture card\n");
  const fs::path v4l = root / "class" / "video4linux";
  auto node = [&](const std::string &name, const std::string &index, const fs::path &device) {
    put(v4l / name / "index", index + "\n");
    fs::create_directory_symlink(device, v4l / name / "device");
  };
  node("video0", "0", usb / "1-1:1.0");
  node("video1", "1", usb / "1-1:1.0");  // its metadata node
  node("video10", "0", other / "2-1:1.0");
  node("video2", "0", pci);  // not on a USB bus
  const auto devices = depz::platform::list_usb_video_devices(root.string());
  REQUIRE(devices.size() == 2);
  CHECK(devices[0].os_id == "/dev/video0");
  CHECK(devices[0].interface.value_or("") == "DEPZ Varius CFAB12CD34-1-1-81-6b51");
  CHECK(devices[0].label().value_or("") == "DEPZ Varius CFAB12CD34-1-1-81-6b51");
  CHECK(devices[0].usb_serial.value_or("") == "CFAB12CD34-1-1-81-6b51");
  CHECK(devices[0].vid.value_or("") == "1bcf");
  CHECK(devices[0].pid.value_or("") == "e004");
  CHECK(devices[1].os_id == "/dev/video10");
  CHECK_FALSE(devices[1].interface.has_value());
  CHECK(devices[1].label().value_or("") == "HD Webcam C270");
  CHECK_FALSE(devices[1].usb_serial.has_value());
  CHECK(depz::platform::list_usb_video_devices((root / "none").string()).empty());
  // the USB device behind a node (the flash read's descriptors, vendor id and lock)
  CHECK(depz::platform::usb_device_dir("/dev/video1", root.string()).value_or("") == fs::canonical(usb).string());
  CHECK_FALSE(depz::platform::usb_device_dir("/dev/video2", root.string()).has_value());
  CHECK_FALSE(depz::platform::usb_device_dir("/dev/video7", root.string()).has_value());
  std::error_code ec;
  fs::remove_all(root, ec);
}

// A stand-in video node for the control handle: answers VIDIOC_G_CTRL / S_CTRL
// from a table, records every call; no device is opened.
namespace {
struct NodeStandIn {
  std::map<uint32_t, int32_t> values;
  std::vector<std::string> calls;
  bool refuse_writes = false;
  int open_errno = 0;
  depz::platform::V4l2Io io() {
    depz::platform::V4l2Io io;
    io.open = [this](const std::string &path, int flags) {
      calls.push_back("open " + path + ((flags & O_ACCMODE) == O_RDWR ? " rw" : " ?") +
                      ((flags & O_CLOEXEC) ? " cloexec" : ""));
      if (open_errno) return errno = open_errno, -1;
      return 7;
    };
    io.close = [this](int fd) {
      calls.push_back("close " + std::to_string(fd));
      return 0;
    };
    io.ioctl = [this](int fd, unsigned long request, void *arg) {
      auto *c = static_cast<v4l2_control *>(arg);
      const bool get = request == VIDIOC_G_CTRL;
      calls.push_back(std::string(get ? "G " : request == VIDIOC_S_CTRL ? "S " : "? ") + std::to_string(c->id) +
                      (get ? "" : "=" + std::to_string(c->value)) + " fd " + std::to_string(fd));
      if (!values.count(c->id)) return errno = EINVAL, -1;
      if (get) {
        c->value = values[c->id];
        return 0;
      }
      if (refuse_writes) return errno = EIO, -1;
      values[c->id] = c->value;
      return 0;
    };
    return io;
  }
};
}  // namespace

TEST_CASE("the control table: the storage controls' V4L2 ids (contracts/controls.json)") {
  const auto *pan = depz::platform::control_row("pan_absolute");
  REQUIRE(pan != nullptr);
  CHECK(pan->v4l2_id == V4L2_CID_PAN_ABSOLUTE);
  CHECK(std::string(pan->storage) == "pan");
  CHECK(depz::platform::control_row("tilt_absolute")->v4l2_id == V4L2_CID_TILT_ABSOLUTE);
  CHECK(depz::platform::control_row("focus_absolute")->v4l2_id == V4L2_CID_FOCUS_ABSOLUTE);
  CHECK(depz::platform::control_row("zoom_absolute")->v4l2_id == V4L2_CID_ZOOM_ABSOLUTE);
  CHECK(depz::platform::control_row("focus_auto")->v4l2_id == V4L2_CID_FOCUS_AUTO);
  CHECK(std::string(depz::platform::control_row("focus_auto")->storage).empty());
  CHECK(depz::platform::control_row("no_such_control") == nullptr);
}

TEST_CASE("the control table: every picture control's V4L2 id is the kernel header's") {
  const std::pair<const char *, uint32_t> want[] = {
      {"brightness", V4L2_CID_BRIGHTNESS},
      {"contrast", V4L2_CID_CONTRAST},
      {"saturation", V4L2_CID_SATURATION},
      {"hue", V4L2_CID_HUE},
      {"gain", V4L2_CID_GAIN},
      {"gamma", V4L2_CID_GAMMA},
      {"sharpness", V4L2_CID_SHARPNESS},
      {"backlight_compensation", V4L2_CID_BACKLIGHT_COMPENSATION},
      {"white_balance_auto", V4L2_CID_AUTO_WHITE_BALANCE},
      {"white_balance", V4L2_CID_WHITE_BALANCE_TEMPERATURE},
      {"power_line_frequency", V4L2_CID_POWER_LINE_FREQUENCY},
      {"auto_exposure", V4L2_CID_EXPOSURE_AUTO},
      {"exposure", V4L2_CID_EXPOSURE_ABSOLUTE},
  };
  for (const auto &[name, id] : want) {
    CAPTURE(std::string(name));
    const auto *row = depz::platform::control_row(name);
    REQUIRE(row != nullptr);
    CHECK(static_cast<uint32_t>(row->v4l2_id) == id);
  }
}

TEST_CASE("the V4L2 control handle on a stand-in node: G_CTRL / S_CTRL of 8 bytes, refusals, close") {
  NodeStandIn node;
  node.values = {{V4L2_CID_PAN_ABSOLUTE, -3600}, {V4L2_CID_ZOOM_ABSOLUTE, 17214}};
  {
    depz::platform::V4l2Controls h("/dev/video-depz-none", node.io());
    CHECK(h.get("pan_absolute") == -3600);
    CHECK_FALSE(h.get("tilt_absolute").has_value());  // EINVAL: not given
    CHECK_FALSE(h.get("no_such_control").has_value());
    CHECK(h.set("pan_absolute", 230400));
    CHECK(node.values[V4L2_CID_PAN_ABSOLUTE] == 230400);
    CHECK_FALSE(h.set("tilt_absolute", 1));
    CHECK_FALSE(h.set("no_such_control", 1));
    CHECK_THROWS_AS(h.set("pan_absolute", int64_t{1} << 31), std::out_of_range);
    node.refuse_writes = true;
    CHECK_FALSE(h.set("zoom_absolute", 1));
    h.close();
    CHECK_FALSE(h.get("pan_absolute").has_value());  // closed: nothing is sent
    CHECK_FALSE(h.set("pan_absolute", 0));
  }
  const std::vector<std::string> want = {
      "open /dev/video-depz-none rw cloexec",
      "G " + std::to_string(V4L2_CID_PAN_ABSOLUTE) + " fd 7",
      "G " + std::to_string(V4L2_CID_TILT_ABSOLUTE) + " fd 7",
      "S " + std::to_string(V4L2_CID_PAN_ABSOLUTE) + "=230400 fd 7",
      "S " + std::to_string(V4L2_CID_TILT_ABSOLUTE) + "=1 fd 7",
      "S " + std::to_string(V4L2_CID_ZOOM_ABSOLUTE) + "=1 fd 7",
      "close 7"};
  CHECK(node.calls == want);
}

TEST_CASE("the V4L2 control handle: a node that cannot be opened is io_error") {
  NodeStandIn node;
  node.open_errno = EACCES;
  try {
    depz::platform::V4l2Controls h("/dev/video-depz-none", node.io());
    FAIL("opened");
  } catch (const DepzError &e) {
    CHECK(e.code() == DEPZ_E_IO_ERROR);
  }
  CHECK_THROWS_AS(depz::platform::open_camera_controls("/dev/video-depz-none"), DepzError);
}

TEST_CASE("a live camera's output eye size: resized with INTER_AREA before the turn") {
  std::string yuyv(static_cast<size_t>(8 * 4 * 2), '\x80');
  const auto img = depz::sources::decode_to_bgr(yuyv, "YUYV", 8, 4, {}, true, 4, 2);
  CHECK(img.width == 4);
  CHECK(img.height == 2);
  const auto turned = depz::sources::decode_to_bgr(yuyv, "YUYV", 8, 4, {{90, 90}, false}, true, 4, 2);
  CHECK(turned.width == 4);  // two 2 x 2 eyes turned
  CHECK(turned.height == 2);
  const auto same = depz::sources::decode_to_bgr(yuyv, "YUYV", 8, 4, {}, true, 8, 4);
  CHECK(same.width == 8);
}

TEST_CASE("the host clock and UTC") {
  const int64_t a = depz::sources::host_clock_ns();
  const int64_t off = depz::sources::utc_offset_ns();
  CHECK(depz::sources::host_clock_ns() >= a);
  CHECK(a + off > INT64_C(1700000000000000000));  // after 2023
}

TEST_CASE("a camera's stream: frames in order, timed, decodable") {
  const char *spec = std::getenv("DEPZ_TEST_CAMERA");
  if (spec == nullptr || *spec == '\0') {
    MESSAGE("DEPZ_TEST_CAMERA not set: no camera streamed");
    return;
  }
  std::vector<std::string> f;
  std::stringstream ss(spec);
  for (std::string part; std::getline(ss, part, ',');) f.push_back(part);
  REQUIRE(f.size() == 7);
  REQUIRE(live_refusal(depz::platform::list_attached(), f[0]) == "");
  depz::sources::CaptureOptions o;
  o.node = f[0];
  o.camera_family = f[1];
  o.fourcc = f[2];
  o.width = std::stoi(f[3]);
  o.height = std::stoi(f[4]);
  o.fps = std::stod(f[5]);
  o.stereo = f[6] == "1";
  depz::sources::CameraCapture cap(o);
  cap.open();
  MESSAGE("camera clock: " << std::string(cap.has_camera_clock() ? "yes" : "no"));
  int64_t last_pts = -1, frames = 0, device = 0;
  for (int i = 0; i < 60 && frames < 30; i++) {
    auto fr = cap.grab(1000);
    if (!fr) continue;
    frames++;
    CHECK(fr->pts_us > last_pts);
    last_pts = fr->pts_us;
    REQUIRE(fr->timing.has_value());
    CHECK(fr->timing->exposure_end_ns >= fr->timing->exposure_start_ns);
    if (fr->device) device++;
    if (frames == 1) {
      const auto img = depz::sources::decode_to_bgr(fr->payload, o.fourcc, cap.capture_width(), cap.capture_height(),
                                                    {}, o.stereo);
      CHECK(img.width == cap.capture_width());
      CHECK(img.height == cap.capture_height());
    }
  }
  CHECK(frames >= 20);
  CHECK(cap.t0_monotonic_ns().has_value());
  CHECK(cap.t0_utc_ns().has_value());
  MESSAGE("frames " << frames << ", by the camera clock " << device << ", counts " << cap.counts()[0] << " / "
                    << cap.counts()[1]);
  cap.close();
}

// A listed camera into the public struct (depz_attached_camera_t): every text whole, or the
// call refuses (invalid_data naming the field); never a cut name or serial. The longest the
// contract allows fits: a name of 126 UTF-16 units of 3-byte letters (378 bytes), a serial
// of 63, a Windows os_id of a name that long.
TEST_CASE("a listed camera's texts into the C struct: whole at the contract's longest, else invalid_data") {
  std::string letters;  // 126 x U+2A54, 3 UTF-8 bytes each
  for (int i = 0; i < 126; i++) letters += "\xe2\xa9\x94";
  REQUIRE(letters.size() == 378);
  depz::platform::ListedCamera c;
  c.name = letters;
  c.serial = std::string(63, 'A');
  c.device = letters;
  c.os_id = "12\x1f" "3\x1f" + letters;
  c.accessible = true;
  depz_attached_camera_t out{};
  REQUIRE(depz::platform::to_c(c, out) == nullptr);
  CHECK(std::string(out.name) == letters);
  CHECK(std::string(out.serial) == c.serial);
  CHECK(std::string(out.device) == letters);
  CHECK(std::string(out.os_id) == c.os_id);
  CHECK(out.accessible == 1);
  auto refused = [&](const depz::platform::ListedCamera &bad, const std::string &field) {
    depz_attached_camera_t o{};
    const char *got = depz::platform::to_c(bad, o);
    REQUIRE(got != nullptr);
    CHECK(std::string(got) == field);
  };
  auto longer = c;
  longer.serial = std::string(64, 'A');  // 64 + NUL: one byte too many
  refused(longer, "serial");
  longer = c;
  longer.name = std::string(sizeof out.name, 'N');
  refused(longer, "name");
  longer = c;
  longer.device = letters + "x";  // 379 + NUL fits 384: still whole
  CHECK(depz::platform::to_c(longer, out) == nullptr);
  CHECK(std::string(out.device) == longer.device);
  longer.os_id = std::string(sizeof out.os_id, 'x');
  refused(longer, "os_id");
}

// ---- the camera source's fake device (Python: tests/test_camera_source_fake_device.py,
// test_camera_source_timing.py): a stand-in stream, no device opened

namespace {
// Frames at the given kernel times (ns), then none.
struct StandInStream final : depz::platform::CaptureStream {
  std::shared_ptr<std::deque<int64_t>> times;
  std::string delivered = "MJPG";  // what the stream says it sends (macOS: NV12 for an MJPG mode)
  explicit StandInStream(std::shared_ptr<std::deque<int64_t>> t, std::string fourcc = "MJPG")
      : times(std::move(t)), delivered(std::move(fourcc)) {}
  std::optional<depz::platform::StreamFrame> next(int32_t) override {
    if (times->empty()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
      return std::nullopt;
    }
    const int64_t ts = times->front();
    times->pop_front();
    depz::platform::StreamFrame f;
    f.payload = std::string("\xff\xd8 stand-in \xff\xd9");
    f.ts_ns = ts;
    return f;
  }
  void close() override {}
  int32_t width() const noexcept override { return 1280; }
  int32_t height() const noexcept override { return 360; }
  std::string fourcc() const override { return delivered; }
  const char *clock_domain() const noexcept override { return "linux_monotonic"; }  // times on the host clock
};

struct StandInCamera {
  std::shared_ptr<std::deque<int64_t>> times = std::make_shared<std::deque<int64_t>>();
  std::string family;              // "": no timing model: frames timed by their arrival, no metadata node
  std::string delivered = "MJPG";  // what the stand-in stream says it sends
  int32_t asked_width = 1280;      // the stream itself is 1280 x 360
  std::function<void(depz_log_level, const std::string &)> log;
  std::mutex mu;
  std::vector<depz::recording::RecFrame> frames;
  depz::sources::CaptureOptions options(std::optional<int64_t> t0 = std::nullopt) {
    depz::sources::CaptureOptions o;
    o.node = "stand-in";
    o.camera_family = family;
    o.fourcc = "MJPG";
    o.fps = family.empty() ? 0 : 30;
    o.width = asked_width;
    o.height = 360;
    o.log = log;
    o.camera_clock = false;
    o.t0_monotonic_ns = t0;
    auto t = times;
    const std::string d = delivered;
    o.open_stream = [t, d](const depz::platform::StreamRequest &) { return std::make_unique<StandInStream>(t, d); };
    return o;
  }
  // One stream of n frames at these times through cap, then closed.
  void stream(depz::sources::CameraCapture &cap, std::vector<int64_t> ts) {
    {
      std::lock_guard<std::mutex> lock(mu);
      frames.clear();
    }
    for (int64_t x : ts) times->push_back(x);
    cap.set_fanout([this](const depz::recording::RecFrame &f) {
      std::lock_guard<std::mutex> lock(mu);
      frames.push_back(f);
    });
    cap.open();
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    for (;;) {
      {
        std::lock_guard<std::mutex> lock(mu);
        if (frames.size() >= ts.size()) break;
      }
      REQUIRE(std::chrono::steady_clock::now() < until);
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    cap.close();
  }
};
}  // namespace

TEST_CASE("R10-15: t0_utc_ns stays the UTC of pts_us = 0 after a reopen") {
  constexpr int64_t kPeriod = 33333333, kFirst = INT64_C(8000000000), kLater = kFirst + INT64_C(600000000000);
  StandInCamera cam;
  depz::sources::CameraCapture cap(cam.options());
  cam.stream(cap, {kFirst, kFirst + kPeriod, kFirst + 2 * kPeriod});
  REQUIRE(cam.frames.size() == 3);
  CHECK(cam.frames[0].pts_us == 0);
  CHECK(cap.t0_monotonic_ns() == kFirst);
  // the stream after the reopen starts 600 s later on the same clock: pts_us goes on
  cam.stream(cap, {kLater, kLater + kPeriod, kLater + 2 * kPeriod});
  REQUIRE(cam.frames.size() == 3);
  CHECK(cam.frames[0].pts_us == 600000000);
  REQUIRE(cap.t0_utc_ns().has_value());
  for (size_t k = 0; k < 3; k++) {
    const auto &f = cam.frames[k];
    REQUIRE(f.timing.has_value());
    REQUIRE(f.timing->utc_offset_ns.has_value());
    const int64_t utc_by_doc = *cap.t0_utc_ns() + f.pts_us * 1000;
    const int64_t ts = kLater + static_cast<int64_t>(k) * kPeriod;
    CHECK(std::llabs(utc_by_doc - (ts + *f.timing->utc_offset_ns)) < 1000000);
  }
  // a new capture of the same source (depz_source_open after a close) is given the origin
  depz::sources::CameraCapture again(cam.options(cap.t0_monotonic_ns()));
  cam.stream(again, {kLater + 10 * kPeriod});
  REQUIRE(cam.frames.size() == 1);
  CHECK(cam.frames[0].pts_us == (kLater + 10 * kPeriod - kFirst) / 1000);
}

TEST_CASE("another frame size than the one asked for is taken and logged") {
  StandInCamera cam;
  for (const int32_t more : {0, 2}) {
    std::vector<std::string> warned;
    cam.asked_width = 1280 + more;  // the stand-in's stream is 1280 x 360
    cam.log = [&](depz_log_level level, const std::string &msg) {
      if (level == DEPZ_LOG_WARNING) warned.push_back(msg);
    };
    depz::sources::CameraCapture cap(cam.options());
    cap.open();
    CHECK(cap.capture_width() == 1280);
    cap.close();
    size_t about = 0;
    for (const std::string &m : warned) about += m.find("the system gives") != std::string::npos;
    CHECK(about == (more ? 1 : 0));
  }
}

TEST_CASE("macOS's NV12 (an MJPG mode decoded by the system) is timed by the MJPG model") {
  StandInCamera cam;
  cam.family = "clarity";
  cam.delivered = "NV12";
  depz::sources::CameraCapture cap(cam.options());
  cam.stream(cap, {INT64_C(8000000000)});
  CHECK(cap.fourcc() == "NV12");
  const auto model = cap.timing_model();
  REQUIRE(model.has_value());
  CHECK(model->fourcc == "MJPG");
  const depz::timing::FrameTimer mjpg("clarity", "MJPG", cap.capture_height(), cap.options().stereo, INT64_C(33333333));
  REQUIRE(mjpg.model().has_value());
  CHECK(model->rows == mjpg.model()->rows);
  CHECK(model->row_time_ns == mjpg.model()->row_time_ns);
  CHECK(model->offset_ns == mjpg.model()->offset_ns);
}

TEST_CASE("R10-20: open finds the camera by its serial where it is now") {
  using depz::sources::ListedCamera;
  using depz::sources::resolve_camera_os_id;
  std::vector<ListedCamera> where = {{"OTHER0002", "/dev/video0"}, {"FAKE0001", "/dev/video4"}};
  auto list = [&] { return where; };
  CHECK(resolve_camera_os_id("FAKE0001", "/dev/video0", list) == "/dev/video4");
  where = {{"fake0001", "/dev/video6"}};  // letter case ignored
  CHECK(resolve_camera_os_id("FAKE0001", "/dev/video0", list) == "/dev/video6");
  // not attached: refused; another device at the bound handle is never used for it
  where = {{"OTHER0002", "/dev/video0"}};
  try {
    resolve_camera_os_id("FAKE0001", "/dev/video0", list);
    FAIL("resolved");
  } catch (const DepzError &e) {
    CHECK(e.code() == DEPZ_E_CAMERA_NOT_FOUND);
    CHECK(e.details() == "{\"serial\": \"FAKE0001\"}");
  }
  // the system cannot list its cameras: the handle of discovery; no serial: the same
  auto broken = []() -> std::vector<ListedCamera> { throw std::runtime_error("no sysfs"); };
  CHECK(resolve_camera_os_id("FAKE0001", "/dev/video0", broken) == "/dev/video0");
  CHECK(resolve_camera_os_id("", "/dev/video3", list) == "/dev/video3");
  // the port of the device that is there now, for the clock read by command
  const std::vector<depz::sources::ListedCamera> ports{{"FAKE0002", "/dev/video0", "1-1"}, {"FAKE0001", "/dev/video4", "1-2"}, {"FAKE0003", "/dev/video6"}};
  CHECK(depz::sources::usb_port_of("fake0001", ports) == std::optional<std::string>("1-2"));
  CHECK_FALSE(depz::sources::usb_port_of("FAKE0003", ports).has_value());
  CHECK_FALSE(depz::sources::usb_port_of("FAKE0004", ports).has_value());
}

// A camera opened by its USB port (depz_camera_on_usb_port): the device on the port now, at
// every open; none there: camera_not_found with the port.
TEST_CASE("resolve_port_os_id: the device on the port now, or camera_not_found") {
  using depz::sources::resolve_port_os_id;
  std::optional<std::string> on_port = "/dev/video4";
  auto find = [&]() { return on_port; };
  CHECK(resolve_port_os_id("3-2", find) == "/dev/video4");
  on_port = "/dev/video8";  // renumbered
  CHECK(resolve_port_os_id("3-2", find) == "/dev/video8");
  on_port.reset();
  try {
    resolve_port_os_id("3-2", find);
    FAIL("resolved");
  } catch (const DepzError &e) {
    CHECK(e.code() == DEPZ_E_CAMERA_NOT_FOUND);
    CHECK(e.details() == "{\"usb_port\": \"3-2\"}");
  }
}

// The platform's lookup of the device on a port over a sysfs tree (DEPZ_TEST_SYSFS_ROOT): any
// capture node of the USB device of that name (a camera on its factory firmware: no DEPZ name),
// its metadata node passed over, video2 before video10; none for another port.
TEST_CASE("video_device_on_port: any capture node of the USB device on the port") {
  namespace pf = depz::platform;
  namespace sfs = std::filesystem;
  const sfs::path root = sfs::temp_directory_path() / ("depz-unit-capture-port-" + std::to_string(::getpid()));
  auto put = [](const sfs::path &p, const std::string &text) {
    sfs::create_directories(p.parent_path());
    std::ofstream(p) << text << "\n";
  };
  const sfs::path dev = root / "devices/usb3/3-2";
  put(dev / "idVendor", "1bcf");
  put(dev / "idProduct", "2c99");
  put(dev / "product", "SPCA Test Cam");
  put(dev / "3-2:1.0/interface", "USB Camera");
  for (const auto &[name, index] : {std::pair<std::string, std::string>{"video10", "0"}, {"video3", "1"}, {"video4", "0"}}) {
    put(root / "class/video4linux" / name / "index", index);
    sfs::create_directory_symlink(dev / "3-2:1.0", root / "class/video4linux" / name / "device");
  }
  ::unsetenv("DEPZ_TEST_NO_DEVICES");
  ::setenv("DEPZ_TEST_SYSFS_ROOT", root.c_str(), 1);
  CHECK(pf::list_attached().empty());  // no DEPZ name
  const auto d = pf::video_device_on_port("3-2");
  REQUIRE(d.has_value());
  CHECK(d->os_id == "/dev/video4");
  CHECK(d->name == "USB Camera");
  CHECK_FALSE(pf::video_device_on_port("3-3").has_value());
  ::setenv("DEPZ_TEST_NO_DEVICES", "1", 1);  // a stand-in tree is still read
  CHECK(pf::video_device_on_port("3-2").has_value());
  ::unsetenv("DEPZ_TEST_SYSFS_ROOT");
  CHECK_FALSE(pf::video_device_on_port("3-2").has_value());  // blocked: no real device
  ::unsetenv("DEPZ_TEST_NO_DEVICES");
  std::error_code ec;
  sfs::remove_all(root, ec);
}

// DEPZ_TEST_NO_DEVICES (a test run outside the `hardware` tier, the root conftest.py's block for
// the library's own opens): no real camera listed, every way to a device refused before the
// system call (a node that exists or not: the same refusal), and a stand-in tree still listed.
TEST_CASE("DEPZ_TEST_NO_DEVICES: nothing listed but a stand-in, every device open refused") {
  namespace pf = depz::platform;
  ::unsetenv("DEPZ_TEST_SYSFS_ROOT");
  ::setenv("DEPZ_TEST_NO_DEVICES", "1", 1);
  CHECK(pf::devices_blocked());
  CHECK(pf::list_attached().empty());
  {
    // a node that does not exist (the hardware gate's stand-in): refused with
    // camera_permission_denied, not camera_not_found - the refusal comes before the open
    pf::StreamRequest req;
    req.os_id = "/dev/video-depz-none";
    req.width = 640;
    req.height = 480;
    auto refused = [&](auto &&open) {
      try {
        open();
      } catch (const DepzError &e) {
        CHECK(std::string(e.what()).find("-m hardware") != std::string::npos);
        return e.code() == DEPZ_E_CAMERA_PERMISSION_DENIED;
      }
      return false;
    };
    CHECK(refused([&] { pf::open_capture_stream(req); }));
    CHECK(refused([&] { pf::open_camera_controls("/dev/video-depz-none"); }));
    CHECK(refused([&] { pf::open_frame_clock("/dev/video-depz-none"); }));
  }
  // a stand-in tree of the test's own is still listed (no device opened to list it)
  namespace sfs = std::filesystem;
  const sfs::path root = sfs::temp_directory_path() / ("depz-unit-capture-nodev-" + std::to_string(::getpid()));
  const sfs::path dev = root / "devices/usb9/9-1";
  sfs::create_directories(dev / "9-1:1.0");
  sfs::create_directories(root / "class/video4linux/video97");
  auto put = [](const sfs::path &p, const std::string &text) { std::ofstream(p) << text << "\n"; };
  put(dev / "idVendor", "1bcf");
  put(dev / "idProduct", "e00b");
  put(dev / "product", "DEPZ Minima AN8OTLFRM4-1-2-81-fef2");
  put(dev / "serial", "AN8OTLFRM4-1-2-81-fef2");
  put(dev / "9-1:1.0/interface", "DEPZ Minima AN8OTLFRM4-1-2-81-fef2");
  put(root / "class/video4linux/video97/index", "0");
  sfs::create_directory_symlink(dev / "9-1:1.0", root / "class/video4linux/video97/device");
  ::setenv("DEPZ_TEST_SYSFS_ROOT", root.c_str(), 1);
  const auto listed = pf::list_attached();
  CHECK(listed.size() == 1);
  if (!listed.empty()) CHECK(listed[0].serial == "AN8OTLFRM4");
  ::unsetenv("DEPZ_TEST_SYSFS_ROOT");
  ::setenv("DEPZ_TEST_NO_DEVICES", "0", 1);  // "0": not set
  CHECK_FALSE(pf::devices_blocked());
  ::unsetenv("DEPZ_TEST_NO_DEVICES");
  std::error_code ec;
  sfs::remove_all(root, ec);
}
