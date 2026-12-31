// SPDX-License-Identifier: Apache-2.0
//
// usbfs.hpp: the reference's platform/usbfs.py (UsbfsTransport), uvc_usb.py (UsbCamera,
// UvcUsbStream, UsbFrameClock, UvcUsbControls) and linux_usbfs.py (the backend).
#include "platform/usbfs.hpp"

#ifndef DEPZ_USBFS_TEST_SEAM
#define DEPZ_USBFS_TEST_SEAM 0  // the test seam (usbfs.hpp, usbfs::testing): a build of the tests alone
#endif

#include <dirent.h>
#include <fcntl.h>
#include <linux/usbdevice_fs.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <climits>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <deque>
#include <optional>
#include <fstream>
#include <sstream>
#include <thread>
#include <utility>

#include <nlohmann/json.hpp>

#include "cameras/name_rule.hpp"
#include "common/abi.hpp"
#include "common/thread_name.hpp"
#include "timing/host_clock.hpp"

namespace depz::platform::usbfs {

using depz::detail::DepzError;
using nlohmann::json;
using uvc::UsbOsError;

namespace {

constexpr unsigned USB_DEVICE_MAJOR = 189;
constexpr int DEMUX_WAIT_MS = 100;
// a URB the kernel had no memory for is submitted again after RESUBMIT_MS, and the stream ends
// when none was taken for NO_MEMORY (the reference's RESUBMIT_S, NO_MEMORY_S)
constexpr int RESUBMIT_MS = 20;
constexpr std::chrono::seconds NO_MEMORY{2};

// The kernel's memory for the URBs of ALL programs (usbcore's usbfs_memory_mb), 16 MB where the system does not
// tell another number or sets no limit.
int64_t usbfs_memory() {
  int64_t mb = 0;
  std::ifstream("/sys/module/usbcore/parameters/usbfs_memory_mb") >> mb;
  return std::min<int64_t>(mb > 0 ? mb : 16, 64) << 20;
}
// This program's streams share it: each takes a quarter at most and leaves the last eighth for streams that find
// the rest taken (they start with the mode's least). Another program's share is not known here: the kernel then
// refuses, and the stream goes on with what it has.
struct QueueMemory {
  std::mutex mu;
  int64_t used = 0;
};
QueueMemory &queue_memory() {
  static auto *m = new QueueMemory();
  return *m;
}
// the bytes of header records a frame keeps: the V4L2 reader's metadata buffer size
constexpr size_t META_CAPACITY = 64 * 1024;

#if defined(__BIONIC__)
using IoctlRequest = int;
#else
using IoctlRequest = unsigned long;
#endif

std::string text_of(const std::string &path) {
  std::ifstream in(path);
  if (!in) return {};
  std::ostringstream ss;
  ss << in.rdbuf();
  std::string s = ss.str();
  auto space = [](char c) { return c == ' ' || (c >= '\t' && c <= '\r'); };
  while (!s.empty() && space(s.back())) s.pop_back();
  size_t i = 0;
  while (i < s.size() && space(s[i])) i++;
  return s.substr(i);
}

std::optional<std::string> opt(std::string s) {
  if (s.empty()) return std::nullopt;
  return s;
}

std::string lower(std::string s) {
  for (char &c : s)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return s;
}

std::string base_name(const std::string &path) {
  const size_t at = path.find_last_of('/');
  return at == std::string::npos ? path : path.substr(at + 1);
}

}  // namespace

// ---- URBs and the transport --------------------------------------------------------

int Urb::buffer_length() const {
  if (!iso) return length;
  int n = 0;
  for (int l : packet_lengths) n += l;
  return n;
}

Bytes Urb::packet(size_t i) const {
  size_t start = 0;
  for (size_t k = 0; k < i; k++) start += static_cast<size_t>(packet_lengths[k]);
  if (start >= data.size()) return {};
  return data.substr(start, std::min(static_cast<size_t>(std::max(0, packets[i].first)), data.size() - start));
}

std::optional<std::string> device_node(int fd) {
  struct stat st {};
  if (::fstat(fd, &st) != 0) throw UsbOsError(errno, "fstat");
  if (!S_ISCHR(st.st_mode) || major(st.st_rdev) != USB_DEVICE_MAJOR) return std::nullopt;
  const unsigned minor_no = minor(st.st_rdev);
  char node[40];
  std::snprintf(node, sizeof node, "/dev/bus/usb/%03u/%03u", minor_no / 128 + 1, minor_no % 128 + 1);
  return std::string(node);
}

std::optional<std::string> sysfs_device_dir(int fd) {
  struct stat st {};
  if (::fstat(fd, &st) != 0) return std::nullopt;
  const std::string link = "/sys/dev/char/" + std::to_string(major(st.st_rdev)) + ":" + std::to_string(minor(st.st_rdev));
  char real[PATH_MAX];
  if (::realpath(link.c_str(), real) == nullptr) return std::nullopt;
  struct stat vs {};
  if (::stat((std::string(real) + "/idVendor").c_str(), &vs) != 0 || !S_ISREG(vs.st_mode)) return std::nullopt;
  return std::string(real);
}

#if DEPZ_USBFS_TEST_SEAM
namespace {
std::atomic<testing::Lookup> stand_in_lookup{nullptr};
}  // namespace

void testing::set_lookup(Lookup lookup) { stand_in_lookup.store(lookup); }
#endif

Transport::Transport(int fd, std::string device_name) : fd_(fd), device_(std::move(device_name)) {}

void Transport::refuse_stand_in(const char *what) const {
#if DEPZ_USBFS_TEST_SEAM
  if (stand_in_) throw UsbOsError(ENOSYS, std::string("usbfs test seam: a stand-in device has no ") + what);
#else
  (void)what;
#endif
}

Transport::~Transport() { close(); }

std::unique_ptr<Transport> Transport::open(const std::string &node) {
  const int fd = ::open(node.c_str(), O_RDWR | O_CLOEXEC);
  if (fd < 0) throw UsbOsError(errno, errno_text(errno));
  return std::make_unique<Transport>(fd, node);
}

std::unique_ptr<Transport> Transport::from_fd(int fd) {
  const int dup = ::fcntl(fd, F_DUPFD_CLOEXEC, 0);
  if (dup < 0) throw UsbOsError(errno, errno_text(errno));
#if DEPZ_USBFS_TEST_SEAM
  if (const testing::Lookup lookup = stand_in_lookup.load()) {  // TESTS ONLY
    std::string node;
    if (std::shared_ptr<testing::Device> device = lookup(fd, node)) {
      auto t = std::make_unique<Transport>(dup, node);
      t->stand_in_ = std::move(device);
      return t;
    }
  }
#endif
  std::optional<std::string> node;
  try {
    node = device_node(dup);
  } catch (...) {
    ::close(dup);
    throw;
  }
  if (!node) {
    ::close(dup);
    throw UsbOsError(ENOTTY, "[Errno 25] not a usbfs node (/dev/bus/usb/BBB/DDD)");
  }
  return std::make_unique<Transport>(dup, *node);
}

void Transport::ioctl_or_throw(unsigned long request, void *arg, int *result) {
  if (fd_ < 0) throw UsbOsError(EBADF, "[Errno 9] the USB device is closed");
  int r;
  do {
    r = ::ioctl(fd_, static_cast<IoctlRequest>(request), arg);
  } while (r < 0 && errno == EINTR);
  if (r < 0) throw UsbOsError(errno, errno_text(errno));
  if (result) *result = r;
}

Bytes Transport::descriptors() {
  if (fd_ < 0) throw UsbOsError(EBADF, "[Errno 9] the USB device is closed");
#if DEPZ_USBFS_TEST_SEAM
  if (stand_in_) return stand_in_->descriptors();
#endif
  Bytes out;
  char chunk[65536];
  for (;;) {
    const ssize_t n = ::pread(fd_, chunk, sizeof chunk, static_cast<off_t>(out.size()));
    if (n < 0) {
      if (errno == EINTR) continue;
      throw UsbOsError(errno, errno_text(errno));
    }
    if (n == 0) return out;
    out.append(chunk, static_cast<size_t>(n));
  }
}

int Transport::speed() {
#if DEPZ_USBFS_TEST_SEAM
  if (stand_in_) return uvc::SPEED_HIGH;
#endif
  int r = 0;
  ioctl_or_throw(USBDEVFS_GET_SPEED, nullptr, &r);
  return r;
}

Bytes Transport::control(uint8_t request_type, uint8_t request, uint16_t value, uint16_t index, const Bytes &out,
                         uint16_t in_length, uint32_t timeout_ms) {
#if DEPZ_USBFS_TEST_SEAM
  if (stand_in_) {
    if (fd_ < 0) throw UsbOsError(EBADF, "[Errno 9] the USB device is closed");
    return stand_in_->control(request_type, request, value, index, out, in_length);
  }
#endif
  const bool in = request_type & 0x80;
  std::vector<unsigned char> buf(std::max<size_t>(1, in ? in_length : out.size()));
  if (!in) std::memcpy(buf.data(), out.data(), out.size());
  usbdevfs_ctrltransfer ct{};
  ct.bRequestType = request_type;
  ct.bRequest = request;
  ct.wValue = value;
  ct.wIndex = index;
  ct.wLength = static_cast<uint16_t>(in ? in_length : out.size());
  ct.timeout = timeout_ms;
  ct.data = buf.data();
  int n = 0;
  ioctl_or_throw(USBDEVFS_CONTROL, &ct, &n);
  if (!in) return {};
  return Bytes(reinterpret_cast<const char *>(buf.data()), static_cast<size_t>(std::max(0, n)));
}

void Transport::claim_interface(int interface) {
#if DEPZ_USBFS_TEST_SEAM
  if (stand_in_) {
    stand_in_->claim(interface);
    claimed_.insert(interface);
    return;
  }
#endif
  std::optional<std::string> driver;
  usbdevfs_getdriver gd{};
  gd.interface = static_cast<unsigned>(interface);
  try {
    ioctl_or_throw(USBDEVFS_GETDRIVER, &gd);
    driver = std::string(gd.driver);
  } catch (const UsbOsError &e) {
    if (e.err != ENODATA) throw;
  }
  usbdevfs_disconnect_claim dc{};
  dc.interface = static_cast<unsigned>(interface);
  dc.flags = USBDEVFS_DISCONNECT_CLAIM_EXCEPT_DRIVER;
  std::strncpy(dc.driver, "usbfs", sizeof dc.driver - 1);
  ioctl_or_throw(USBDEVFS_DISCONNECT_CLAIM, &dc);
  claimed_.insert(interface);
  if (driver && *driver != "usbfs") detached_.insert(interface);
}

void Transport::release_interface(int interface) {
  claimed_.erase(interface);
#if DEPZ_USBFS_TEST_SEAM
  if (stand_in_) {
    stand_in_->release(interface);
    return;
  }
#endif
  unsigned i = static_cast<unsigned>(interface);
  std::optional<UsbOsError> failed;
  try {
    ioctl_or_throw(USBDEVFS_RELEASEINTERFACE, &i);
  } catch (const UsbOsError &e) {
    failed = e;
  }
  if (detached_.erase(interface)) {
    usbdevfs_ioctl req{};
    req.ifno = interface;
    req.ioctl_code = static_cast<int>(USBDEVFS_CONNECT);
    req.data = nullptr;
    try {
      ioctl_or_throw(USBDEVFS_IOCTL, &req);
    } catch (const UsbOsError &) {
      // the system keeps it free (Android): nothing to do
    }
  }
  if (failed) throw *failed;
}

void Transport::set_interface(int interface, int alt) {
  refuse_stand_in("alternate settings");
  usbdevfs_setinterface si{};
  si.interface = static_cast<unsigned>(interface);
  si.altsetting = static_cast<unsigned>(alt);
  ioctl_or_throw(USBDEVFS_SETINTERFACE, &si);
}

void Transport::submit(Urb &urb) {
  refuse_stand_in("stream");
  const size_t n = urb.iso ? urb.packet_lengths.size() : 0;
  urb.kernel.assign(sizeof(usbdevfs_urb) + n * sizeof(usbdevfs_iso_packet_desc), 0);
  urb.buffer.assign(static_cast<size_t>(std::max(1, urb.buffer_length())), 0);
  auto *k = reinterpret_cast<usbdevfs_urb *>(urb.kernel.data());
  k->type = urb.iso ? USBDEVFS_URB_TYPE_ISO : USBDEVFS_URB_TYPE_BULK;
  k->endpoint = static_cast<unsigned char>(urb.endpoint);
  k->flags = urb.iso ? USBDEVFS_URB_ISO_ASAP : 0;
  k->buffer = urb.buffer.data();
  k->buffer_length = urb.buffer_length();
  k->number_of_packets = static_cast<int>(n);
  k->usercontext = &urb;
  for (size_t i = 0; i < n; i++) k->iso_frame_desc[i].length = static_cast<unsigned>(urb.packet_lengths[i]);
  ioctl_or_throw(USBDEVFS_SUBMITURB, k);
}

Urb *Transport::reap(int timeout_ms) {
  if (fd_ < 0) throw UsbOsError(EBADF, "[Errno 9] the USB device is closed");
  pollfd p{fd_, POLLOUT | POLLWRNORM, 0};
  int r;
  do {
    r = ::poll(&p, 1, std::max(0, timeout_ms));
  } while (r < 0 && errno == EINTR);
  if (r < 0) throw UsbOsError(errno, errno_text(errno));
  if (r == 0) return nullptr;
  void *done = nullptr;
  try {
    ioctl_or_throw(USBDEVFS_REAPURBNDELAY, &done);
  } catch (const UsbOsError &e) {
    if (e.err == EAGAIN) return nullptr;
    throw;
  }
  const int64_t now = depz::timing::host_clock_ns();
  auto *k = static_cast<usbdevfs_urb *>(done);
  auto *urb = static_cast<Urb *>(k->usercontext);
  urb->status = k->status;
  urb->actual_length = k->actual_length;
  urb->host_ns = now;
  if (urb->iso) {
    urb->packets.clear();
    for (size_t i = 0; i < urb->packet_lengths.size(); i++)
      urb->packets.emplace_back(static_cast<int>(k->iso_frame_desc[i].actual_length),
                                static_cast<int>(k->iso_frame_desc[i].status));
    urb->data.assign(reinterpret_cast<const char *>(urb->buffer.data()), static_cast<size_t>(urb->buffer_length()));
  } else {
    urb->data.assign(reinterpret_cast<const char *>(urb->buffer.data()),
                     static_cast<size_t>(std::max(0, std::min(k->actual_length, urb->buffer_length()))));
  }
  return urb;
}

void Transport::discard(Urb &urb) {
  if (urb.kernel.empty()) return;
  try {
    ioctl_or_throw(USBDEVFS_DISCARDURB, urb.kernel.data());
  } catch (const UsbOsError &e) {
    if (e.err != EINVAL) throw;  // already completed
  }
}

void Transport::close() {
  if (fd_ < 0) return;
  for (int interface : std::set<int>(claimed_)) {
    try {
      release_interface(interface);
    } catch (const UsbOsError &) {
    }
  }
  const int fd = fd_;
  fd_ = -1;
  ::close(fd);  // the kernel cancels the URBs in flight
#if DEPZ_USBFS_TEST_SEAM
  if (stand_in_) stand_in_->closed();
#endif
}

// ---- the shared camera handle ------------------------------------------------------

UsbCamera::UsbCamera(std::unique_ptr<Transport> t, std::optional<std::string> sysfs_dir)
    : t_(std::move(t)), sysfs_dir_(std::move(sysfs_dir)) {
  Bytes blob;
  try {
    blob = t_->descriptors();
  } catch (const UsbOsError &e) {
    throw uvc::usb_error(e.err, "read the descriptors", t_->device_name());
  }
  uvc_ = uvc::parse_descriptors(blob);
}

UsbCamera::~UsbCamera() {
  std::lock_guard<std::recursive_mutex> g(mu_);
  for (const auto &[interface, n] : claims_) {
    (void)n;
    try {
      t_->release_interface(interface);
    } catch (const UsbOsError &) {
    }
  }
  claims_.clear();
  t_->close();
}

Bytes UsbCamera::control(uint8_t request_type, uint8_t request, uint16_t value, uint16_t index, const Bytes &out,
                         uint16_t in_length, uint32_t timeout_ms) {
  std::lock_guard<std::recursive_mutex> g(mu_);
  return t_->control(request_type, request, value, index, out, in_length, timeout_ms);
}

void UsbCamera::claim(int interface) {
  std::lock_guard<std::recursive_mutex> g(mu_);
  if (claims_[interface] == 0) {
    try {
      t_->claim_interface(interface);
    } catch (const UsbOsError &e) {
      claims_.erase(interface);
      throw uvc::usb_error(e.err, "claim interface " + std::to_string(interface), device());
    }
  }
  claims_[interface]++;
}

void UsbCamera::unclaim(int interface) {
  std::lock_guard<std::recursive_mutex> g(mu_);
  auto it = claims_.find(interface);
  if (it == claims_.end()) return;
  if (--it->second > 0) return;
  claims_.erase(it);
  try {
    t_->release_interface(interface);
  } catch (const UsbOsError &) {
  }
}

// ---- the registry: cameras by os_id, streams by os_id -------------------------------

namespace {

class StreamClock;

struct Registry {
  std::mutex mu;
  std::map<std::string, std::weak_ptr<UsbCamera>> cameras;
  std::set<std::string> bound;  // os_ids of cameras from a descriptor: never opened by path
  std::map<std::string, std::weak_ptr<StreamClock>> clocks;
};

Registry &registry() {
  static Registry *r = new Registry();  // never destroyed: streams may end after exit's destructors
  return *r;
}

}  // namespace

bool is_usbfs_os_id(const std::string &os_id) { return os_id.rfind("/dev/bus/usb/", 0) == 0; }

ListedCamera device_from_camera(UsbCamera &camera) {
  const uvc::UvcDescriptors &u = camera.uvc();
  std::optional<std::string> product, serial, interface;
  try {
    std::lock_guard<std::recursive_mutex> g(camera.lock());
    const int langid = uvc::read_langid(camera);
    product = uvc::read_string(camera, u.i_product, langid);
    serial = uvc::read_string(camera, u.i_serial, langid);
    interface = uvc::read_string(camera, u.vc_string, langid);
  } catch (const UsbOsError &e) {
    throw uvc::usb_error(e.err, "read the string descriptors", camera.device());
  }
  const std::optional<std::string> label = interface ? interface : product;
  std::optional<std::string> port;
  if (camera.sysfs_dir()) port = base_name(*camera.sysfs_dir());
  auto info = listed_usb_device(interface, product, serial, u.vid, u.pid, camera.device(), port);
  if (!info)
    throw DepzError(DEPZ_E_UNRECOGNISED_CAMERA,
                    "the USB device " + camera.device() + " (" + u.vid + ":" + u.pid + ", " +
                        depz::detail::json_string(label.value_or("")) + ") is not a DEPZ camera",
                    json{{"serial", ""},
                         {"name", label.value_or("")},
                         {"usb_serial", serial.value_or("")},
                         {"device", camera.device()},
                         {"os_id", camera.device()}}
                        .dump());
  return *info;
}

std::shared_ptr<UsbCamera> bind_fd(int fd, ListedCamera &out) {
  std::unique_ptr<Transport> t;
  try {
    t = Transport::from_fd(fd);
  } catch (const UsbOsError &e) {
    if (e.err == EBADF || e.err == ENOTTY)
      throw DepzError(DEPZ_E_INVALID_ARGUMENT,
                      "usb_fd " + std::to_string(fd) + " is not an open usbfs descriptor (/dev/bus/usb/BBB/DDD): " +
                          e.what(),
                      json{{"usb_fd", fd}, {"errno", e.err}}.dump());
    throw uvc::usb_error(e.err, "duplicate the descriptor", "fd " + std::to_string(fd));
  }
  const auto dir = sysfs_device_dir(t->fd());
  auto camera = std::make_shared<UsbCamera>(std::move(t), dir);
  out = device_from_camera(*camera);
  Registry &r = registry();
  std::lock_guard<std::mutex> g(r.mu);
  r.cameras[out.os_id] = camera;
  r.bound.insert(out.os_id);
  return camera;
}

std::shared_ptr<UsbCamera> camera_for(const std::string &os_id) {
  Registry &r = registry();
  std::lock_guard<std::mutex> g(r.mu);
  auto it = r.cameras.find(os_id);
  if (it != r.cameras.end()) {
    if (auto cam = it->second.lock()) return cam;
  }
  if (r.bound.count(os_id))
    throw DepzError(DEPZ_E_CAMERA_NOT_FOUND, "the camera " + os_id + " is closed",
                    json{{"device", os_id}, {"os_id", os_id}}.dump());
  std::unique_ptr<Transport> t;
  try {
    t = Transport::open(os_id);
  } catch (const UsbOsError &e) {
    throw uvc::usb_error(e.err, "open", os_id);
  }
  const auto dir = sysfs_device_dir(t->fd());
  auto cam = std::make_shared<UsbCamera>(std::move(t), dir);
  r.cameras[os_id] = cam;
  return cam;
}

std::vector<ListedCamera> list_sysfs(const std::string &root) {
  std::vector<ListedCamera> out;
  std::vector<std::string> names;
  if (DIR *d = ::opendir(root.c_str())) {
    while (dirent *e = ::readdir(d)) {
      const std::string n = e->d_name;
      if (n == "." || n == ".." || n.find(':') != std::string::npos) continue;
      names.push_back(n);
    }
    ::closedir(d);
  }
  std::sort(names.begin(), names.end());
  for (const std::string &name : names) {
    const std::string dev = root + "/" + name;
    struct stat st {};
    if (::stat((dev + "/idVendor").c_str(), &st) != 0 || !S_ISREG(st.st_mode)) continue;
    std::vector<std::string> subs;
    if (DIR *d = ::opendir(dev.c_str())) {
      while (dirent *e = ::readdir(d)) {
        const std::string n = e->d_name;
        if (n.rfind(name + ":", 0) == 0) subs.push_back(n);
      }
      ::closedir(d);
    }
    std::sort(subs.begin(), subs.end());
    bool video = false;
    std::optional<std::string> interface;
    for (const std::string &sub : subs) {
      if (lower(text_of(dev + "/" + sub + "/bInterfaceClass")) == "0e" &&
          text_of(dev + "/" + sub + "/bInterfaceSubClass") == "01") {
        video = true;
        interface = opt(text_of(dev + "/" + sub + "/interface"));
        break;
      }
    }
    if (!video) continue;
    const std::string busnum = text_of(dev + "/busnum"), devnum = text_of(dev + "/devnum");
    auto digits = [](const std::string &s) {
      return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
    };
    if (!digits(busnum) || !digits(devnum)) continue;
    char node[40];
    std::snprintf(node, sizeof node, "/dev/bus/usb/%03d/%03d", std::atoi(busnum.c_str()), std::atoi(devnum.c_str()));
    auto info = listed_usb_device(interface, opt(text_of(dev + "/product")), opt(text_of(dev + "/serial")),
                                  opt(lower(text_of(dev + "/idVendor"))), opt(lower(text_of(dev + "/idProduct"))), node, name);
    if (info) {
      info->accessible = ::access(node, R_OK | W_OK) == 0;
      if (info->accessible) {
        // The system lists it at this node now: once the camera a program gave by its descriptor
        // is closed, it (or another at this node) is opened by the path.
        Registry &r = registry();
        std::lock_guard<std::mutex> g(r.mu);
        const auto held = r.cameras.find(node);
        if (held == r.cameras.end() || held->second.expired()) r.bound.erase(node);
      }
      out.push_back(std::move(*info));
    }
  }
  return out;
}

// ---- the stream ----------------------------------------------------------------------

namespace {

// The header records of a stream's frames, shared by the stream and its clock.
class StreamClock {
 public:
  struct Record {
    int64_t ts_us, sequence;
    Bytes data;
    bool error;
  };
  void add(Record r) {
    std::lock_guard<std::mutex> g(mu_);
    records_.push_back(std::move(r));
    while (records_.size() > uvc::CLOCK_RECORDS) records_.pop_front();
  }
  std::optional<MetaBuffer> buffer_for(int64_t ts_us) {
    std::lock_guard<std::mutex> g(mu_);
    while (!records_.empty()) {
      const Record &front = records_.front();
      if (front.ts_us == ts_us) {
        MetaBuffer b{front.sequence, front.data, front.error};
        records_.pop_front();
        return b;
      }
      if (front.ts_us > ts_us) return std::nullopt;
      records_.pop_front();
    }
    return std::nullopt;
  }

