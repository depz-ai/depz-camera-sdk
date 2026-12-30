// SPDX-License-Identifier: Apache-2.0
//
// The stream of the usbfs backend (platform/usbfs.cpp UsbStream) over a stand-in for the kernel: this
// program alone is linked with --wrap for ioctl and poll, so the backend runs as it is shipped. The
// camera's "node" is a file that holds its descriptors (contracts/usbfs/vectors.json). The stand-in takes
// the URBs, writes their packets into the very buffers it was given, and refuses what a test asks it to:
// what a kernel does that has no memory for a transfer (a phone), or whose camera is unplugged.
// The reference's tests of the same: test_usbfs.py (a_start_with_the_kernel_short_of_memory_waits_for_it).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <fcntl.h>
#include <linux/usbdevice_fs.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "platform/usbfs.hpp"
#include "sources/camera_capture.hpp"
#include "timing/frame_timer.hpp"

using namespace std::chrono_literals;
using depz::detail::DepzError;
using depz::platform::CaptureStream;
using depz::platform::StreamRequest;
using depz::platform::uvc::Bytes;
using nlohmann::json;
using Clock = std::chrono::steady_clock;

namespace {

// Picture i: its own bytes at every place, longer than one URB, so that a swapped, lost or repeated URB shows.
constexpr size_t PICTURE = 40000;
std::string picture(int i) {
  std::string s(PICTURE + static_cast<size_t>(i % 7) * 131, '\0');
  for (size_t k = 0; k < s.size(); k++) s[k] = static_cast<char>((k * 31 + k / 251 + static_cast<size_t>(i) * 97) & 0xFF);
  return s;
}

// Packet i of picture k of a camera with a clock (48 MHz, a Sunplus controller's): 4 packets without data
// that still carry the PTS of the picture before, then the data with its own; 125 us from packet to packet.
constexpr int64_t kPeriodUs = 33333;
constexpr int kBlanking = 4;
uint32_t pts_of(int64_t k) { return static_cast<uint32_t>(k * kPeriodUs * 48 + 5000000); }
uint32_t stc_of(int64_t k, int64_t i) { return pts_of(k) + static_cast<uint32_t>(i * 6000); }
std::string clocked_picture(int i) { return "\xff\xd8" + picture(i) + "\xff\xd9"; }

class Kernel {
 public:
  // What a submit answers: 0 taken, else the errno. The argument: how many submits came before it.
  std::function<int(int)> answer = [](int) { return 0; };

  void reset() {
    std::lock_guard<std::mutex> g(mu_);
    answer = [](int) { return 0; };
    pending_.clear();
    done_.clear();
    submits_ = refused_ = pictures_ = sent_ = 0;
    at_ = 0;
    gone_ = false;
    retry_ = nullptr;
    alt_ = -1;
    claimed_.clear();
    faults_.clear();
    probe_.assign(26, '\0');
    claim_ = alternate_ = 0;
    payload_ = 1000;
    clocked_ = false;
    packet_ = 0;
    hold_ = 0;
  }
  void clocked() {  // the pictures of a camera with a clock from now on
    std::lock_guard<std::mutex> g(mu_);
    clocked_ = true;
  }
  void hold_release(int n) {  // the n-th release of an interface from now on does not return until let_go
    std::lock_guard<std::mutex> g(mu_);
    hold_ = n;
  }
  bool holds() {
    std::lock_guard<std::mutex> g(mu_);
    return holds_;
  }
  void let_go() {
    std::lock_guard<std::mutex> g(mu_);
    holds_ = false;
    cv_.notify_all();
  }
  void refuse(std::function<int(int)> f) {
    std::lock_guard<std::mutex> g(mu_);
    answer = std::move(f);
  }
  void refuse_claims(int err) {
    std::lock_guard<std::mutex> g(mu_);
    claim_ = err;
  }
  void refuse_alternates(int err) {  // the streaming ones: 0 is always taken
    std::lock_guard<std::mutex> g(mu_);
    alternate_ = err;
  }
  void ask_payload(uint32_t bytes) {  // dwMaxPayloadTransferSize of the camera's answers
    std::lock_guard<std::mutex> g(mu_);
    payload_ = bytes;
  }
  void send(int pictures) {  // the camera sends this many more
    std::lock_guard<std::mutex> g(mu_);
    pictures_ += pictures;
    cv_.notify_all();
  }
  void unplug() {
    std::lock_guard<std::mutex> g(mu_);
    gone_ = true;
    for (usbdevfs_urb *u : pending_) finish(u, -ESHUTDOWN);
    pending_.clear();
    cv_.notify_all();
  }
  size_t in_flight() {
    std::lock_guard<std::mutex> g(mu_);
    return pending_.size() + done_.size();
  }
  int submits() {
    std::lock_guard<std::mutex> g(mu_);
    return submits_;
  }
  int refused() {
    std::lock_guard<std::mutex> g(mu_);
    return refused_;
  }
  // Nothing in flight, the interfaces given back, alternate setting 0 (where the camera is still there).
  void check_all_given_back() {
    std::lock_guard<std::mutex> g(mu_);
    CHECK(pending_.empty());
    CHECK(done_.empty());
    CHECK(claimed_.empty());
    if (!gone_) CHECK(alt_ == 0);
    CHECK_MESSAGE(faults_.empty(), (faults_.empty() ? std::string() : faults_.front()));
  }

