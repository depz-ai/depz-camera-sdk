// SPDX-License-Identifier: Apache-2.0
//
// DEPZ cameras through usbfs: the USB device itself (/dev/bus/usb/BBB/DDD, or a descriptor
// of one a program holds - an Android app's UsbDeviceConnection), with the SDK's own UVC
// layer (platform/uvc_usb) in place of uvcvideo and V4L2. The port of the reference's
// platform/usbfs.py (the kernel's ioctls: no libusb) and platform/linux_usbfs.py (the
// backend); the design is packages/depz-camera-sdk-android/docs/p4-usb-fd-design.md.
//
// A camera's os_id is its usbfs node ("/dev/bus/usb/001/002"): open_capture_stream,
// open_frame_clock and open_camera_controls send such an os_id here. A camera from a
// descriptor (bind_fd: the C API's depz_camera_from_usb_fd) is reached through that
// descriptor's duplicate for as long as something holds it (the camera handle, a stream,
// its controls); its node is never opened by path.
//
// READ ONLY (design 5a): nothing is written into a camera - no correction (the correction
// store is off for its cameras), no firmware; a storage control is read, never set.
// Using a camera takes its interfaces from uvcvideo and gives them back when done.
//
// Internal: never installed. Linux and Android only.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "platform/camera_controls.hpp"
#include "platform/camera_listing.hpp"
#include "platform/capture_stream.hpp"
#include "platform/uvc_usb.hpp"

namespace depz::platform::usbfs {

using uvc::Bytes;

// One URB: isochronous (packet_lengths) or bulk (length bytes). After a reap: status (0
// or a negative errno), actual_length, the iso packets' (actual length, status), data
// (the buffer), host_ns (CLOCK_MONOTONIC when reaped).
struct Urb {
  bool iso = true;
  int endpoint = 0;
  int length = 0;
  std::vector<int> packet_lengths;
  int status = 0;
  int actual_length = 0;
  std::vector<std::pair<int, int>> packets;
  Bytes data;
  int64_t host_ns = 0;
  int buffer_length() const;
  Bytes packet(size_t i) const;  // iso packet i's bytes
  // the kernel's struct (usbdevfs_urb + its iso descriptors) and the buffer, while in flight
  std::vector<unsigned char> kernel, buffer;
};

// The usbfs node of a descriptor (its device number), or none when fd is not one.
std::optional<std::string> device_node(int fd);
// The sysfs folder of the USB device behind a usbfs descriptor, or none where sysfs does
// not show it (a container, Android's SELinux).
std::optional<std::string> sysfs_device_dir(int fd);

namespace testing {

// TESTS ONLY (tests/abi_app_cameras.cpp, a program that links libdepz's code itself): a
// stand-in for the USB device behind a descriptor that is no usbfs node, as the reference's
// tests hand add_usb_device a fake transport (tools/usbfs/fake.py). Its code is in a build of
// the tests alone (DEPZ_USBFS_TEST_SEAM, on with DEPZ_BUILD_TESTS; its mark "usbfs test seam: "
// is what tools/native/make_dist.py verify refuses in a shipped library): elsewhere set_lookup
// is not defined and every descriptor goes to the kernel.
class Device {
 public:
  virtual ~Device() = default;
  // As the kernel's: uvc::UsbOsError with an errno (ENODEV: unplugged).
  virtual Bytes descriptors() = 0;
  virtual Bytes control(uint8_t request_type, uint8_t request, uint16_t value, uint16_t index, const Bytes &out,
                        uint16_t in_length) = 0;
  virtual void claim(int interface) = 0;  // as the kernel's claim (the driver's detach aside)
  virtual void release(int interface) = 0;
  virtual void closed() {}  // a transport on it was closed
};
// The stand-in behind descriptor fd and its node, or nullptr (the kernel's device).
using Lookup = std::shared_ptr<Device> (*)(int fd, std::string &node);
void set_lookup(Lookup lookup);

}  // namespace testing

// A USB device through its usbfs descriptor (owned: closed with the transport). Every
// call throws uvc::UsbOsError with the system's errno.
class Transport final : public uvc::Endpoint0 {
 public:
  Transport(int fd, std::string device_name);
  ~Transport() override;
  Transport(const Transport &) = delete;
  Transport &operator=(const Transport &) = delete;

  // The node opened read-write (close-on-exec).
  static std::unique_ptr<Transport> open(const std::string &node);
  // A transport on a duplicate of fd (F_DUPFD_CLOEXEC): the caller may close its own at
  // once. EBADF: not an open descriptor; ENOTTY: not a usbfs node.
  static std::unique_ptr<Transport> from_fd(int fd);

