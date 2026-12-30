// SPDX-License-Identifier: Apache-2.0
//
// The camera clock's node on Linux (platform/linux_v4l2: UvcMetaReader, find_meta_node) without a camera:
// the node is a file of the test's own, mapped as the kernel's buffers are, and this program's ioctl and
// poll (set by the linker, as in unit_usb_stream.cpp) answer as uvcvideo's metadata node does. The
// reference: tests/test_frame_timing.py (the metadata node and its buffers).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdarg>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include "common/abi.hpp"
#include "platform/linux_v4l2.hpp"

namespace fs = std::filesystem;
using depz::detail::DepzError;
using depz::platform::UvcMetaReader;

namespace {

constexpr uint32_t kKernelBytes = 10240;  // the kernel's own metadata buffer

// A folder of the test's own, taken away at the end.
struct Folder {
  fs::path path;
  Folder() {
    std::string t = (fs::temp_directory_path() / "depz-uvc-meta-XXXXXX").string();
    REQUIRE(::mkdtemp(t.data()) != nullptr);
    path = t;
  }
  ~Folder() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
  Folder(const Folder &) = delete;
  Folder &operator=(const Folder &) = delete;
};

struct Record {
  int64_t ts_us;
  uint32_t sequence;
  std::string data;
  bool error = false;
};

struct Node {
  int create_errno = 0;   // what VIDIOC_CREATE_BUFS is refused with
  uint32_t first = 0;     // the index of the first buffer it makes
  uint32_t format = V4L2_META_FMT_UVC;
  std::deque<Record> records;  // the camera's next
  // what was asked
  uint32_t length = 0, count = 0;
  bool created = false, requested = false, streaming = false;
  std::set<uint32_t> queued;
  int fd = -1, polls = 0;

  int answer(int from, unsigned long request, void *arg) {
    fd = from;
    if (request == VIDIOC_G_FMT) {
      static_cast<v4l2_format *>(arg)->fmt.meta.dataformat = format;
      return 0;
    }
    if (request == VIDIOC_CREATE_BUFS) {
      auto &c = *static_cast<v4l2_create_buffers *>(arg);
      if (create_errno != 0) return -create_errno;
      if (c.format.type != V4L2_BUF_TYPE_META_CAPTURE || c.format.fmt.meta.dataformat != V4L2_META_FMT_UVC ||
          c.memory != V4L2_MEMORY_MMAP)
        return -EINVAL;
      created = true;
      length = std::max(c.format.fmt.meta.buffersize, kKernelBytes);
      count = c.count;
      c.index = first;
      return 0;
    }
    if (request == VIDIOC_REQBUFS) {
      requested = true;
      length = kKernelBytes;
      count = static_cast<v4l2_requestbuffers *>(arg)->count;
      first = 0;
      return 0;
    }
    if (request == VIDIOC_STREAMON || request == VIDIOC_STREAMOFF) {
      streaming = request == VIDIOC_STREAMON;
      return 0;
    }
    auto &b = *static_cast<v4l2_buffer *>(arg);
    if (request == VIDIOC_QUERYBUF) {
      if (b.index < first || b.index >= first + count) return -EINVAL;
      b.length = length;
      b.m.offset = b.index * 65536;
      return 0;
    }
    if (request == VIDIOC_QBUF) {
      queued.insert(b.index);
      return 0;
    }
    if (request == VIDIOC_DQBUF) {
      if (records.empty() || queued.empty()) return -EAGAIN;
      const Record r = records.front();
      records.pop_front();
      b.index = *queued.begin();
      queued.erase(queued.begin());
      b.sequence = r.sequence;
      b.timestamp.tv_sec = r.ts_us / 1000000;
      b.timestamp.tv_usec = r.ts_us % 1000000;
      b.bytesused = static_cast<uint32_t>(r.data.size());
      b.flags = r.error ? static_cast<uint32_t>(V4L2_BUF_FLAG_ERROR) : 0u;
      if (::pwrite(from, r.data.data(), r.data.size(), b.index * 65536) != static_cast<ssize_t>(r.data.size()))
        return -EIO;
      return 0;
    }
    return -ENOTTY;
  }
};

Node *node = nullptr;

// A reader on `n`: its node a file as large as its buffers.
struct Open {
  Folder dir;
  std::string path;
  explicit Open(Node &n) : path((dir.path / "node").string()) {
    std::ofstream(path).close();
    fs::resize_file(path, 65536 * 16);
    node = &n;
  }
  ~Open() { node = nullptr; }
};

}  // namespace

extern "C" {
int __real_ioctl(int fd, unsigned long request, ...);
int __wrap_ioctl(int fd, unsigned long request, ...);
int __wrap_poll(pollfd *p, nfds_t n, int timeout_ms);
int __wrap___poll_chk(pollfd *p, nfds_t n, int timeout_ms, size_t size);

int __wrap_ioctl(int fd, unsigned long request, ...) {
  va_list ap;
  va_start(ap, request);
  void *arg = va_arg(ap, void *);
  va_end(ap);
  if (node == nullptr) return __real_ioctl(fd, request, arg);
  const int r = node->answer(fd, request, arg);
  if (r >= 0) return r;
  errno = -r;
  return -1;
}
int __wrap_poll(pollfd *p, nfds_t, int) {  // no time passes: what has not come does not come
  if (node != nullptr) node->polls++;
  p->revents = 0;
  return 0;
}
int __wrap___poll_chk(pollfd *p, nfds_t n, int timeout_ms, size_t) { return __wrap_poll(p, n, timeout_ms); }
}