  Bytes probe() {  // the camera's settings as the last SET left them
    std::lock_guard<std::mutex> g(mu_);
    return probe_;
  }

  int polls() {
    std::lock_guard<std::mutex> g(mu_);
    return polls_;
  }

  int ioctl(int fd, unsigned long request, void *arg) {
    std::unique_lock<std::mutex> g(mu_);
    if (request == USBDEVFS_RELEASEINTERFACE && hold_ > 0 && --hold_ == 0) {
      holds_ = true;
      cv_.notify_all();
      cv_.wait_for(g, 10s, [&] { return !holds_; });
    }
    const int r = answer_ioctl(fd, request, arg);
    if (r >= 0) return r;
    errno = -r;
    return -1;
  }
  int poll(pollfd *p, int timeout_ms) {
    std::unique_lock<std::mutex> g(mu_);
    polls_++;
    cv_.wait_for(g, std::chrono::milliseconds(timeout_ms), [&] {
      if (done_.empty() && !pending_.empty() && sent_ < pictures_) fill();
      return !done_.empty() || gone_;
    });
    p->revents = static_cast<short>((done_.empty() ? 0 : POLLOUT | POLLWRNORM) | (gone_ ? POLLERR | POLLHUP : 0));
    return p->revents != 0 ? 1 : 0;
  }

 private:
  static void put32(Bytes &b, size_t at, uint32_t v) {
    for (size_t k = 0; k < 4; k++) b[at + k] = static_cast<char>((v >> (8 * k)) & 0xFF);
  }
  void fault(const std::string &what) { faults_.push_back(what); }

  int answer_ioctl(int fd, unsigned long request, void *arg) {
    switch (request) {
      case USBDEVFS_GET_SPEED:
        return 3;  // high speed
      case USBDEVFS_GETDRIVER:
        std::strcpy(static_cast<usbdevfs_getdriver *>(arg)->driver, "uvcvideo");
        return gone_ ? -ENODEV : 0;
      case USBDEVFS_DISCONNECT_CLAIM:
        if (gone_) return -ENODEV;
        if (claim_ != 0) return -claim_;
        // (another descriptor's: busy, as the kernel says)
        return claimed_.emplace(static_cast<usbdevfs_disconnect_claim *>(arg)->interface, fd).first->second == fd ? 0
                                                                                                               : -EBUSY;
      case USBDEVFS_RELEASEINTERFACE:
        claimed_.erase(*static_cast<unsigned *>(arg));
        return gone_ ? -ENODEV : 0;
      case USBDEVFS_IOCTL:
        return gone_ ? -ENODEV : 0;
      case USBDEVFS_SETINTERFACE:
        if (gone_) return -ENODEV;
        if (!pending_.empty()) fault("the alternate setting changed with URBs in flight");
        if (alternate_ != 0 && static_cast<usbdevfs_setinterface *>(arg)->altsetting != 0) return -alternate_;
        alt_ = static_cast<int>(static_cast<usbdevfs_setinterface *>(arg)->altsetting);
        return 0;
      case USBDEVFS_CONTROL:
        return control(*static_cast<usbdevfs_ctrltransfer *>(arg));
      case USBDEVFS_SUBMITURB:
        return submit(static_cast<usbdevfs_urb *>(arg));
      case USBDEVFS_DISCARDURB: {
        const auto it = std::find(pending_.begin(), pending_.end(), static_cast<usbdevfs_urb *>(arg));
        if (it == pending_.end()) return -EINVAL;
        finish(*it, -ENOENT);
        pending_.erase(it);
        return 0;
      }
      case USBDEVFS_REAPURBNDELAY:
        if (done_.empty()) return gone_ ? -ENODEV : -EAGAIN;
        *static_cast<void **>(arg) = done_.front();
        done_.pop_front();
        return 0;
      default:
        fault("an ioctl the stand-in does not know: " + std::to_string(request));
        return -ENOTTY;
    }
  }