  const std::string &device_name() const noexcept { return device_; }
  int fd() const noexcept { return fd_; }

  Bytes descriptors();
  int speed();
  Bytes control(uint8_t request_type, uint8_t request, uint16_t value, uint16_t index, const Bytes &out,
                uint16_t in_length, uint32_t timeout_ms = 1000) override;
  // Claim the interface, taking it from a kernel driver that holds it (uvcvideo).
  void claim_interface(int interface);
  // Release it and give it back to the driver it was taken from (where the system lets).
  void release_interface(int interface);
  void set_interface(int interface, int alt);
  void submit(Urb &urb);
  // The next completed URB, or nullptr within timeout_ms.
  Urb *reap(int timeout_ms);
  void discard(Urb &urb);
  void close();

 private:
  void ioctl_or_throw(unsigned long request, void *arg, int *result = nullptr);
  void refuse_stand_in(const char *what) const;  // the stream's calls: a stand-in has none
  int fd_;
  std::shared_ptr<testing::Device> stand_in_;  // TESTS ONLY (testing::set_lookup); null in a shipped build
  std::string device_;
  std::set<int> claimed_, detached_;
};

// One UVC camera behind a transport, shared (std::shared_ptr) by everything opened on it:
// the descriptors, endpoint 0 under one lock, the interface claims (counted: the first
// takes the interface, the last gives it back). The last holder's release releases the
// claims and closes the descriptor.
class UsbCamera final : public uvc::Endpoint0 {
 public:
  UsbCamera(std::unique_ptr<Transport> t, std::optional<std::string> sysfs_dir);
  ~UsbCamera() override;
  Bytes control(uint8_t request_type, uint8_t request, uint16_t value, uint16_t index, const Bytes &out,
                uint16_t in_length, uint32_t timeout_ms = 1000) override;
  // DepzError (usb_error) when the system refuses the claim.
  void claim(int interface);
  void unclaim(int interface);
  Transport &transport() { return *t_; }
  const uvc::UvcDescriptors &uvc() const { return uvc_; }
  const std::string &device() const { return t_->device_name(); }
  const std::optional<std::string> &sysfs_dir() const { return sysfs_dir_; }
  std::recursive_mutex &lock() { return mu_; }

 private:
  std::unique_ptr<Transport> t_;
  std::optional<std::string> sysfs_dir_;
  uvc::UvcDescriptors uvc_;
  std::recursive_mutex mu_;
  std::map<int, int> claims_;
};

// Whether os_id names a usbfs camera ("/dev/bus/usb/...").
bool is_usbfs_os_id(const std::string &os_id);

// The listing of the camera behind an open handle, from its string descriptors and ids.
// unrecognised_camera when its name is not a DEPZ camera's; the device's failures as
// usb_error says.
ListedCamera device_from_camera(UsbCamera &camera);

// The camera behind the usbfs descriptor fd (a duplicate of it: the caller may close its
// own): its listing and the handle that keeps it reachable (by its os_id) while held.
// invalid_argument: fd is not an open usbfs descriptor; unrecognised_camera: not a DEPZ
// camera; the device's failures as usb_error says.
std::shared_ptr<UsbCamera> bind_fd(int fd, ListedCamera &out);

// The shared handle of the camera os_id: a bound one while held, else the node opened.
std::shared_ptr<UsbCamera> camera_for(const std::string &os_id);

// The DEPZ cameras sysfs shows (root: /sys/bus/usb/devices; a test gives its own tree),
// in the order of their USB port names; os_id the usbfs node.
std::vector<ListedCamera> list_sysfs(const std::string &root = "/sys/bus/usb/devices");

// The stream of the request (os_id a usbfs node): claims the interfaces, negotiates, and
// reaps on a thread of its own ("depz-usb-reaper"). camera_busy, camera_permission_denied,
// camera_not_found, mode_not_offered, usb_bandwidth (details: the mode's slug).
std::unique_ptr<CaptureStream> open_stream(const StreamRequest &r);
// The camera clock of the stream open on os_id (its header records), or none.
std::unique_ptr<FrameClock> open_frame_clock(const std::string &os_id);
// The camera's controls by class requests (the VideoControl interface claimed while open).
std::unique_ptr<CameraControls> open_controls(const std::string &os_id);

}  // namespace depz::platform::usbfs
