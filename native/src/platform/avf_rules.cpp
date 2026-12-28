// SPDX-License-Identifier: Apache-2.0
//
// macOS capture, the rules without the system: see avf_rules.hpp.
#include "platform/avf_rules.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "common/abi.hpp"
#include "common/c_number.hpp"
#include "common/py_repr.hpp"

namespace depz::platform::avf {

std::vector<std::pair<int, std::string>> number_devices(const std::vector<std::string> &video,
                                                        const std::vector<std::string> &muxed) {
  std::vector<std::pair<int, std::string>> out;
  out.reserve(video.size() + muxed.size());
  for (size_t i = 0; i < video.size(); i++) out.emplace_back(static_cast<int>(i), video[i]);
  for (size_t j = 0; j < muxed.size(); j++) out.emplace_back(static_cast<int>(video.size() + j), muxed[j]);
  return out;
}

std::string os_id_of(int index) {
  return std::to_string(index) + ":none";
}

std::optional<int> index_of(const std::string &os_id) {
  // FFmpeg: parse_device_name splits "<video>:<audio>", then sscanf("%d") of the video part.
  const std::string video = os_id.substr(0, os_id.find(':'));
  size_t i = 0;
  while (i < video.size() && std::isspace(static_cast<unsigned char>(video[i]))) i++;
  size_t j = i;
  if (j < video.size() && (video[j] == '+' || video[j] == '-')) j++;
  const size_t digits = j;
  while (j < video.size() && std::isdigit(static_cast<unsigned char>(video[j]))) j++;
  if (j == digits || j - digits > 9) return std::nullopt;
  const int v = std::atoi(video.substr(i, j - i).c_str());
  if (v < 0) return std::nullopt;  // FFmpeg: a negative index names no device
  return v;
}

Choice choose_format(const std::vector<Format> &formats, int32_t width, int32_t height, double fps,
                     const std::string &mode_fourcc, bool ios) {
  // by preference: (subtype, what is delivered, the output's pixel format)
  struct Want {
    uint32_t subtype;
    const char *delivers;
    uint32_t pixel_format;
  };
  static const std::vector<Want> mjpg = {{kSubtypeJpeg, "MJPG", 0},
                                         {kSubtypeDmb1, "MJPG", 0},
                                         {kSubtype420v, "NV12", kPixelFormat420v},
                                         {kSubtype420f, "NV12", kPixelFormat420v}};
  static const std::vector<Want> yuyv = {{kSubtypeYuvs, "YUYV", kPixelFormatYuvs},
                                         {kSubtype2vuy, "YUYV", kPixelFormatYuvs}};
  static const std::vector<Want> ios_mjpg = {mjpg[0], mjpg[1], mjpg[3], mjpg[2]};
  static const std::vector<Want> ios_yuyv = {yuyv[0], yuyv[1], mjpg[2]};
  const std::vector<Want> *wants = mode_fourcc == "MJPG"   ? (ios ? &ios_mjpg : &mjpg)
                                   : mode_fourcc == "YUYV" ? (ios ? &ios_yuyv : &yuyv)
                                                           : nullptr;
  if (wants == nullptr) return Choice{};
  constexpr double kFps = 0.01;
  for (const bool inside : {false, true}) {
    if (inside && !ios) break;
    for (const Want &w : *wants) {
      for (size_t f = 0; f < formats.size(); f++) {
        const Format &fm = formats[f];
        if (fm.subtype != w.subtype) continue;
        if (!((width == 0 && height == 0) || (fm.width == width && fm.height == height))) continue;
        for (size_t r = 0; r < fm.ranges.size(); r++) {
          const Range &range = fm.ranges[r];
          if (inside ? fps > range.min_fps - kFps && fps < range.max_fps : std::fabs(fps - range.max_fps) < kFps) {
            Choice c;
            c.format = f;
            c.range = r;
            c.delivers = w.delivers;
            c.pixel_format = w.pixel_format;
            c.inside = inside;
            return c;
          }
        }
      }
    }
  }
  return Choice{};
}

std::string detect_fourcc(bool has_image_buffer, uint32_t pixel_format, const std::string &mode_fourcc) {
  if (!has_image_buffer) return mode_fourcc;
  return pixel_format == kSubtype420v || pixel_format == kSubtype420f ? std::string("NV12") : std::string("YUYV");
}

std::string wire_fourcc(const std::string &delivered) {
  return delivered == "NV12" ? std::string("MJPG") : delivered;
}

std::optional<int64_t> pts_us(int64_t value, int32_t timescale, bool valid) {
  if (!valid || timescale <= 0) return std::nullopt;
  constexpr int64_t kUs = 1000000;
  const int64_t ts = timescale;
  const bool negative = value < 0;
  // |value| without overflow at INT64_MIN: split into quotient and remainder first
  const int64_t q = value / ts, r = value % ts;
  const int64_t aq = negative ? -q : q, ar = negative ? -r : r;
  // halves away from zero: (2 * ar * 1e6 + ts) / (2 * ts); ar < 2^31, so this fits
  const int64_t frac = (2 * ar * kUs + ts) / (2 * ts);
  const int64_t mag = aq * kUs + frac;
  return negative ? -mag : mag;
}

std::string pack_rows(const uint8_t *base, size_t bytes_per_row, size_t row_bytes, size_t height) {
  std::string out;
  if (base == nullptr || row_bytes == 0 || height == 0) return out;
  out.resize(row_bytes * height);
  for (size_t y = 0; y < height; y++) std::memcpy(&out[y * row_bytes], base + y * bytes_per_row, row_bytes);
  return out;
}

std::string pack_nv12(const uint8_t *y, size_t y_bytes_per_row, const uint8_t *uv, size_t uv_bytes_per_row,
                      size_t width, size_t height) {
  if (y == nullptr || uv == nullptr || width == 0 || height == 0) return std::string();
  return pack_rows(y, y_bytes_per_row, width, height) + pack_rows(uv, uv_bytes_per_row, width, height / 2);
}

std::string usb_hex(int64_t id) {
  char buf[8];
  std::snprintf(buf, sizeof buf, "%04x", static_cast<unsigned>(id & 0xFFFF));
  return buf;
}

std::string macos_port(int64_t location_id) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "0x%08x", static_cast<unsigned>(static_cast<uint64_t>(location_id) & 0xFFFFFFFFu));
  return buf;
}