  // Probe and commit: the camera takes what it is asked for, with its two sizes.
  int control(usbdevfs_ctrltransfer &t) {
    if (gone_) return -ENODEV;
    auto *data = static_cast<char *>(t.data);
    if ((t.bRequestType & 0x80) == 0) {
      if (t.wLength >= 26) probe_.assign(data, 26);
      return t.wLength;
    }
    Bytes b = probe_;
    put32(b, 18, 400000);  // dwMaxVideoFrameSize
    put32(b, 22, payload_);  // dwMaxPayloadTransferSize
    const size_t n = std::min<size_t>(t.wLength, b.size());
    std::memcpy(data, b.data(), n);
    return static_cast<int>(n);
  }

  int submit(usbdevfs_urb *u) {
    const int before = submits_++;
    if (gone_) return -ENODEV;
    if (std::find(pending_.begin(), pending_.end(), u) != pending_.end() ||
        std::find(done_.begin(), done_.end(), u) != done_.end())
      fault("a URB submitted while it is in flight");
    int bytes = 0;
    for (int i = 0; i < u->number_of_packets; i++) bytes += static_cast<int>(u->iso_frame_desc[i].length);
    if (u->type != USBDEVFS_URB_TYPE_ISO || bytes != u->buffer_length || bytes == 0) fault("a URB of the wrong size");
    if (retry_ != nullptr && u->usercontext != retry_) fault("a refused URB was overtaken by another one");
    if (const int err = answer(before)) {
      refused_++;
      retry_ = u->usercontext;
      return -err;
    }
    retry_ = nullptr;
    pending_.push_back(u);
    cv_.notify_all();
    return 0;
  }

  void finish(usbdevfs_urb *u, int status) {
    u->status = status;
    u->actual_length = 0;
    for (int i = 0; i < u->number_of_packets; i++) {
      u->iso_frame_desc[i].actual_length = 0;
      u->iso_frame_desc[i].status = static_cast<unsigned>(status);
    }
    done_.push_back(u);
  }

  // The camera's next packets into the URB that was submitted first.
  void fill() {
    usbdevfs_urb *u = pending_.front();
    pending_.pop_front();
    auto *to = static_cast<char *>(u->buffer);
    for (int i = 0; i < u->number_of_packets; i++) {
      auto &d = u->iso_frame_desc[i];
      d.actual_length = 0;
      d.status = 0;
      if (sent_ < pictures_) {
        const std::string p = clocked_ ? clocked_picture(sent_) : picture(sent_);
        const bool blank = clocked_ && packet_ < kBlanking;
        const size_t header = clocked_ ? 12 : 2;
        const size_t n = blank ? 0 : std::min<size_t>(d.length - header, p.size() - at_);
        const bool last = at_ + n == p.size();
        Bytes h(header, '\0');
        h[0] = static_cast<char>(header);
        h[1] = static_cast<char>(0x80 | (clocked_ ? 0x0C : 0) | (sent_ & 1) | (last ? 0x02 : 0));
        if (clocked_) {
          put32(h, 2, pts_of(blank ? sent_ - 1 : sent_));
          put32(h, 6, stc_of(sent_, packet_));
        }
        std::memcpy(to, h.data(), header);
        std::memcpy(to + header, p.data() + at_, n);
        d.actual_length = static_cast<unsigned>(n + header);
        packet_ = last ? 0 : packet_ + 1;
        at_ = last ? 0 : at_ + n;
        if (last) sent_++;
      }
      to += d.length;
    }
    u->status = 0;
    u->actual_length = u->buffer_length;
    done_.push_back(u);
  }