TEST_CASE("the metadata node's buffers: 8 of 64 KiB, or the kernel's own where it makes none of that size") {
  for (const int refused : {0, EINVAL, ENOTTY, ENOMEM, EBUSY}) {
    CAPTURE(refused);
    Node n;
    n.create_errno = refused;
    n.first = 2;  // (a node with buffers of its own already)
    Open at(n);
    if (refused == EBUSY) {  // no reason to try the other way
      try {
        UvcMetaReader r(at.path);
        FAIL("opened");
      } catch (const DepzError &e) {
        CHECK(e.code() == DEPZ_E_IO_ERROR);
      }
      CHECK_FALSE(n.requested);
      continue;
    }
    {
      UvcMetaReader r(at.path);
      CHECK(n.created == (refused == 0));
      CHECK(n.requested == (refused != 0));
      CHECK(n.count == 8);
      CHECK(n.queued.size() == 8);
      CHECK(n.length == (refused == 0 ? 65536 : kKernelBytes));
      CHECK(n.streaming);
      // a whole buffer read back: a frame of 1/3 s at 8300 headers/s, 22 bytes each
      const std::string longest(refused == 0 ? 2766 * 22 : kKernelBytes, 'h');
      n.records.push_back({1000, 7, longest});
      const auto got = r.buffer_for(1000);
      REQUIRE(got);
      CHECK(got->sequence == 7);
      CHECK((got->data == longest));
      CHECK_FALSE(got->overflow);
    }
    CHECK_FALSE(n.streaming);
    CHECK(::fcntl(n.fd, F_GETFD) == -1);  // closed
  }
}

TEST_CASE("a node of another format is not the camera's clock") {
  Node n;
  n.format = v4l2_fourcc('V', 'I', 'V', 'D');
  Open at(n);
  try {
    UvcMetaReader r(at.path);
    FAIL("opened");
  } catch (const DepzError &e) {
    CHECK(e.code() == DEPZ_E_UNSUPPORTED_PLATFORM);
  }
  CHECK(::fcntl(n.fd, F_GETFD) == -1);
}

TEST_CASE("a frame's record is the one with its stamp: older ones are left, a newer one waits for its frame") {
  Node n;
  Open at(n);
  UvcMetaReader r(at.path);
  auto sequence = [&](int64_t ts_us) {
    const auto got = r.buffer_for(ts_us);
    return got ? got->sequence : -1;
  };
  n.records = {{100, 1, "a"}, {200, 2, "b"}, {300, 3, "c"}, {500, 5, "e", true}, {600, 6, "f"}};
  CHECK(sequence(300) == 3);  // frames 1 and 2 were not delivered
  CHECK(sequence(400) == -1);  // its record is missing; the next one's is kept
  const auto kept = r.buffer_for(500);
  REQUIRE(kept);
  CHECK(kept->sequence == 5);
  CHECK(kept->data == "e");
  CHECK(kept->overflow);  // the headers did not fit
  CHECK(sequence(600) == 6);
  CHECK(n.polls == 0);
  CHECK(sequence(700) == -1);  // waited for, once
  CHECK(n.polls == 1);
  for (uint32_t k = 0; k < 20; k++) {  // more than there are buffers: each goes back
    n.records.push_back({1000 + k, 10 + k, std::string(1, static_cast<char>('a' + k))});
    const auto got = r.buffer_for(1000 + k);
    REQUIRE(got);
    CHECK(got->data == std::string(1, static_cast<char>('a' + k)));
  }
  CHECK(n.queued.size() == 8);
  r.close();
  CHECK(sequence(2000) == -1);
}

TEST_CASE("the metadata node is the video node's sibling with index 1, found in sysfs without opening a node") {
  Folder dir;
  const fs::path v4l = dir.path / "class" / "video4linux";
  const auto make = [&](const char *name, const char *interface, const char *index) {
    fs::create_directories(dir.path / interface);
    fs::create_directories(v4l / name);
    fs::create_directory_symlink(dir.path / interface, v4l / name / "device");
    std::ofstream(v4l / name / "index") << index << "\n";
  };
  make("video0", "usb1-1.0", "0");
  make("video1", "usb1-1.0", "1");
  make("video2", "usb1-2.0", "0");
  make("video3", "usb1-2.0", "1");
  make("video4", "usb1-3.0", "0");
  make("video5", "usb1-3.0", "2");
  const std::string root = dir.path.string();
  using depz::platform::find_meta_node;
  CHECK(find_meta_node("/dev/video0", root) == std::optional<std::string>("/dev/video1"));
  CHECK(find_meta_node("/dev/video2", root) == std::optional<std::string>("/dev/video3"));
  CHECK_FALSE(find_meta_node("/dev/video4", root));
  CHECK_FALSE(find_meta_node("/dev/video9", root));
}
