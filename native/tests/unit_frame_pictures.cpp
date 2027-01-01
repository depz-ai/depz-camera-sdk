// SPDX-License-Identifier: Apache-2.0
//
// A grabbed frame's pictures (sources/frame_pictures.hpp): decoded when first asked for, once, by
// however many threads ask; an eye copied once; damage told once. Counted, never timed.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <atomic>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "common/abi.hpp"
#include "sources/frame_pictures.hpp"

using depz::sources::Bgr;
using depz::sources::FramePictures;
using depz::sources::PictureView;

namespace {

// YUYV, 8 x 2, brighter to the right.
std::string ramp() {
  std::string yuyv(8 * 2 * 2, '\x80');
  for (size_t i = 0; i < 16; i++) yuyv[i * 2] = static_cast<char>(16 + 28 * (i % 8));
  return yuyv;
}

FramePictures::Geometry yuyv(bool stereo = true) {
  FramePictures::Geometry g;
  g.fourcc = "YUYV";
  g.width = 8;
  g.height = 2;
  g.stereo = stereo;
  return g;
}

bool same(const PictureView &a, const PictureView &b) {
  if (a.width != b.width || a.height != b.height) return false;
  for (int32_t y = 0; y < a.height; y++)
    if (std::memcmp(a.data + y * a.stride, b.data + y * b.stride, static_cast<size_t>(a.width) * 3) != 0) return false;
  return true;
}

}  // namespace

TEST_CASE("nothing is decoded until a picture is asked for; then once, an eye copied once") {
  int decoded = 0, damaged = 0;
  FramePictures p(yuyv(), true, {[&](const Bgr &) { decoded++; }, [&] { damaged++; }});
  const std::string bytes = ramp();
  CHECK(p.work().decodes == 0);
  CHECK(p.decode_us() == 0);
  const auto whole = p.whole(bytes);
  REQUIRE(whole);
  CHECK(whole->width == 8);
  const auto part = p.eye_part(1, bytes);
  REQUIRE(part);
  CHECK(part->data == whole->data + 4 * 3);  // no copy
  CHECK(part->stride == 8 * 3);
  CHECK(p.work().eye_copies == 0);
  const auto right = p.eye(1, bytes);
  REQUIRE(right);
  CHECK(right->stride == 4 * 3);  // rows packed
  CHECK(same(*right, *part));
  CHECK(p.eye(1, bytes)->data == right->data);
  CHECK(p.whole(bytes)->data == whole->data);
  CHECK(p.work().decodes == 1);
  CHECK(p.work().eye_copies == 1);  // the left one: nobody asked
  CHECK(decoded == 1);
  CHECK(damaged == 0);
}

TEST_CASE("one eye: the left is the picture itself, no right") {
  FramePictures p(yuyv(false), false, {});
  const std::string bytes = ramp();
  REQUIRE(p.eye(0, bytes));
  CHECK(p.eye(0, bytes)->data == p.whole(bytes)->data);
  CHECK_FALSE(p.eye(1, bytes));
  CHECK_FALSE(p.eye_part(1, bytes));
  CHECK(p.work().eye_copies == 0);
}

TEST_CASE("one eye, the right one: the right is the picture itself, no left") {
  FramePictures::Geometry g = yuyv(false);
  g.right_alone = true;
  FramePictures p(g, false, {});
  const std::string bytes = ramp();
  REQUIRE(p.eye(1, bytes));
  CHECK(p.eye(1, bytes)->data == p.whole(bytes)->data);
  CHECK_FALSE(p.eye(0, bytes));
  CHECK_FALSE(p.eye_part(0, bytes));
}

TEST_CASE("turned eyes come turned, as decode_to_bgr gives them") {
  FramePictures::Geometry g = yuyv();
  g.eyes.rotations = {90, -90};
  g.eyes.swapped = true;
  FramePictures p(g, true, {});
  const std::string bytes = ramp();
  const Bgr want = depz::sources::decode_to_bgr(bytes, "YUYV", 8, 2, g.eyes, true);
  const auto got = p.whole(bytes);
  REQUIRE(got);
  CHECK(got->width == 4);
  CHECK(got->height == 4);
  CHECK(same(*got, {want.data.data(), want.width, want.height, want.width * 3}));
}

TEST_CASE("bytes that do not decode: no picture at any question, tried and told once") {
  int decoded = 0, damaged = 0;
  FramePictures p(yuyv(), true, {[&](const Bgr &) { decoded++; }, [&] { damaged++; }});
  const std::string cut = ramp().substr(0, 20);
  for (int i = 0; i < 3; i++) {
    CHECK_FALSE(p.whole(cut));
    CHECK_FALSE(p.eye(0, cut));
    CHECK_FALSE(p.eye_part(1, cut));
  }
  CHECK(p.work().decodes == 1);
  CHECK(damaged == 1);
  CHECK(decoded == 0);
}

TEST_CASE("two eyes in a picture of odd width are refused at every question") {
  Bgr odd;
  odd.width = 3;
  odd.height = 1;
  odd.data.resize(9);
  FramePictures p(std::move(odd), true);
  CHECK_THROWS_AS(p.whole({}), depz::detail::DepzError);
  CHECK_THROWS_AS(p.eye(0, {}), depz::detail::DepzError);
}

TEST_CASE("many threads at once: one decode, one copy of each eye, the same pointers") {
  for (int round = 0; round < 50; round++) {
    std::atomic<int> told{0}, waiting{0};
    FramePictures p(yuyv(), true, {[&](const Bgr &) { told++; }, {}});
    const std::string bytes = ramp();
    constexpr int kThreads = 8;
    std::vector<const unsigned char *> left(kThreads), right(kThreads), whole(kThreads);
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; t++)
      threads.emplace_back([&, t] {
        waiting++;
        while (waiting.load() < kThreads) std::this_thread::yield();
        const auto k = static_cast<size_t>(t);
        if (t % 2 == 0) left[k] = p.eye(0, bytes)->data;
        whole[k] = p.whole(bytes)->data;
        right[k] = p.eye(1, bytes)->data;
        left[k] = p.eye(0, bytes)->data;
      });
    for (std::thread &t : threads) t.join();
    CHECK(p.work().decodes == 1);
    CHECK(p.work().eye_copies == 2);
    CHECK(told.load() == 1);
    for (size_t k = 1; k < kThreads; k++) {
      CHECK(left[k] == left[0]);
      CHECK(right[k] == right[0]);
      CHECK(whole[k] == whole[0]);
    }
  }
}
