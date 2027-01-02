// SPDX-License-Identifier: Apache-2.0
//
// sources/right_eye_check: a right eye that repeats one row is told from every good eye, also where a good one
// shows little. The pictures are made (one_row_pictures.hpp) and go through JPEG, as the camera's do.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "one_row_pictures.hpp"
#include "sources/right_eye_check.hpp"

using depz::sources::RightEyeCheck;
using Verdict = RightEyeCheck::Verdict;
using depz::testing::pair_jpeg;
using depz::testing::Scene;

namespace {

struct Seen {
  Verdict verdict;
  int pictures;
};
Seen judge(const std::function<std::string(int)> &picture, int most = 40) {
  RightEyeCheck c;
  for (int i = 0; i < most && c.verdict() == Verdict::open; i++) c.look(picture(i), "MJPG", 1280, 360);
  return {c.verdict(), c.pictures()};
}

double wall(int x, int y) { return 150 - 0.0002 * ((x - 320) * (x - 320) + (y - 180) * (y - 180)); }

}  // namespace

TEST_CASE("one row all the way down, still: dead after three pictures, whatever the left eye shows") {
  const Scene black = [](int, int) { return 0.0; };
  for (const Scene &left : {Scene(depz::testing::room), Scene(wall), black}) {
    const Seen s = judge([&](int i) { return pair_jpeg(i, left, 1, depz::testing::dead_row, 0); });
    CHECK(s.verdict == Verdict::dead);
    CHECK(s.pictures == 1 + depz::sources::kRightEyeStill);
  }
  // a few rows of their own at the eye's edges and in it, as the kept bad start has (8 of 504)
  const Scene few = [](int x, int y) { return depz::testing::dead_row(x, y) + (y < 4 || y == 200 ? 40 : 0); };
  CHECK(judge([&](int i) { return pair_jpeg(i, depz::testing::room, 1, few, 0); }).verdict == Verdict::dead);
}

TEST_CASE("a good right eye is never dead, however little it shows") {
  struct Case {
    const char *name;
    Scene scene;
    double noise;
  };
  const std::vector<Case> cases = {
      {"a room", depz::testing::room, 1},
      {"a plain wall", wall, 0.9},
      {"a plain wall lit from the side", [](int x, int) { return 60 + x * 0.15; }, 0.9},
      {"a curtain: the same in every row", depz::testing::dead_row, 0.9},
      {"a dark room", [](int x, int y) { return 17 + 0.02 * depz::testing::room(x, y); }, 0.3},
      {"a dark room with a lit door, the same in every row", [](int x, int) { return x > 300 && x < 340 ? 90.0 : 6.0; }, 0.7},
      {"night: black", [](int, int) { return 0.0; }, 0},
      {"a covered lens", [](int, int) { return 16.0; }, 0.1},
      {"a hand on the lens", [](int x, int y) { return 20 + 10 * std::exp(-((x - 200) * (x - 200) + y * y) / 20000.0); }, 0.4},
      {"fog", [](int x, int y) { return 180 + 0.03 * depz::testing::room(x, y); }, 0.8},
      {"strong light: white all over", [](int, int) { return 300.0; }, 1},
      {"strong light behind a post", [](int x, int) { return x > 300 && x < 330 ? 120.0 : 300.0; }, 0.9},
      {"a lamp in the dark", [](int x, int y) { return std::hypot(x - 320, y - 180) < 25 ? 300.0 : 0.0; }, 0.2},
  };
  for (const Case &c : cases) {
    CAPTURE(c.name);
    const Seen s = judge([&](int i) { return pair_jpeg(i, depz::testing::room, 1, c.scene, c.noise); });
    CHECK((s.verdict == Verdict::good || s.verdict == Verdict::unknown));
    CHECK(s.pictures <= depz::sources::kRightEyePictures);
  }
  CHECK(judge([](int i) { return depz::testing::good_pair(i); }).pictures == 1);  // no time lost in the usual case
}

TEST_CASE("no verdict without something to see: unknown after so many pictures, and a picture twice is not dead") {
  const Scene black = [](int, int) { return 0.0; };
  const Seen dark = judge([&](int i) { return pair_jpeg(i, depz::testing::room, 1, black, 0); });
  CHECK(dark.verdict == Verdict::unknown);
  CHECK(dark.pictures == depz::sources::kRightEyePictures);
  CHECK(judge([](int) { return std::string("\xff\xd8 no picture \xff\xd9"); }).verdict == Verdict::unknown);
  const Seen twice = judge([](int i) { return pair_jpeg(i < 2 ? 0 : i, depz::testing::room, 1, depz::testing::dead_row, 0.9); });
  CHECK(twice.verdict == Verdict::good);
}