 private:
  std::mutex mu_;
  std::deque<Record> records_;
};

class ClockHandle final : public FrameClock {
 public:
  explicit ClockHandle(std::shared_ptr<StreamClock> c) : c_(std::move(c)) {}
  std::optional<MetaBuffer> buffer_for(int64_t ts_us, int32_t) override {
    return c_ ? c_->buffer_for(ts_us) : std::nullopt;
  }
  void close() override { c_.reset(); }

 private:
  std::shared_ptr<StreamClock> c_;
};

class UsbStream final : public CaptureStream {
 public:
  UsbStream(std::shared_ptr<UsbCamera> camera, const StreamRequest &r) : camera_(std::move(camera)), req_(r) {
    const uvc::UvcDescriptors &u = camera_->uvc();
    try {
      try {
        speed_ = camera_->transport().speed();
      } catch (const UsbOsError &e) {
        throw uvc::usb_error(e.err, "read the device speed", camera_->device());
      }
      for (int iface : {u.vc_interface, u.vs_interface}) {
        camera_->claim(iface);
        claimed_.push_back(iface);
      }
      if (u.iso()) set_alt(0);
      mode_ = uvc::negotiate(*camera_, u, r.fourcc, r.width, r.height, r.fps, speed_, camera_->device());
      decoder_ = std::make_unique<uvc::PayloadDecoder>(mode_->max_frame_size(), mode_->format.compressed, META_CAPACITY,
                                                       mode_->probe.dwMaxPayloadTransferSize);
      if (mode_->alt) {
        set_alt(mode_->alt->alt);
        alt_set_ = true;
      }
      const int urbs = plan_queue();
      for (int k = 0; k < urbs; k++) {
        urbs_.push_back(new_urb());
        Urb *urb = urbs_.back().get();
        if (!held_.empty()) {  // the kernel had no memory for the one before: the reaper tries again
          held_.push_back(urb);
          continue;
        }
        try {
          camera_->transport().submit(*urb);
        } catch (const UsbOsError &e) {
          if (inflight_.size() >= least() && e.err != ENODEV && e.err != ESHUTDOWN) {
            urbs_.pop_back();  // no room for a deeper queue (memory, the bus's schedule): this one will do
            break;
          }
          if (e.err != ENOMEM) throw uvc::usb_error(e.err, "submit a URB", camera_->device());
          held_.push_back(urb);
          continue;
        }
        inflight_.insert(urb);
      }
    } catch (const DepzError &e) {
      teardown();
      if (e.code() == DEPZ_E_USB_BANDWIDTH) {
        json details = json::parse(e.details(), nullptr, false);
        if (!details.is_object()) details = json::object();
        details["os_id"] = r.os_id;
        details["mode"] = r.mode_slug;
        throw DepzError(e.code(),
                        "not enough USB bandwidth for " + std::to_string(r.width) + "x" + std::to_string(r.height) +
                            " @ " + fps_text(r.fps) + " fps " + r.fourcc + " (" + e.what() + ")",
                        details.dump());
      }
      throw;
    } catch (...) {
      teardown();
      throw;
    }
    clock_ = std::make_shared<StreamClock>();
    {
      Registry &reg = registry();
      std::lock_guard<std::mutex> g(reg.mu);
      reg.clocks[r.os_id] = clock_;
    }
    thread_ = std::thread([this] { reap_loop(); });
  }