  std::mutex mu_;
  std::condition_variable cv_;
  std::deque<usbdevfs_urb *> pending_, done_;
  int submits_ = 0, refused_ = 0, pictures_ = 0, sent_ = 0, alt_ = -1;
  int polls_ = 0;  // of the whole program
  size_t at_ = 0;
  bool gone_ = false;
  int claim_ = 0, alternate_ = 0;  // the errno refused with, 0: taken
  uint32_t payload_ = 1000;
  void *retry_ = nullptr;  // the URB refused last
  std::map<unsigned, int> claimed_;  // the interface, the descriptor that has it
  bool clocked_ = false, holds_ = false;
  int packet_ = 0, hold_ = 0;
  std::vector<std::string> faults_;
  Bytes probe_;
};

Kernel &kernel() {
  static Kernel k;
  return k;
}

// A camera's node: a file with its descriptors.
struct Node {
  std::string path;
  // fast: a camera of this family whose firmware adds the fast modes ("": the vectors' plain one)
  explicit Node(const std::string &fast = "") {
    const char *dir = std::getenv("DEPZ_CONTRACTS_DIR");
    REQUIRE_MESSAGE((dir != nullptr && *dir != '\0'), "DEPZ_CONTRACTS_DIR is not set");
    static const json vectors = [&] {
      std::ifstream f(std::string(dir) + "/usbfs/vectors.json");
      REQUIRE(f.good());
      return json::parse(f);
    }();
    const std::string hex =
        (fast.empty() ? vectors.at("camera") : vectors.at("fast_modes").at(fast)).at("descriptors_hex").get<std::string>();
    char name[] = "/tmp/depz-usb-stream-XXXXXX";
    const int fd = ::mkstemp(name);
    REQUIRE(fd >= 0);
    path = name;
    std::string blob;
    for (size_t i = 0; i + 1 < hex.size(); i += 2) blob += static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16));
    const ssize_t n = ::write(fd, blob.data(), blob.size());
    ::close(fd);
    REQUIRE(n == static_cast<ssize_t>(blob.size()));
    kernel().reset();
  }
  ~Node() { ::unlink(path.c_str()); }
  Node(const Node &) = delete;
  Node &operator=(const Node &) = delete;

  std::unique_ptr<CaptureStream> open(int width = 1280, int height = 360, double fps = 30) const {
    StreamRequest r;
    r.os_id = path;
    r.width = width;
    r.height = height;
    r.fps = fps;
    r.mode_slug = "640x360@30/MJPG/stereo";
    return depz::platform::usbfs::open_stream(r);
  }
};

// The next n pictures are first, first + 1, ...: whole, in order, none twice.
void take(CaptureStream &s, int first, int n) {
  const auto until = Clock::now() + 10s;
  for (int i = first; i < first + n;) {
    REQUIRE(Clock::now() < until);
    const auto f = s.next(200);
    if (!f) continue;
    REQUIRE_FALSE(f->error);
    REQUIRE(f->sequence == i);
    REQUIRE((f->payload == picture(i)));  // the bytes are not printed
    i++;
  }
}

std::optional<DepzError> ended(CaptureStream &s, Clock::duration within) {
  const auto until = Clock::now() + within;
  while (Clock::now() < until) {
    try {
      (void)s.next(50);
    } catch (const DepzError &e) {
      return e;
    }
  }
  return std::nullopt;
}

int errno_of(const DepzError &e) { return json::parse(e.details()).value("errno", 0); }