std::optional<std::string> port_of_unique_id(const std::string &unique_id) {
  if (unique_id.size() != 18 || unique_id[0] != '0' || (unique_id[1] != 'x' && unique_id[1] != 'X'))
    return std::nullopt;
  for (size_t i = 2; i < unique_id.size(); i++)
    if (!std::isxdigit(static_cast<unsigned char>(unique_id[i]))) return std::nullopt;
  return macos_port(static_cast<int64_t>(std::strtoull(unique_id.substr(2, 8).c_str(), nullptr, 16)));
}

std::optional<DeviceOnPort> device_on_port(const std::vector<std::pair<std::string, std::string>> &devices,
                                           const std::string &usb_port) {
  std::string want;
  for (char c : usb_port)
    if (!std::isspace(static_cast<unsigned char>(c))) want += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  for (size_t i = 0; i < devices.size(); i++) {
    const std::optional<std::string> port = port_of_unique_id(devices[i].first);
    if (port && *port == want) return DeviceOnPort{os_id_of(static_cast<int>(i)), devices[i].second};
  }
  return std::nullopt;
}

std::vector<UsbFacts> depz_usb_devices(const std::vector<RegistryDevice> &registry, const std::string &depz_vid) {
  std::vector<UsbFacts> out;
  for (const RegistryDevice &d : registry) {
    if (!d.vid || usb_hex(*d.vid) != depz_vid) continue;
    out.push_back({d.name, d.usb_serial, depz_vid, d.pid ? std::optional<std::string>(usb_hex(*d.pid)) : std::nullopt,
                   d.location_id ? std::optional<std::string>(macos_port(*d.location_id)) : std::nullopt});
  }
  return out;
}