  ~UsbStream() override { close(); }

  std::optional<StreamFrame> next(int32_t timeout_ms) override {
    std::unique_lock<std::mutex> g(mu_);
    cv_.wait_for(g, std::chrono::milliseconds(std::max(0, timeout_ms)), [&] { return !frames_.empty() || ended_; });
    if (!frames_.empty()) {
      StreamFrame f = std::move(frames_.front());
      frames_.pop_front();
      return f;
    }
    if (ended_) {
      if (error_) throw *error_;
      throw DepzError(DEPZ_E_CAPTURE_STOPPED, "the USB stream ended",
                      json{{"device", req_.os_id}, {"os_id", req_.os_id}}.dump());
    }
    return std::nullopt;
  }

  void close() override {
    stop_ = true;
    if (thread_.joinable() && thread_.get_id() != std::this_thread::get_id()) thread_.join();
    teardown();
  }

  int32_t width() const noexcept override { return mode_ ? mode_->frame.width : req_.width; }
  int32_t height() const noexcept override { return mode_ ? mode_->frame.height : req_.height; }
  std::string fourcc() const override { return mode_ ? mode_->format.fourcc : req_.fourcc; }
  const char *clock_domain() const noexcept override { return "linux_monotonic"; }

 private:
  static std::string fps_text(double fps) {
    if (fps == static_cast<double>(static_cast<int64_t>(fps))) return std::to_string(static_cast<int64_t>(fps));
    char s[32];
    std::snprintf(s, sizeof s, "%g", fps);
    return s;
  }

