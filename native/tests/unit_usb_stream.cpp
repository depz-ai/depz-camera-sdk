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
  }
  void refuse(std::function<int(int)> f) {
    std::lock_guard<std::mutex> g(mu_);
    answer = std::move(f);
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

  int polls() {
    std::lock_guard<std::mutex> g(mu_);
    return polls_;
  }

  int ioctl(unsigned long request, void *arg) {
    std::lock_guard<std::mutex> g(mu_);
    const int r = answer_ioctl(request, arg);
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

  int answer_ioctl(unsigned long request, void *arg) {
    switch (request) {
      case USBDEVFS_GET_SPEED:
        return 3;  // high speed
      case USBDEVFS_GETDRIVER:
        std::strcpy(static_cast<usbdevfs_getdriver *>(arg)->driver, "uvcvideo");
        return gone_ ? -ENODEV : 0;
      case USBDEVFS_DISCONNECT_CLAIM:
        if (gone_) return -ENODEV;
        claimed_.insert(static_cast<usbdevfs_disconnect_claim *>(arg)->interface);
        return 0;
      case USBDEVFS_RELEASEINTERFACE:
        claimed_.erase(*static_cast<unsigned *>(arg));
        return gone_ ? -ENODEV : 0;
      case USBDEVFS_IOCTL:
        return gone_ ? -ENODEV : 0;
      case USBDEVFS_SETINTERFACE:
        if (gone_) return -ENODEV;
        if (!pending_.empty()) fault("the alternate setting changed with URBs in flight");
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
    put32(b, 22, 1000);    // dwMaxPayloadTransferSize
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
        const std::string p = picture(sent_);
        const size_t n = std::min<size_t>(d.length - 2, p.size() - at_);
        const bool last = at_ + n == p.size();
        to[0] = 2;
        to[1] = static_cast<char>(0x80 | (sent_ & 1) | (last ? 0x02 : 0));
        std::memcpy(to + 2, p.data() + at_, n);
        d.actual_length = static_cast<unsigned>(n + 2);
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
  void *retry_ = nullptr;  // the URB refused last
  std::set<unsigned> claimed_;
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
  Node() {
    const char *dir = std::getenv("DEPZ_CONTRACTS_DIR");
    REQUIRE_MESSAGE((dir != nullptr && *dir != '\0'), "DEPZ_CONTRACTS_DIR is not set");
    static const std::string hex = [&] {
      std::ifstream f(std::string(dir) + "/usbfs/vectors.json");
      REQUIRE(f.good());
      return json::parse(f).at("camera").at("descriptors_hex").get<std::string>();
    }();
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

  std::unique_ptr<CaptureStream> open() const {
    StreamRequest r;
    r.os_id = path;
    r.width = 1280;
    r.height = 360;
    r.fps = 30;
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
  return kernel().ioctl(request, arg);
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