bool within(Clock::duration limit, const std::function<bool()> &what) {
  const auto until = Clock::now() + limit;
  while (!what()) {
    if (Clock::now() >= until) return false;
    std::this_thread::sleep_for(1ms);
  }
  return true;
}

// How many URBs a stream has in flight (the mode's).
size_t urbs_of_a_stream() {
  static const size_t n = [] {
    Node node;
    auto s = node.open();
    return kernel().in_flight();
  }();
  return n;
}

std::function<int(int)> refuse_from(int first, int count, int err) {
  return [=](int before) { return before >= first && before < first + count ? err : 0; };
}

}  // namespace

extern "C" {
int __real_ioctl(int fd, unsigned long request, ...);
int __wrap_ioctl(int fd, unsigned long request, ...);
int __wrap_poll(pollfd *p, nfds_t n, int timeout_ms);
int __wrap___poll_chk(pollfd *p, nfds_t n, int timeout_ms, size_t size);  // poll's name with _FORTIFY_SOURCE

int __wrap_ioctl(int fd, unsigned long request, ...) {
  va_list ap;
  va_start(ap, request);
  void *arg = va_arg(ap, void *);
  va_end(ap);
  if (_IOC_TYPE(request) != 'U') return __real_ioctl(fd, request, arg);
  return kernel().ioctl(fd, request, arg);
}
int __wrap_poll(pollfd *p, nfds_t, int timeout_ms) { return kernel().poll(p, timeout_ms); }
int __wrap___poll_chk(pollfd *p, nfds_t, int timeout_ms, size_t) { return kernel().poll(p, timeout_ms); }
}

TEST_CASE("every URB taken: the pictures come whole and in order, the stop leaves nothing behind") {
  Node node;
  auto s = node.open();
  REQUIRE(kernel().in_flight() >= 5);
  for (int at = 0; at < 60; at += 20) {
    kernel().send(20);
    take(*s, at, 20);
  }
  CHECK(kernel().refused() == 0);
  s->close();
  kernel().check_all_given_back();
  CHECK(kernel().polls() > 0);  // else the linker did not put the stand-in in place
  CHECK(ended(*s, 1s).has_value());  // a closed stream has ended
}

TEST_CASE("a stream in a fast mode: the camera is asked for the mode's own frame interval, and its pictures come") {
  // the reference: test_fast_modes.py, test_usbfs.py; the numbers: the firmware's descriptors (100 ns units)
  struct Row {
    const char *family;
    int width, height;
    double fps;
    uint8_t frame;  // bFrameIndex
    uint32_t interval;
  };
  const Row rows[] = {{"varius", 1280, 360, 90, 12, 111111}, {"varius", 2560, 720, 60, 7, 166666},
                      {"varius", 2560, 720, 30, 7, 333333},  {"varius", 1280, 360, 30, 9, 333333},
                      {"minima", 1280, 360, 90, 13, 111111}, {"minima", 2560, 720, 60, 1, 166666},
                      {"minima", 2560, 720, 30, 1, 333333}};
  for (const Row &row : rows) {
    CAPTURE(row.family);
    CAPTURE(row.width);
    CAPTURE(row.fps);
    Node node(row.family);
    auto s = node.open(row.width, row.height, row.fps);
    const Bytes asked = kernel().probe();  // the commit is the last SET
    REQUIRE(asked.size() == 26);
    const auto byte = [&](size_t i) { return static_cast<uint32_t>(static_cast<uint8_t>(asked[i])); };
    CHECK(byte(2) == 1);  // the MJPEG format
    CHECK(byte(3) == row.frame);
    CHECK((byte(4) | byte(5) << 8 | byte(6) << 16 | byte(7) << 24) == row.interval);
    kernel().send(3);
    take(*s, 0, 3);
    s->close();
    kernel().check_all_given_back();
  }
}