  void set_alt(int alt) {
    try {
      std::lock_guard<std::recursive_mutex> g(camera_->lock());
      camera_->transport().set_interface(camera_->uvc().vs_interface, alt);
    } catch (const UsbOsError &e) {
      throw uvc::usb_error(e.err, "select alternate setting " + std::to_string(alt), camera_->device());
    }
  }

  size_t least() const { return static_cast<size_t>(mode_->urbs); }

  // How many URBs this stream puts in flight; their memory is counted until give_back().
  int plan_queue() {
    QueueMemory &m = queue_memory();
    const int64_t all = usbfs_memory();
    std::lock_guard<std::mutex> g(m.mu);
    const int n = uvc::queue_urbs(*mode_, speed_, std::min(all / 4, all - all / 8 - m.used));
    counted_ = n * uvc::urb_cost(*mode_);
    m.used += counted_;
    return n;
  }
  void give_back() {
    QueueMemory &m = queue_memory();
    std::lock_guard<std::mutex> g(m.mu);
    m.used -= std::exchange(counted_, 0);
  }

  std::unique_ptr<Urb> new_urb() const {
    auto u = std::make_unique<Urb>();
    u->iso = mode_->transfer == "iso";
    u->endpoint = mode_->endpoint;
    if (u->iso) u->packet_lengths.assign(static_cast<size_t>(mode_->packets), mode_->packet_size);
    else u->length = mode_->urb_bytes;
    return u;
  }