Pick pick_usb_device(const std::vector<std::optional<std::string>> &parsed_serials,
                     const std::optional<std::string> &serial) {
  Pick p;
  std::optional<size_t> first;
  size_t depz = 0;
  for (size_t i = 0; i < parsed_serials.size(); i++) {
    if (!parsed_serials[i]) continue;
    depz++;
    if (!first) first = i;
    if (serial && *parsed_serials[i] == *serial && !p.index) p.index = i;
  }
  if (p.index) return p;
  if (serial) {
    p.refused = Refusal{DEPZ_E_CAMERA_NOT_FOUND,
                        "no DEPZ camera with serial " + depz::py::str_repr(*serial) + " attached", "{}"};
    return p;
  }
  if (!first) {
    p.refused = Refusal{DEPZ_E_CAMERA_NOT_FOUND, "no DEPZ camera found among USB devices", "{}"};
    return p;
  }
  p.index = first;
  p.ambiguous = depz > 1;
  return p;
}

namespace {
using depz::detail::json_string;

// Python's f"{x:g}" for the waits (30.0 -> "30", 0.5 -> "0.5").
std::string g(double v) {
  return depz::cnum::printf_double("%g", v);
}
}  // namespace

std::optional<Refusal> access_refusal(Access status, const std::string &os_id, double wait_s, bool ios) {
  std::string word, why;
  switch (status) {
    case Access::authorized:
      return std::nullopt;
    case Access::denied:
      word = "denied";
      why = ios ? "camera access for this app is off in Settings > Privacy & Security > Camera"
                : "camera access for this program is off in System Settings > Privacy & Security > Camera";
      break;
    case Access::restricted:
      word = "restricted";
      why = std::string("camera access is restricted on this ") + (ios ? "device" : "Mac") + " (a profile or parental controls)";
      break;
    case Access::prompt_refused:
      word = "prompt_refused";
      why = ios ? "the camera permission prompt was declined; it can be allowed in Settings > Privacy & Security > Camera"
                :
          "the camera permission prompt was declined, or macOS could not show it (a session without a window, "
          "such as ssh, cannot show it): run the program from a window session, or allow the app that starts it "
          "(e.g. Terminal) in System Settings > Privacy & Security > Camera";
      break;
    case Access::not_determined:
      word = "not_determined";
      why = "the camera permission prompt was not answered within " + g(wait_s) + " s";
      break;
    default:
      word = std::to_string(static_cast<int>(status));
      why = "the camera permission is " + word;
  }
  return Refusal{
      DEPZ_E_CAMERA_PERMISSION_DENIED, (ios ? "iOS" : "macOS") + std::string(" refused access to the camera: ") + why,
      "{\"os_id\": " + json_string(os_id) + ", \"reason\": \"" + (ios ? "ios" : "macos") + "_privacy\", \"status\": " +
          json_string(word) + "}"};
}

Refusal mode_refusal(const std::string &os_id, int32_t width, int32_t height, double fps,
                     const std::string &mode_slug) {
  return Refusal{DEPZ_E_MODE_NOT_OFFERED,
                 "the camera " + depz::py::str_repr(os_id) + " offers no " + std::to_string(width) + "x" +
                     std::to_string(height) + " @ " + depz::py::float_repr(fps) +
                     " fps format, or refused its configuration",
                 "{\"os_id\": " + json_string(os_id) + ", \"mode\": " + json_string(mode_slug) + "}"};
}

Refusal first_frame_refusal(const std::string &os_id, double wait_s) {
  return Refusal{DEPZ_E_NO_FRAMES,
                 "the camera " + depz::py::str_repr(os_id) + " sent no frame within " + g(wait_s) + " s of opening",
                 "{\"os_id\": " + json_string(os_id) + ", \"reason\": \"no_first_frame\"}"};
}

Refusal open_refusal(const std::string &os_id, const std::string &why) {
  return Refusal{DEPZ_E_CAMERA_BUSY,
                 "the camera " + depz::py::str_repr(os_id) + " did not open after 1 attempt(s) (" + why + ")",
                 "{\"os_id\": " + json_string(os_id) + ", \"errno\": 5, \"attempts\": 1}"};
}

Refusal stopped_refusal(const std::string &os_id, const std::string &why) {
  return Refusal{DEPZ_E_CAPTURE_STOPPED, "the camera's stream stopped (" + os_id + ": " + why + ")",
                 "{\"os_id\": " + json_string(os_id) + "}"};
}

}  // namespace depz::platform::avf