TEST_CASE("no memory for the first URBs, or for some of them: the start waits, all are in flight in the end") {
  const int n = static_cast<int>(urbs_of_a_stream());
  for (const int taken : {0, 1, 3, n - 1}) {
    for (const int refused : {1, 5, 12}) {
      CAPTURE(taken);
      CAPTURE(refused);
      Node node;
      kernel().refuse(refuse_from(taken, refused, ENOMEM));
      kernel().send(12);  // they come as soon as a URB is there for them
      auto s = node.open();
      take(*s, 0, 12);
      REQUIRE(within(5s, [&] { return kernel().in_flight() == static_cast<size_t>(n); }));
      CHECK(kernel().refused() == refused);
      kernel().send(20);
      take(*s, 12, 20);
      s->close();
      kernel().check_all_given_back();
    }
  }
}

TEST_CASE("no memory for a moment while the stream runs: it goes on, no picture mixed up") {
  Node node;
  auto s = node.open();
  const size_t n = kernel().in_flight();
  kernel().send(10);
  take(*s, 0, 10);
  const int from = kernel().submits();
  kernel().refuse(refuse_from(from, 8, ENOMEM));
  kernel().send(20);
  take(*s, 10, 20);
  REQUIRE(within(5s, [&] { return kernel().refused() == 8 && kernel().in_flight() == n; }));
  s->close();
  kernel().check_all_given_back();
}

TEST_CASE("no memory for good: the stream ends after two seconds and says what to do") {
  for (const int taken : {0, 3}) {
    CAPTURE(taken);
    Node node;
    kernel().refuse(refuse_from(taken, 1 << 30, ENOMEM));
    const auto t0 = Clock::now();
    auto s = node.open();
    CHECK(Clock::now() - t0 < 1500ms);  // the open itself does not wait
    const auto e = ended(*s, 8s);
    const auto took = Clock::now() - t0;
    REQUIRE(e.has_value());
    CHECK(took >= 1900ms);
    CHECK(took < 6s);
    CHECK(e->code() == DEPZ_E_IO_ERROR);
    CHECK(errno_of(*e) == ENOMEM);
    CHECK(std::string(e->what()).find("close other apps") != std::string::npos);
    CHECK(kernel().in_flight() == static_cast<size_t>(taken));
    s->close();
    kernel().check_all_given_back();
  }
}

TEST_CASE("a stop while URBs wait for memory, also with a program in next()") {
  for (const int taken : {0, 3}) {
    for (const int after_ms : {0, 7, 25}) {
      CAPTURE(taken);
      CAPTURE(after_ms);
      Node node;
      kernel().refuse(refuse_from(taken, 1 << 30, ENOMEM));
      auto s = node.open();
      bool over = false;
      std::thread program([&] { over = ended(*s, 5s).has_value(); });
      std::this_thread::sleep_for(std::chrono::milliseconds(after_ms));
      const auto t0 = Clock::now();
      s->close();
      CHECK(Clock::now() - t0 < 1500ms);
      program.join();
      CHECK(over);
      kernel().check_all_given_back();
    }
  }
}

TEST_CASE("the camera unplugged while URBs wait for memory") {
  for (const int taken : {0, 3}) {
    for (const bool asked : {true, false}) {  // the program sees the error, or just drops the stream
      CAPTURE(taken);
      CAPTURE(asked);
      Node node;
      kernel().refuse(refuse_from(taken, 1 << 30, ENOMEM));
      auto s = node.open();
      std::this_thread::sleep_for(5ms);
      kernel().unplug();
      if (asked) {
        const auto t0 = Clock::now();
        const auto e = ended(*s, 5s);
        REQUIRE(e.has_value());
        CHECK(Clock::now() - t0 < 1500ms);  // not after the two seconds of a lack of memory
        CHECK(e->code() == DEPZ_E_CAPTURE_STOPPED);
        CHECK((errno_of(*e) == ENODEV || errno_of(*e) == ESHUTDOWN));
      }
      const auto t0 = Clock::now();
      s.reset();
      CHECK(Clock::now() - t0 < 1500ms);
      kernel().check_all_given_back();
    }
  }
}