  void deliver(std::vector<uvc::DecodedFrame> frames) {
    if (frames.empty()) return;
    std::lock_guard<std::mutex> g(mu_);
    for (uvc::DecodedFrame &f : frames) {
      if (frames_.size() >= uvc::MAX_QUEUED_FRAMES) continue;
      const int64_t ts_us = f.ts_ns / 1000;
      clock_->add({ts_us, f.sequence, f.meta, f.meta_error});
      StreamFrame sf;
      sf.ts_ns = ts_us * 1000;
      sf.sequence = f.sequence;
      sf.error = f.error;
      if (!f.error) sf.payload = std::move(f.data);
      frames_.push_back(std::move(sf));
    }
    cv_.notify_all();
  }

  void reap_loop() {
    const depz::threads::Named thread_name(depz::threads::kUsb);
    Transport &t = camera_->transport();
    std::deque<Urb *> held = held_;
    std::optional<std::chrono::steady_clock::time_point> refused_at;  // since when it has had none
    try {
      while (!stop_) {
        Urb *urb = t.reap(held.empty() ? DEMUX_WAIT_MS : RESUBMIT_MS);
        if (urb != nullptr) {
          inflight_.erase(urb);
          if (urb->status == -ENODEV || urb->status == -ESHUTDOWN) throw UsbOsError(-urb->status, "the camera is gone");
          if (urb->status == -ENOENT || urb->status == -ECONNRESET) continue;  // discarded
          if (urb->status < 0) decoder_->mark_error();
          if (urb->iso) {
            for (size_t i = 0; i < urb->packets.size(); i++)
              decoder_->iso_packet(urb->packet(i), urb->packets[i].second, urb->host_ns);
          } else {
            decoder_->bulk_transfer(urb->data, static_cast<size_t>(urb->buffer_length()), urb->host_ns);
          }
          deliver(decoder_->take());
          held.push_back(urb);
        }
        while (!held.empty() && !stop_) {
          try {
            t.submit(*held.front());  // the same URB again (its kernel struct and buffer rebuilt)
          } catch (const UsbOsError &e) {
            if (e.err == ENOMEM && inflight_.size() >= least()) {
              held.pop_front();  // the queue is deep enough without it: one URB fewer from now on
              continue;
            }
            // no unbroken piece of memory for a moment (a phone)
            const auto now = std::chrono::steady_clock::now();
            if (!refused_at) refused_at = now;
            if (e.err != ENOMEM || now - *refused_at >= NO_MEMORY) throw;
            break;
          }
          inflight_.insert(held.front());
          held.pop_front();
          refused_at.reset();
        }
      }
    } catch (const UsbOsError &e) {
      std::lock_guard<std::mutex> g(mu_);
      error_ = uvc::usb_error(e.err, "stream", camera_->device(), true);
    } catch (const DepzError &e) {
      std::lock_guard<std::mutex> g(mu_);
      error_ = e;
    } catch (const std::exception &e) {
      std::lock_guard<std::mutex> g(mu_);
      error_ = DepzError(DEPZ_E_IO_ERROR, std::string("the USB stream failed: ") + e.what());
    }
    std::lock_guard<std::mutex> g(mu_);
    ended_ = true;
    cv_.notify_all();
  }

