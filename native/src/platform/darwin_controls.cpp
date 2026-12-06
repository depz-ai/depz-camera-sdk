// SPDX-License-Identifier: Apache-2.0
//
// A camera's controls on macOS: darwin_controls.hpp.
#include "platform/darwin_controls.hpp"

#include <algorithm>
#include <utility>

#include "common/abi.hpp"
#if defined(__APPLE__)
#include "cameras/name_rule.hpp"
#include "platform/darwin_usb.hpp"
#endif

namespace depz::platform {

UsbRequestTransfer::UsbRequestTransfer(UsbControlFn control, std::function<void()> release)
    : control_(std::move(control)), release_(std::move(release)) {}

UsbRequestTransfer::~UsbRequestTransfer() {
  if (release_) release_();
}

std::string usb_control_answer(uint8_t bm_request_type, const std::string &sent, const char *bytes, size_t length,
                               size_t transferred) {
  if (bm_request_type == kUvcSet) return sent;
  return std::string(bytes, std::min(length, transferred));
}

std::optional<std::string> UsbRequestTransfer::control(uint8_t bm_request_type, uint8_t b_request, uint16_t w_value,
                                                       uint16_t w_index, uint16_t size, const std::string *payload) {
  std::string data = payload != nullptr ? *payload : std::string();
  if (!control_ || !control_(bm_request_type, b_request, w_value, w_index, data, size)) return std::nullopt;
  if (bm_request_type == kUvcSet) return std::string();
  if (data.size() < size) return std::nullopt;  // a short answer
  return data.substr(0, size);
}

std::unique_ptr<CameraControls> uvc_controls_or_degraded(const std::function<std::unique_ptr<UvcTransfer>()> &open,
                                                         bool serial_given) {
  std::unique_ptr<UvcTransfer> t;
  try {
    t = open();
  } catch (const depz::detail::DepzError &e) {
    // A wrong serial is a caller's or a configuration's mistake: raised, never
    // a no-op handle (which would hide it) or a handle bound to another camera.
    if (serial_given && e.code() == DEPZ_E_CAMERA_NOT_FOUND) throw;
    t.reset();
  }
  return std::make_unique<UvcControls>(std::move(t));
}

#if defined(__APPLE__)
std::unique_ptr<CameraControls> open_darwin_controls(const std::string &os_id, const std::string &serial) {
  (void)os_id;
  const std::optional<std::string> wanted = serial.empty() ? std::nullopt : std::optional<std::string>(serial);
  return uvc_controls_or_degraded(
      [&]() -> std::unique_ptr<UvcTransfer> {
        auto usb = std::make_shared<DarwinUsb>(wanted, [](const std::string &product) {
          const auto ident = depz::cameras::camera_identity(std::nullopt, std::nullopt, std::nullopt, product);
          return ident.kind == "unknown" ? std::nullopt : std::optional<std::string>(ident.serial.value_or(""));
        });
        return std::make_unique<UsbRequestTransfer>(
            [usb](uint8_t bm, uint8_t br, uint16_t wv, uint16_t wi, std::string &data, uint16_t size) {
              return usb->control(bm, br, wv, wi, data, size);
            },
            [usb]() { usb->close(); });
      },
      wanted.has_value());
}
#endif

}  // namespace depz::platform