TEST_CASE("a stream the system refuses: each step's error has its own code, nothing stays claimed") {
  // the reference: test_usbfs.py test_a_stream_the_system_refuses, test_a_mode_too_large_for_the_bus_...
  struct Row {
    const char *step;
    int err;
    depz_status code;
  };
  for (const Row &row : {Row{"claim", EBUSY, DEPZ_E_CAMERA_BUSY}, Row{"claim", EACCES, DEPZ_E_CAMERA_PERMISSION_DENIED},
                         Row{"claim", ENODEV, DEPZ_E_CAMERA_NOT_FOUND}, Row{"alternate", ENOSPC, DEPZ_E_USB_BANDWIDTH},
                         Row{"submit", ENOSPC, DEPZ_E_USB_BANDWIDTH}, Row{"submit", EIO, DEPZ_E_IO_ERROR},
                         Row{"payload", 0, DEPZ_E_USB_BANDWIDTH}}) {
    CAPTURE(row.step);
    CAPTURE(row.err);
    Node node;
    const std::string step = row.step;
    if (step == "claim") kernel().refuse_claims(row.err);
    else if (step == "alternate") kernel().refuse_alternates(row.err);
    else if (step == "submit") kernel().refuse(refuse_from(0, 1, row.err));
    else kernel().ask_payload(1000000);  // more per interval than any alternate setting carries
    std::optional<DepzError> refused;
    try {
      auto s = node.open();
    } catch (const DepzError &e) {
      refused = e;
    }
    REQUIRE(refused.has_value());
    CHECK(refused->code() == row.code);
    const json details = json::parse(refused->details());
    if (row.err != 0) CHECK(details.at("errno") == row.err);
    if (row.code == DEPZ_E_USB_BANDWIDTH) CHECK(details.at("os_id") == node.path);
    if (step == "claim") CHECK(kernel().in_flight() == 0);
    else kernel().check_all_given_back();
  }
}

TEST_CASE("an open while the last user closes: the camera is opened again, the new stream runs") {
  // the reference: test_an_open_while_the_last_user_closes_opens_the_camera_again
  for (int round = 0; round < 12; round++) {
    CAPTURE(round);
    // the last user is held in its release of the first interface, of the second; or not at all: a race
    const int hold = round < 6 ? 1 + round % 2 : 0;
    // the last user is a control handle, else a stream (held only: two streams of one camera at a time
    // are not kept apart by the backend, as the reference's)
    const bool controls = hold == 0 || round % 4 >= 2;
    Node node;
    std::unique_ptr<CaptureStream> old = controls ? nullptr : node.open();
    std::unique_ptr<depz::platform::CameraControls> old_controls =
        controls ? depz::platform::usbfs::open_controls(node.path) : nullptr;
    kernel().hold_release(controls ? std::min(hold, 1) : hold);
    std::thread closing([&] {
      old.reset();
      old_controls.reset();
    });
    if (hold > 0) CHECK(within(5s, [] { return kernel().holds(); }));
    std::unique_ptr<CaptureStream> now;
    std::optional<DepzError> refused;
    std::atomic<bool> begun{false};
    std::thread opening([&] {
      begun = true;
      try {
        now = node.open();
      } catch (const DepzError &e) {
        refused = e;
      }
    });
    CHECK(within(5s, [&] { return begun.load(); }));
    if (hold > 0) std::this_thread::sleep_for(2ms);  // (into the open: it waits for the interface)
    kernel().let_go();
    closing.join();
    opening.join();
    CHECK_MESSAGE(!refused, (refused ? refused->what() : ""));
    if (now) {
      kernel().send(2);
      take(*now, 0, 2);
      now->close();
    }
    kernel().check_all_given_back();
  }
}

namespace {

// A capture on the usbfs backend's own stream and clock, over the stand-in kernel.
depz::sources::CaptureOptions stand_in_options(const Node &node, std::function<void(const depz::recording::RecFrame &)> to) {
  depz::sources::CaptureOptions o;
  o.node = node.path;
  o.serial = "RRX6L1PSJ4";
  o.mode_slug = "640x360@30/MJPG/stereo";
  o.camera_family = "varius";
  o.width = 1280;
  o.height = 360;
  o.fps = 30;
  o.open_stream = depz::platform::usbfs::open_stream;
  o.open_frame_clock = depz::platform::usbfs::open_frame_clock;
  o.fanout = std::move(to);
  return o;
}

}  // namespace