  void teardown() {
    std::lock_guard<std::mutex> once(teardown_mu_);
    if (!camera_) return;
    Transport &t = camera_->transport();
    for (Urb *u : inflight_) {
      try {
        t.discard(*u);
      } catch (const UsbOsError &) {
      }
    }
    // every URB in flight reaped before its memory goes: the kernel writes a reaped URB's
    // fields into it (another stream's reap on the same descriptor would otherwise)
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (!inflight_.empty() && std::chrono::steady_clock::now() < until) {
      Urb *u = nullptr;
      try {
        u = t.reap(200);
      } catch (const UsbOsError &) {
        break;  // the descriptor is gone: the kernel freed its URBs
      }
      if (u != nullptr) inflight_.erase(u);
    }
    bool leak = !inflight_.empty();
    try {
      if (alt_set_ || (camera_->uvc().iso() && !claimed_.empty())) {
        set_alt(0);
      } else if (!camera_->uvc().iso() && !claimed_.empty() && mode_) {
        camera_->control(uvc::STD_OUT_ENDPOINT, uvc::REQ_CLEAR_FEATURE, 0, static_cast<uint16_t>(mode_->endpoint), {}, 0);
      }
    } catch (const std::exception &) {
      // alternate setting 0 refused: the stream stops anyway
    }
    for (auto it = claimed_.rbegin(); it != claimed_.rend(); ++it) camera_->unclaim(*it);
    claimed_.clear();
    // the URBs' memory is freed only after the descriptor's last holder closed it, or after
    // they were reaped above: keep them with the camera until then
    {
      std::lock_guard<std::mutex> g(mu_);
      ended_ = true;
      cv_.notify_all();
    }
    {
      Registry &reg = registry();
      std::lock_guard<std::mutex> g(reg.mu);
      auto it = reg.clocks.find(req_.os_id);
      if (it != reg.clocks.end() && it->second.lock() == clock_) reg.clocks.erase(it);
    }
    camera_.reset();
    if (leak) {
      // still in flight after the wait (a device that does not answer): kept for the process's life
      static std::mutex graveyard_mu;
      static auto *graveyard = new std::vector<std::unique_ptr<Urb>>();
      std::lock_guard<std::mutex> g(graveyard_mu);
      for (auto &u : urbs_) graveyard->push_back(std::move(u));
    }
    urbs_.clear();
    inflight_.clear();
    give_back();
  }

