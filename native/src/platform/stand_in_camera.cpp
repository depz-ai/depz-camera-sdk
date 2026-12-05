// SPDX-License-Identifier: Apache-2.0
//
// TESTS ONLY: the stand-in camera of DEPZ_TEST_STAND_IN_CAMERA (stand_in_camera.hpp).
#include "platform/stand_in_camera.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <iterator>
#include <sstream>
#include <thread>

#include <nlohmann/json.hpp>

#include "common/abi.hpp"
#include "common/u8path.hpp"

namespace depz::platform {

namespace {

using json = nlohmann::json;

// A DEPZ Minima of the catalog (serial prefix AN, USB product id e00b) under a name of the
// scheme, as the native listing tests' stand-in sysfs cameras: the name rule takes it.
constexpr const char *kSerial = "AN8OTLFRM4";
constexpr const char *kUsbSerial = "AN8OTLFRM4-1-2-81-fef2";
constexpr const char *kLabel = "DEPZ Minima AN8OTLFRM4-1-2-81-fef2";

class StandInStream final : public CaptureStream {
 public:
  StandInStream(const StreamRequest &r, std::string clock_domain)
      : width_(r.width > 0 ? r.width : 1280), height_(r.height > 0 ? r.height : 720),
        period_(std::chrono::nanoseconds(static_cast<int64_t>(1e9 / (r.fps > 0 ? r.fps : 30)))),
        clock_domain_(std::move(clock_domain)),
        frame_(static_cast<size_t>(width_) * static_cast<size_t>(height_) * 2, '\x80'),
        next_(std::chrono::steady_clock::now()) {}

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
    StreamFrame f;
    f.payload = frame_;
    f.ts_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                  std::chrono::steady_clock::now().time_since_epoch())
                  .count();
    f.sequence = ++sequence_;
    return f;
  }
  void close() override { closed_ = true; }
  int32_t width() const noexcept override { return width_; }
  int32_t height() const noexcept override { return height_; }
  std::string fourcc() const override { return "YUYV"; }
  const char *clock_domain() const noexcept override { return clock_domain_.c_str(); }

 private:
  int32_t width_, height_;
  std::chrono::nanoseconds period_;
  std::string clock_domain_;
  std::string frame_;
  std::chrono::steady_clock::time_point next_;
  int64_t sequence_ = 0;
  std::atomic<bool> closed_{false};  // close() comes from the source's stop, another thread than next()
};

}  // namespace

std::optional<StandInCamera> stand_in_camera() {
  const char *file = depz::u8::getenv("DEPZ_TEST_STAND_IN_CAMERA");
  if (file == nullptr || *file == '\0') return std::nullopt;
  std::ifstream in(depz::u8::path(file), std::ios::binary);
  if (!in)
    throw depz::detail::DepzError(DEPZ_E_INVALID_ARGUMENT,
                                  std::string("DEPZ_TEST_STAND_IN_CAMERA: cannot read ") + file,
                                  json{{"file", file}}.dump());
  const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  const json doc = json::parse(text, nullptr, false);
  if (doc.is_discarded() || !doc.is_object() || !doc.contains("calibration") || !doc["calibration"].is_object())
    throw depz::detail::DepzError(DEPZ_E_INVALID_ARGUMENT,
                                  std::string("DEPZ_TEST_STAND_IN_CAMERA: ") + file +
                                      " is not {\"calibration\": {...}, \"clock_domain\": ...}",
                                  json{{"file", file}}.dump());
  StandInCamera s;
  s.calibration_json = doc["calibration"].dump();
  s.clock_domain = doc.value("clock_domain", std::string("depz_stand_in"));
  ListedCamera &c = s.listed;
  c.os_id = kStandInOsId;
  c.device = "DEPZ stand-in camera (DEPZ_TEST_STAND_IN_CAMERA)";
  c.name = "DEPZ Minima";
  c.serial = kSerial;
  c.label = kLabel;
  c.usb_serial = std::string(kUsbSerial);
  c.vid = std::string("1bcf");
  c.pid = std::string("e00b");
  c.accessible = true;
  return s;
}

bool is_stand_in(const std::string &os_id) { return os_id == kStandInOsId; }

std::unique_ptr<CaptureStream> open_stand_in_stream(const StreamRequest &r, const std::string &clock_domain) {
  return std::make_unique<StandInStream>(r, clock_domain);
}

}  // namespace depz::platform