TEST_CASE("frames, times and timing through a whole usbfs source: the header records time each frame") {
  // the reference: test_usbfs_source.py (there against a replay of a recording)
  constexpr int kFrames = 10;
  Node node;
  kernel().clocked();
  std::mutex mu;
  std::vector<depz::recording::RecFrame> got;
  const auto count = [&] {
    std::lock_guard<std::mutex> g(mu);
    return got.size();
  };
  depz::sources::CameraCapture cap(stand_in_options(node, [&](const depz::recording::RecFrame &f) {
    std::lock_guard<std::mutex> g(mu);
    got.push_back(f);
  }));
  cap.open();
  CHECK(cap.has_camera_clock());
  const auto start = Clock::now();
  for (int k = 0; k < kFrames; k++) {  // at the camera's own rate: its clock is matched with the host's
    std::this_thread::sleep_until(start + std::chrono::microseconds(k * kPeriodUs));
    kernel().send(1);
  }
  CHECK(within(5s, [&] { return count() == kFrames; }));
  CHECK(cap.has_camera_clock());
  cap.close();
  REQUIRE(got.size() == kFrames);

  depz::timing::FrameTimer timer("varius", "MJPG", 360, true, static_cast<int64_t>(1e9 / 30));
  int by_camera = 0;
  for (int k = 0; k < kFrames; k++) {
    CAPTURE(k);
    const auto &f = got[static_cast<size_t>(k)];
    CHECK((f.payload == clocked_picture(k)));  // the bytes are not printed
    CHECK(f.sequence == k + 1);  // the frames read, from 1
    REQUIRE(f.device);
    CHECK(f.device->sequence == k);
    CHECK(f.device->pts == pts_of(k));
    CHECK(f.device->first_data_stc == stc_of(k, kBlanking));
    // pts: the host's time of the frame's first packet, in microseconds
    CHECK(f.pts_us - got[0].pts_us == (f.device->buffer_ns - got[0].device->buffer_ns) / 1000);
    REQUIRE(f.timing);
    // the timing is what a timer makes of the same records
    const auto want = timer.frame(k, f.timing->exposure_end_ns, &*f.device, f.timing->utc_offset_ns);
    CHECK(f.timing->time_source == want.time_source);
    if (want.time_source != "device_clock") continue;
    by_camera++;
    CHECK(f.timing->exposure_start_ns == want.exposure_start_ns);
    CHECK(f.timing->exposure_end_ns == want.exposure_end_ns);
    CHECK(f.timing->row_time_ns == want.row_time_ns);
    CHECK(f.timing->timestamp_uncertainty_ns == want.timestamp_uncertainty_ns);
  }
  CHECK(by_camera >= 4);
  kernel().check_all_given_back();
}

TEST_CASE("another error than a lack of memory is reported at once") {
  SUBCASE("at the start, with none or some taken") {
    for (const int taken : {0, 3}) {
      CAPTURE(taken);
      Node node;
      kernel().refuse(refuse_from(taken, 1 << 30, EIO));
      const auto t0 = Clock::now();
      std::optional<DepzError> e;
      try {
        (void)node.open();
      } catch (const DepzError &x) {
        e = x;
      }
      REQUIRE(e.has_value());
      CHECK(Clock::now() - t0 < 1500ms);
      CHECK(e->code() == DEPZ_E_IO_ERROR);
      CHECK(errno_of(*e) == EIO);
      kernel().check_all_given_back();
    }
  }
  SUBCASE("after a lack of memory") {
    Node node;
    kernel().refuse([](int before) { return before < 3 ? 0 : before < 5 ? ENOMEM : EIO; });
    const auto t0 = Clock::now();
    auto s = node.open();
    const auto e = ended(*s, 5s);
    REQUIRE(e.has_value());
    CHECK(Clock::now() - t0 < 1500ms);
    CHECK(e->code() == DEPZ_E_IO_ERROR);
    CHECK(errno_of(*e) == EIO);
    s->close();
    kernel().check_all_given_back();
  }
}