  std::shared_ptr<UsbCamera> camera_;
  StreamRequest req_;
  int speed_ = 0;
  std::vector<int> claimed_;
  std::optional<uvc::Negotiated> mode_;
  std::unique_ptr<uvc::PayloadDecoder> decoder_;
  bool alt_set_ = false;
  int64_t counted_ = 0;  // of queue_memory()
  std::vector<std::unique_ptr<Urb>> urbs_;
  std::set<Urb *> inflight_;
  std::deque<Urb *> held_;  // to submit when the reaper starts: the kernel had no memory for them
  std::shared_ptr<StreamClock> clock_;
  std::thread thread_;
  std::atomic<bool> stop_{false};
  std::mutex mu_, teardown_mu_;
  std::condition_variable cv_;
  std::deque<StreamFrame> frames_;
  std::optional<DepzError> error_;
  bool ended_ = false;
};

// ---- controls ------------------------------------------------------------------------

class UsbControls final : public CameraControls {
 public:
  explicit UsbControls(std::shared_ptr<UsbCamera> camera) : camera_(std::move(camera)) {
    camera_->claim(camera_->uvc().vc_interface);
  }
  ~UsbControls() override { close(); }

  std::optional<int64_t> get(const std::string &name) override {
    std::lock_guard<std::mutex> lock(mu_);
    if (!camera_) return std::nullopt;
    const auto req = uvc::control_request(camera_->uvc(), name);
    if (!req) return std::nullopt;
    Bytes raw;
    try {
      raw = camera_->control(uvc::CLASS_IN, uvc::GET_CUR, req->w_value, req->w_index, {},
                             static_cast<uint16_t>(req->size));
    } catch (const UsbOsError &) {
      return std::nullopt;
    }
    if (static_cast<int>(raw.size()) < req->size) return std::nullopt;
    auto le = [&](size_t from, size_t n, bool is_signed) {
      uint64_t v = 0;
      for (size_t k = 0; k < n; k++) v |= static_cast<uint64_t>(static_cast<uint8_t>(raw[from + k])) << (8 * k);
      if (is_signed && n < 8 && (v >> (8 * n - 1)) & 1) v |= ~uint64_t{0} << (8 * n);
      return static_cast<int64_t>(v);
    };
    if (req->half >= 0) return le(static_cast<size_t>(req->half), 4, true);
    const int64_t v = le(0, static_cast<size_t>(req->size), req->is_signed);
    if (name == "auto_exposure") return uvc::ae_uvc_to_v4l2(v);
    return v;
  }

  bool set(const std::string &name, int64_t value) override {
    std::lock_guard<std::mutex> lock(mu_);
    if (!camera_) return false;
    const ControlRow *row = control_row(name);
    if (row == nullptr || row->storage[0] != '\0') return false;  // read only: never a storage control
    const auto req = uvc::control_request(camera_->uvc(), name);
    if (!req) return false;
    int64_t v = value;
    if (name == "auto_exposure") {
      const auto m = uvc::ae_v4l2_to_uvc(value);
      if (!m) return false;
      v = *m;
    }
    const int bits = 8 * req->size;
    if (bits < 64) {
      const int64_t lo = req->is_signed ? -(int64_t{1} << (bits - 1)) : 0;
      const int64_t hi = req->is_signed ? (int64_t{1} << (bits - 1)) - 1 : (int64_t{1} << bits) - 1;
      if (v < lo || v > hi) return false;
    }
    Bytes payload;
    for (int k = 0; k < req->size; k++) payload.push_back(static_cast<char>((static_cast<uint64_t>(v) >> (8 * k)) & 0xFF));
    try {
      camera_->control(uvc::CLASS_OUT, uvc::SET_CUR, req->w_value, req->w_index, payload, 0);
    } catch (const UsbOsError &) {
      return false;
    }
    return true;
  }

  void close() override {
    std::lock_guard<std::mutex> lock(mu_);
    if (!camera_) return;
    camera_->unclaim(camera_->uvc().vc_interface);
    camera_.reset();
  }

 private:
  std::mutex mu_;  // a close while another thread reads or writes a control
  std::shared_ptr<UsbCamera> camera_;
};

}  // namespace

std::unique_ptr<CaptureStream> open_stream(const StreamRequest &r) {
  return std::make_unique<UsbStream>(camera_for(r.os_id), r);
}

std::unique_ptr<FrameClock> open_frame_clock(const std::string &os_id) {
  Registry &reg = registry();
  std::lock_guard<std::mutex> g(reg.mu);
  auto it = reg.clocks.find(os_id);
  if (it == reg.clocks.end()) return nullptr;
  auto c = it->second.lock();
  if (!c) return nullptr;
  return std::make_unique<ClockHandle>(std::move(c));
}

std::unique_ptr<CameraControls> open_controls(const std::string &os_id) {
  return std::make_unique<UsbControls>(camera_for(os_id));
}

}  // namespace depz::platform::usbfs
